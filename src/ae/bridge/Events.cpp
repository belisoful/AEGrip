// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Events.hpp"

#include "Drawbot.hpp"
#include "Fixed.hpp"

#include <algorithm>
#include <array>
#include <optional>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

/*! The overlay's place among a panel's controls. No parameter an effect declares has it. */
constexpr int kOverlay = 0;

/*! The layer in the Composition or the Layer panel. Canvas to layer to composition to panel. */
class LayerMap final : public CanvasMap {
public:
	LayerMap(const PF_InData& in, const PF_EventExtra& extra, double pixelAspect)
	: in_(in), calls_(extra.cbs), context_(extra.contextH), inComposition_((*extra.contextH)->w_type == PF_Window_COMP), aspect_(pixelAspect)
	{
	}
	RectD bounds() const override { return {0, 0, in_.width * aspect_, static_cast<double>(in_.height)}; }
	Point2D toPanel(const Point2D& canvas) const override
	{
		PF_FixedPoint point{toFixed(canvas.x / aspect_), toFixed(in_.height - canvas.y)};
		if (inComposition_) {
			require(calls_.layer_to_comp(calls_.refcon, context_, in_.current_time, static_cast<A_long>(in_.time_scale), &point), "layer_to_comp");
		}
		require(calls_.source_to_frame(calls_.refcon, context_, &point), "source_to_frame");
		return {fromFixed(point.x), fromFixed(point.y)};
	}
	std::optional<Point2D> toCanvas(const Point2D& panel) const override
	{
		PF_FixedPoint point{toFixed(panel.x), toFixed(panel.y)};
		require(calls_.frame_to_source(calls_.refcon, context_, &point), "frame_to_source");
		if (inComposition_) {
			A_long exists = 0;
			PF_FloatMatrix matrix{};
			require(calls_.get_comp2layer_xform(calls_.refcon, context_, in_.current_time, static_cast<A_long>(in_.time_scale), &exists, &matrix), "get_comp2layer_xform");
			if (exists == 0) {
				return std::nullopt;
			}
			require(calls_.comp_to_layer(calls_.refcon, context_, in_.current_time, static_cast<A_long>(in_.time_scale), &point), "comp_to_layer");
		}
		return Point2D{fromFixed(point.x) * aspect_, in_.height - fromFixed(point.y)};
	}

private:
	const PF_InData& in_;
	const PF_EventCallbacks& calls_;
	PF_ContextH context_;
	bool inComposition_;
	double aspect_;
};

RowMap rowMap(const PF_EffectWindowInfo& row)
{
	const PF_UnionableRect& frame = row.current_frame;
	return {static_cast<double>(frame.left), static_cast<double>(frame.top), static_cast<double>(frame.right - frame.left), static_cast<double>(frame.bottom - frame.top)};
}

OverlayModifiers modifiersOf(PF_Modifiers bits) noexcept
{
	OverlayModifiers out;
	out.set(OverlayModifier::Shift, (bits & PF_Mod_SHIFT_KEY) != 0);
	out.set(OverlayModifier::Alt, (bits & PF_Mod_OPT_ALT_KEY) != 0);
	out.set(kOverlayMacConvention ? OverlayModifier::Command : OverlayModifier::Control, (bits & PF_Mod_CMD_CTRL_KEY) != 0);
	if ((bits & PF_Mod_MAC_CONTROL_KEY) != 0) {
		out.set(OverlayModifier::Control);
	}
	return out;
}

/*! The symbol of a key as the overlay model takes it, or 0 for a key without one. */
int keySymbolOf(PF_KeyCode code) noexcept
{
	if (PF_KEYCODE_IS_PRINTABLE(code)) {
		return static_cast<int>(code & 0xFFFF);
	}
	const int control = static_cast<int>(code & 0xFFFF);
	if (control >= PF_ControlCode_F1 && control <= PF_ControlCode_F24) {
		return 0xFFBE + control - PF_ControlCode_F1;
	}
	switch (control) {
	case PF_ControlCode_Space:
		return ' ';
	case PF_ControlCode_Backspace:
		return kOverlayKeyBackSpace;
	case PF_ControlCode_Tab:
		return 0xFF09;
	case PF_ControlCode_Return:
		return 0xFF0D;
	case PF_ControlCode_Enter:
		return 0xFF8D;
	case PF_ControlCode_Escape:
		return 0xFF1B;
	case PF_ControlCode_Delete:
		return kOverlayKeyDelete;
	case PF_ControlCode_Home:
		return 0xFF50;
	case PF_ControlCode_Left:
		return 0xFF51;
	case PF_ControlCode_Up:
		return 0xFF52;
	case PF_ControlCode_Right:
		return 0xFF53;
	case PF_ControlCode_Down:
		return 0xFF54;
	case PF_ControlCode_PageUp:
		return 0xFF55;
	case PF_ControlCode_PageDown:
		return 0xFF56;
	case PF_ControlCode_End:
		return 0xFF57;
	default:
		return 0;
	}
}

PF_CursorType cursorOf(Cursor cursor) noexcept
{
	static constexpr std::array<PF_CursorType, static_cast<std::size_t>(Cursor::Count)> kCursors{
		PF_Cursor_NONE, PF_Cursor_ARROW,   PF_Cursor_CROSSHAIRS, PF_Cursor_FINGER_POINTER,    PF_Cursor_HAND,            PF_Cursor_EYEDROPPER,
		PF_Cursor_PEN,  PF_Cursor_PEN_ADD, PF_Cursor_PEN_DELETE, PF_Cursor_RESIZE_HORIZONTAL, PF_Cursor_RESIZE_VERTICAL, PF_Cursor_CROSS_ROTATE,
	};
	return kCursors[static_cast<std::size_t>(cursor)];
}

Point2D pointOf(const PF_Point& point) noexcept
{
	return {static_cast<double>(point.h), static_cast<double>(point.v)};
}

double secondsOf(const PF_InData& in) noexcept
{
	return static_cast<double>(in.current_time) / static_cast<double>(std::max<A_u_long>(in.time_scale, 1));
}

/*! The event in the control's words, or nothing for one a control does not get. */
std::optional<ControlEvent> eventOf(const PF_InData& in, const PF_EventExtra& extra)
{
	ControlEvent out;
	out.time = secondsOf(in);
	switch (extra.e_type) {
	case PF_Event_DO_CLICK:
		out.action = ControlAction::Press;
		out.point = pointOf(extra.u.do_click.screen_point);
		out.modifiers = modifiersOf(extra.u.do_click.modifiers);
		out.clicks = static_cast<int>(extra.u.do_click.num_clicks);
		return out;
	case PF_Event_DRAG:
		out.action = extra.u.do_click.last_time != FALSE ? ControlAction::Release : ControlAction::Drag;
		out.point = pointOf(extra.u.do_click.screen_point);
		out.modifiers = modifiersOf(extra.u.do_click.modifiers);
		return out;
	case PF_Event_ADJUST_CURSOR:
		out.action = ControlAction::Hover;
		out.point = pointOf(extra.u.adjust_cursor.screen_point);
		out.modifiers = modifiersOf(extra.u.adjust_cursor.modifiers);
		return out;
	case PF_Event_KEYDOWN:
		out.action = ControlAction::Key;
		out.point = pointOf(extra.u.key_down.screen_point);
		out.modifiers = modifiersOf(extra.u.key_down.modifiers);
		out.keySymbol = keySymbolOf(extra.u.key_down.keycode);
		return out.keySymbol == 0 ? std::nullopt : std::optional(out);
	case PF_Event_MOUSE_EXITED:
		out.action = ControlAction::Exit;
		return out;
	case PF_Event_DEACTIVATE:
		out.action = ControlAction::Cancel;
		return out;
	default:
		return std::nullopt;
	}
}

/*! Whether the user expects something from the event, so an error in it is worth a message. */
bool isUserAction(PF_EventType type) noexcept
{
	return type == PF_Event_DO_CLICK || type == PF_Event_DRAG || type == PF_Event_KEYDOWN;
}

void redraw(const PF_InData& in, PF_ContextH context)
{
	const Suite<PFAppSuite4> app(in);
	if (app) {
		// The rectangle is the whole panel. The host draws at its next idle moment.
		require(app->PF_InvalidateRect(context, nullptr), "PF_InvalidateRect");
	}
}

}  // namespace

void registerPanels(const PF_InData& in, const EffectDeclaration& effect, const HostProfile& profile)
{
	if (!profile.supports(Capability::CustomUI)) {
		return;
	}
	PF_CustomUIInfo info{};
	for (const ParamSpec& spec : effect.params().specs()) {
		info.events |= spec.hasControl() ? PF_CustomEFlag_EFFECT : 0;
	}
	info.events |= effect.descriptor().drawsOverlay ? PF_CustomEFlag_COMP | PF_CustomEFlag_LAYER : 0;
	if (info.events != 0) {
		require(in.inter.register_ui(in.effect_ref, &info), "register_ui");
	}
}

void PanelControls::open(PF_ContextH context)
{
	// The host's place holds a number. A pointer there would outlive the effect after a lost event.
	(*context)->plugin_state[0] = ++last_;
	panels_.try_emplace(last_);
}

PanelControls::Panel& PanelControls::panelOf(PF_ContextH context)
{
	const auto found = panels_.find((*context)->plugin_state[0]);
	if (found != panels_.end()) {
		return found->second;
	}
	open(context);
	return panels_.at(last_);
}

Error PanelControls::answer(const EventCall& call, PF_EventExtra& extra, bool& edited)
{
	if (extra.contextH == nullptr || *extra.contextH == nullptr) {
		return Error::none();
	}
	// These two carry nothing but the panel.
	if (extra.e_type == PF_Event_NEW_CONTEXT) {
		open(extra.contextH);
		return Error::none();
	}
	if (extra.e_type == PF_Event_CLOSE_CONTEXT) {
		panels_.erase((*extra.contextH)->plugin_state[0]);
		return Error::none();
	}
	Panel& panel = panelOf(extra.contextH);
	Error error;
	try {
		error = answerIn(panel, call, extra, edited);
	} catch (...) {
		error = caught();
	}
	if (!error || isUserAction(extra.e_type)) {
		return error;
	}
	// The host draws again and again, so a message for each failure would never end.
	if (!std::exchange(panel.reported, true)) {
		systemLog().error(error.describe());
	}
	return Error::none();
}

Error PanelControls::answerIn(Panel& panel, const EventCall& call, PF_EventExtra& extra, bool& edited)
{
	const bool isDraw = extra.e_type == PF_Event_DRAW;
	const bool continuesDrag = extra.e_type == PF_Event_DO_CLICK && extra.u.do_click.send_drag != FALSE;
	if (extra.e_type == PF_Event_DO_CLICK || extra.e_type == PF_Event_DRAG) {
		// A failure below ends the drag.
		extra.u.do_click.send_drag = FALSE;
	}
	std::optional<ControlEvent> event = isDraw ? ControlEvent{} : eventOf(call.in, extra);
	if (!event) {
		return Error::none();
	}
	const PF_WindowType window = (*extra.contextH)->w_type;
	const PF_RationalScale& aspect = call.in.pixel_aspect_ratio;
	ControlAccess access;
	access.host = &call.params;
	access.instance = call.instance;
	access.renamed = call.renamed;
	access.writes = [&call](ParameterId id) {
		ParamWriter params(call.effect.params(), call.params);
		return call.effect.controlWrites(id, params);
	};
	access.writable = isUserAction(extra.e_type);
	int index = kOverlay;
	std::unique_ptr<CanvasMap> map;
	if (window == PF_Window_COMP || window == PF_Window_LAYER) {
		if (!call.effect.descriptor().drawsOverlay || (isDraw && (extra.evt_in_flags & PF_EI_DONT_DRAW) != 0)) {
			return Error::none();
		}
		access.panel = window == PF_Window_COMP ? ControlPanel::Composition : ControlPanel::Layer;
		access.pixelAspect = aspect.num > 0 && aspect.den > 0 ? static_cast<double>(aspect.num) / static_cast<double>(aspect.den) : 1.0;
		map = std::make_unique<LayerMap>(call.in, extra, access.pixelAspect);
	} else if (window == PF_Window_EFFECT) {
		// The header states a row only for a click, a draw, and the cursor.
		const bool namesRow = extra.effect_win.area == PF_EA_CONTROL;
		if (namesRow && extra.e_type == PF_Event_DO_CLICK) {
			panel.row = extra.effect_win;
		}
		const bool followsClick = extra.e_type == PF_Event_DRAG || extra.e_type == PF_Event_KEYDOWN || extra.e_type == PF_Event_DEACTIVATE;
		if (!namesRow && !(followsClick && panel.row.area == PF_EA_CONTROL)) {
			return Error::none();
		}
		const PF_EffectWindowInfo& row = namesRow && extra.e_type != PF_Event_DRAG ? extra.effect_win : panel.row;
		index = static_cast<int>(row.index);
		access.panel = ControlPanel::EffectControls;
		map = std::make_unique<RowMap>(rowMap(row));
	} else {
		return Error::none();
	}
	const ParamSpec* spec = index == kOverlay ? nullptr : call.effect.params().at(index);
	if (index != kOverlay && (spec == nullptr || !spec->hasControl())) {
		return Error::none();
	}
	std::unique_ptr<ControlSession>& session = panel.controls[index];
	if (session == nullptr) {
		const Effect& effect = call.effect.effect();
		const ParameterId id = spec == nullptr ? kParameterIdNone : spec->id;
		session = std::make_unique<ControlSession>(call.effect.params(), [&effect, id](UiParameters& params) { return id == kParameterIdNone ? effect.createOverlay(params) : effect.createControl(id, params); });
	}
	if (isDraw) {
		if (DRAWBOT_DrawRef reference = drawingReference(call.in, extra.contextH)) {
			DrawbotKit kit(call.in, reference, *map, index == kOverlay);
			session->draw(kit, secondsOf(call.in), kit.screenPixelRatio(), std::move(access), *map);
			extra.evt_out_flags |= PF_EO_HANDLED_EVENT;
		}
		return Error::none();
	}
	if (continuesDrag && session->control() != nullptr && session->control()->dragging()) {
		// Adobe's CCU sample expects a drag in this form too.
		event->action = extra.u.do_click.last_time != FALSE ? ControlAction::Release : ControlAction::Drag;
	}
	const ControlReply reply = session->handle(*event, std::move(access), *map);
	edited = session->params().instanceEdited();
	if (extra.e_type == PF_Event_DO_CLICK || extra.e_type == PF_Event_DRAG) {
		extra.u.do_click.send_drag = reply.drags ? TRUE : FALSE;
	}
	if (extra.e_type == PF_Event_ADJUST_CURSOR && reply.cursor != Cursor::Host) {
		extra.u.adjust_cursor.set_cursor = cursorOf(reply.cursor);
	}
	if (reply.handled) {
		extra.evt_out_flags |= PF_EO_HANDLED_EVENT;
	}
	if (reply.redraw) {
		redraw(call.in, extra.contextH);
		if (isUserAction(extra.e_type)) {
			// A drag shows its result without waiting for the host's idle moment.
			extra.evt_out_flags |= PF_EO_UPDATE_NOW;
		}
	}
	return Error::none();
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
