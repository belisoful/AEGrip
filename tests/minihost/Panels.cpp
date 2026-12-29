// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Panels.hpp"

#include "HostCall.hpp"
#include "Memory.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace minihost {

namespace {

constexpr int kRowLeft = 120;
constexpr int kRowHeight = 200;
constexpr DRAWBOT_Rect32 kWholePanel{0, 0, 2000, 2000};

/*! A pen, a brush, a path, a font, or an image. */
struct Object {
	std::string kind;
	Drawing drawing;
};

}  // namespace

struct PanelState {
	PF_Context context{};
	PF_ContextPtr contextP{&context};
	const View* view{nullptr};
	const Panel* panel{nullptr};
	bool draws{false};        /*!< A draw event runs. */
	bool runs{false};         /*!< An event runs. */
	bool redraws{false};
	std::vector<Drawing> drawings;
	std::set<Object*> objects;
	std::vector<DRAWBOT_Rect32> clips{kWholePanel};
};

namespace {

PanelState& stateOf(PF_ContextH context)
{
	return *static_cast<PanelState*>((*context)->reserved_paneP);
}

template <typename Ref>
PanelState& stateOf(Ref reference, const char* function)
{
	auto& state = *reinterpret_cast<PanelState*>(reference);
	if (!state.draws) {
		broken(std::string(function) + " was called outside the draw event");
	}
	return state;
}

// ---- places -----------------------------------------------------------------------------------------

PF_Fixed fixed(double value)
{
	return static_cast<PF_Fixed>(std::lround(value * 65536));
}

Place placeOf(const PF_FixedPoint& point)
{
	return {point.x / 65536.0, point.y / 65536.0};
}

Place layerToComp(const View& view, Place p)
{
	const double turn = view.layerAngle * 3.14159265358979323846 / 180;
	const double x = p.x * view.layerScale;
	const double y = p.y * view.layerScale;
	return {view.layerPosition.x + x * std::cos(turn) - y * std::sin(turn), view.layerPosition.y + x * std::sin(turn) + y * std::cos(turn)};
}

Place compToLayer(const View& view, Place p)
{
	const double turn = view.layerAngle * 3.14159265358979323846 / 180;
	const double x = p.x - view.layerPosition.x;
	const double y = p.y - view.layerPosition.y;
	return {(x * std::cos(turn) + y * std::sin(turn)) / view.layerScale, (-x * std::sin(turn) + y * std::cos(turn)) / view.layerScale};
}

template <typename Change>
PF_Err change(PF_ContextH context, PF_FixedPoint* point, const Change& change)
{
	const Place place = change(*stateOf(context).view, placeOf(*point));
	*point = {fixed(place.x), fixed(place.y)};
	return PF_Err_NONE;
}

PF_Err layerToCompCall(void*, PF_ContextH context, A_long, A_long, PF_FixedPoint* point)
{
	if ((*context)->w_type != PF_Window_COMP) {
		broken("layer_to_comp was called outside the Composition panel");
	}
	return change(context, point, &layerToComp);
}

PF_Err compToLayerCall(void*, PF_ContextH context, A_long, A_long, PF_FixedPoint* point)
{
	return change(context, point, &compToLayer);
}

PF_Err compToLayerMatrix(void*, PF_ContextH context, A_long, A_long, A_long* exists, PF_FloatMatrix* out)
{
	*exists = stateOf(context).view->layerScale != 0 ? TRUE : FALSE;
	*out = {};
	return PF_Err_NONE;
}

PF_Err sourceToFrame(void*, PF_ContextH context, PF_FixedPoint* point)
{
	return change(context, point, [](const View& view, Place p) { return Place{view.origin.x + p.x * view.zoom, view.origin.y + p.y * view.zoom}; });
}

PF_Err frameToSource(void*, PF_ContextH context, PF_FixedPoint* point)
{
	return change(context, point, [](const View& view, Place p) { return Place{(p.x - view.origin.x) / view.zoom, (p.y - view.origin.y) / view.zoom}; });
}

// ---- suites -----------------------------------------------------------------------------------------

PF_Err drawingReference(PF_ContextH context, DRAWBOT_DrawRef* out)
{
	PanelState& state = stateOf(context);
	*out = state.panel->noReference ? nullptr : reinterpret_cast<DRAWBOT_DrawRef>(&state);
	return PF_Err_NONE;
}

PF_Err pickColor(const A_char* title, const PF_PixelFloat* start, PF_Boolean, PF_PixelFloat* out)
{
	if (runningEffect == nullptr || title == nullptr || start == nullptr) {
		broken("the color picker opened outside a command, or without a title or a color");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	runningEffect->pickerStart = *start;
	if (!runningEffect->picked) {
		return static_cast<PF_Err>(PF_Interrupt_CANCEL);
	}
	*out = *runningEffect->picked;
	return PF_Err_NONE;
}

PF_Err invalidate(PF_ContextH context, const PF_Rect*)
{
	PanelState& state = stateOf(context);
	if (!state.runs || state.draws) {
		broken("PF_InvalidateRect was called in the draw event or outside an event");
	}
	state.redraws = true;
	return PF_Err_NONE;
}

template <typename Out>
SPErr getSupplier(DRAWBOT_DrawRef reference, Out* out)
{
	*out = reinterpret_cast<Out>(&stateOf(reference, "GetSupplier or GetSurface"));
	return kSPNoError;
}

template <typename Ref>
Object& objectOf(Ref reference)
{
	return *reinterpret_cast<Object*>(reference);
}

template <typename Ref>
Object& make(DRAWBOT_SupplierRef supplier, const char* kind, Ref* out)
{
	PanelState& state = stateOf(supplier, kind);
	auto* object = new Object{kind, {}};
	state.objects.insert(object);
	*out = reinterpret_cast<Ref>(object);
	return *object;
}

PanelState* drawingPanel = nullptr;

SPErr releaseObject(DRAWBOT_ObjectRef reference)
{
	auto* object = reinterpret_cast<Object*>(reference);
	if (drawingPanel == nullptr || drawingPanel->objects.erase(object) == 0) {
		broken("ReleaseObject got an object that does not exist");
		return kSPNoError;
	}
	delete object;
	return kSPNoError;
}

SPErr newPen(DRAWBOT_SupplierRef supplier, const DRAWBOT_ColorRGBA* color, float width, DRAWBOT_PenRef* out)
{
	Object& pen = make(supplier, "pen", out);
	pen.drawing.color = *color;
	pen.drawing.width = width;
	return kSPNoError;
}

SPErr newBrush(DRAWBOT_SupplierRef supplier, const DRAWBOT_ColorRGBA* color, DRAWBOT_BrushRef* out)
{
	make(supplier, "brush", out).drawing.color = *color;
	return kSPNoError;
}

SPErr newImage(DRAWBOT_SupplierRef supplier, int width, int height, int rowBytes, DRAWBOT_PixelLayout layout, const void* data, DRAWBOT_ImageRef* out)
{
	Drawing& image = make(supplier, "image", out).drawing;
	image.columns = width;
	image.rows = height;
	image.layout = layout;
	const auto* bytes = static_cast<const std::uint8_t*>(data);
	image.pixels.assign(bytes, bytes + static_cast<std::ptrdiff_t>(rowBytes) * height);
	return kSPNoError;
}

SPErr addLine(DRAWBOT_PathRef path, float x, float y)
{
	objectOf(path).drawing.runs.back().push_back({static_cast<double>(x), static_cast<double>(y)});
	return kSPNoError;
}

SPErr moveTo(DRAWBOT_PathRef path, float x, float y)
{
	objectOf(path).drawing.runs.emplace_back();
	return addLine(path, x, y);
}

SPErr setDashes(DRAWBOT_PenRef pen, const float* lengths, int count)
{
	objectOf(pen).drawing.dashes.assign(lengths, lengths + count);
	return kSPNoError;
}

/*! Records a drawing with the clip of the moment. */
void record(DRAWBOT_SurfaceRef surface, std::string op, Drawing drawing)
{
	PanelState& state = stateOf(surface, op.c_str());
	drawing.op = std::move(op);
	drawing.clip = state.clips.back();
	state.drawings.push_back(std::move(drawing));
}

SPErr strokePath(DRAWBOT_SurfaceRef surface, DRAWBOT_PenRef pen, DRAWBOT_PathRef path)
{
	Drawing drawing = objectOf(pen).drawing;
	drawing.runs = objectOf(path).drawing.runs;
	drawing.closed = objectOf(path).drawing.closed;
	record(surface, "stroke", std::move(drawing));
	return kSPNoError;
}

SPErr fillPath(DRAWBOT_SurfaceRef surface, DRAWBOT_BrushRef brush, DRAWBOT_PathRef path, DRAWBOT_FillType)
{
	Drawing drawing = objectOf(path).drawing;
	drawing.color = objectOf(brush).drawing.color;
	record(surface, "fill", std::move(drawing));
	return kSPNoError;
}

SPErr drawString(DRAWBOT_SurfaceRef surface, DRAWBOT_BrushRef brush, DRAWBOT_FontRef font, const DRAWBOT_UTF16Char* text, const DRAWBOT_PointF32* at, DRAWBOT_TextAlignment alignment, DRAWBOT_TextTruncation, float)
{
	Drawing drawing;
	drawing.color = objectOf(brush).drawing.color;
	drawing.width = objectOf(font).drawing.width;
	drawing.alignment = alignment;
	drawing.at = {static_cast<double>(at->x), static_cast<double>(at->y)};
	for (; *text != 0; ++text) {
		drawing.text.push_back(static_cast<char16_t>(*text));
	}
	record(surface, "text", std::move(drawing));
	return kSPNoError;
}

SPErr drawImage(DRAWBOT_SurfaceRef surface, DRAWBOT_ImageRef image, const DRAWBOT_PointF32* at, float)
{
	Drawing drawing = objectOf(image).drawing;
	drawing.at = {static_cast<double>(at->x), static_cast<double>(at->y)};
	record(surface, "image", std::move(drawing));
	return kSPNoError;
}

SPErr pushState(DRAWBOT_SurfaceRef surface)
{
	PanelState& state = stateOf(surface, "PushStateStack");
	state.clips.push_back(state.clips.back());
	return kSPNoError;
}

SPErr popState(DRAWBOT_SurfaceRef surface)
{
	PanelState& state = stateOf(surface, "PopStateStack");
	if (state.clips.size() == 1) {
		broken("PopStateStack was called without a state");
		return kSPNoError;
	}
	state.clips.pop_back();
	return kSPNoError;
}

SPErr clip(DRAWBOT_SurfaceRef surface, DRAWBOT_SupplierRef, const DRAWBOT_Rect32* area)
{
	stateOf(surface, "Clip").clips.back() = *area;
	return kSPNoError;
}

SPErr clipBounds(DRAWBOT_SurfaceRef surface, DRAWBOT_Rect32* out)
{
	*out = stateOf(surface, "GetClipBounds").clips.back();
	return kSPNoError;
}

DRAWBOT_ColorRGBA themed(float gray)
{
	return {gray, gray, gray, 1.0f};
}

// ---- the progress window ---------------------------------------------------------------------------------

/*! The window and the effect it is open for. Its functions name no effect, and one window is open at a time. */
AppliedEffect* progressEffect = nullptr;
int progressUpdates = 0;

PF_Err openProgress(const A_UTF16Char* title, const A_UTF16Char*, PF_Boolean, PF_AppProgressDialogP* out)
{
	if (progressEffect != nullptr || runningEffect == nullptr) {
		broken("a progress window opened beside another one, or outside a command");
	}
	progressEffect = runningEffect;
	progressUpdates = 0;
	std::string text;
	for (; *title != 0; ++title) {
		text.push_back(static_cast<char>(*title));
	}
	progressEffect->progressTitles.push_back(text);
	*out = reinterpret_cast<PF_AppProgressDialogP>(&progressEffect);
	return PF_Err_NONE;
}

PF_Err updateProgress(PF_AppProgressDialogP, A_long count, A_long total)
{
	if (count < 0 || count > total) {
		broken("a progress window got a wrong fraction");
	}
	return progressUpdates++ == progressEffect->cancelProgressAt ? static_cast<PF_Err>(PF_Interrupt_CANCEL) : static_cast<PF_Err>(PF_Err_NONE);
}

PF_Err closeProgress(PF_AppProgressDialogP)
{
	progressEffect = nullptr;
	return PF_Err_NONE;
}

}  // namespace

namespace {

/*! After Effects takes the name while the parameters are declared alone. */
PF_Err nameOptions(PF_ProgPtr reference, const A_char* name)
{
	const Call& call = callOf(reference, "PF_SetOptionsButtonName");
	if (call.setup == nullptr || call.command != PF_Cmd_PARAMS_SETUP || !has(call.setup->flags, PF_OutFlag_I_DO_DIALOG)) {
		broken("PF_SetOptionsButtonName was called outside PARAMS_SETUP or without PF_OutFlag_I_DO_DIALOG");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	call.setup->optionsName = name;
	return PF_Err_NONE;
}

}  // namespace

const SuiteTable& panelSuites()
{
	static const SuiteTable table{
		{{kPFEffectUISuite, kPFEffectUISuiteVersion1}, makeSuite<PF_EffectUISuite1>([](auto& s) { s.PF_SetOptionsButtonName = &nameOptions; })},
		{{kPFEffectCustomUISuite, 1}, makeSuite<PF_EffectCustomUISuite1>([](auto& s) { s.PF_GetDrawingReference = &drawingReference; })},
		{{kPFAppSuite, kPFAppSuiteVersion4}, makeSuite<PFAppSuite4>([](auto& s) {
			 s.PF_InvalidateRect = &invalidate;
			 s.PF_AppColorPickerDialog = &pickColor;
		 })},
		{{kPFAppSuite, kPFAppSuiteVersion6}, makeSuite<PFAppSuite6>([](auto& s) {
			 s.PF_CreateNewAppProgressDialog = &openProgress;
			 s.PF_AppProgressDialogUpdate = &updateProgress;
			 s.PF_DisposeAppProgressDialog = &closeProgress;
		 })},
		{{kPFEffectCustomUIOverlayThemeSuite, 1}, makeSuite<PF_EffectCustomUIOverlayThemeSuite1>([](auto& s) {
			 s.PF_GetPreferredForegroundColor = [](DRAWBOT_ColorRGBA* out) -> PF_Err { return *out = themed(0.9f), PF_Err_NONE; };
			 s.PF_GetPreferredShadowColor = [](DRAWBOT_ColorRGBA* out) -> PF_Err { return *out = themed(0.1f), PF_Err_NONE; };
			 s.PF_GetPreferredShadowOffset = [](A_LPoint* out) -> PF_Err { return *out = {1, 2}, PF_Err_NONE; };
		 })},
		{{kDRAWBOT_DrawSuite, 1}, makeSuite<DRAWBOT_DrawbotSuite1>([](auto& s) {
			 s.GetSupplier = &getSupplier<DRAWBOT_SupplierRef>;
			 s.GetSurface = &getSupplier<DRAWBOT_SurfaceRef>;
		 })},
		{{kDRAWBOT_SupplierSuite, 1}, makeSuite<DRAWBOT_SupplierSuite1>([](auto& s) {
			 s.NewPen = &newPen;
			 s.NewBrush = &newBrush;
			 s.SupportsText = [](DRAWBOT_SupplierRef, DRAWBOT_Boolean* out) -> SPErr { return *out = 1, kSPNoError; };
			 s.GetDefaultFontSize = [](DRAWBOT_SupplierRef, float* out) -> SPErr { return *out = 10, kSPNoError; };
			 s.NewDefaultFont = [](DRAWBOT_SupplierRef supplier, float size, DRAWBOT_FontRef* out) -> SPErr { return make(supplier, "font", out).drawing.width = size, kSPNoError; };
			 s.NewImageFromBuffer = &newImage;
			 s.NewPath = [](DRAWBOT_SupplierRef supplier, DRAWBOT_PathRef* out) -> SPErr { return make(supplier, "path", out), kSPNoError; };
			 s.PrefersPixelLayoutBGRA = [](DRAWBOT_SupplierRef supplier, DRAWBOT_Boolean* out) -> SPErr { return *out = stateOf(supplier, "PrefersPixelLayoutBGRA").panel->prefersBgra ? 1 : 0, kSPNoError; };
			 s.ReleaseObject = &releaseObject;
		 })},
		{{kDRAWBOT_SurfaceSuite, 2}, makeSuite<DRAWBOT_SurfaceSuite2>([](auto& s) {
			 s.PushStateStack = &pushState;
			 s.PopStateStack = &popState;
			 s.FillPath = &fillPath;
			 s.StrokePath = &strokePath;
			 s.Clip = &clip;
			 s.GetClipBounds = &clipBounds;
			 s.DrawString = &drawString;
			 s.DrawImage = &drawImage;
			 s.SetAntiAliasPolicy = [](DRAWBOT_SurfaceRef, DRAWBOT_AntiAliasPolicy) -> SPErr { return kSPNoError; };
			 s.GetTransformToScreenScale = [](DRAWBOT_SurfaceRef surface, float* out) -> SPErr { return *out = stateOf(surface, "GetTransformToScreenScale").panel->screenScale, kSPNoError; };
		 })},
		{{kDRAWBOT_PathSuite, 1}, makeSuite<DRAWBOT_PathSuite1>([](auto& s) {
			 s.MoveTo = &moveTo;
			 s.LineTo = &addLine;
			 s.Close = [](DRAWBOT_PathRef path) -> SPErr { return objectOf(path).drawing.closed = true, kSPNoError; };
		 })},
		{{kDRAWBOT_PenSuite, 1}, makeSuite<DRAWBOT_PenSuite1>([](auto& s) { s.SetDashPattern = &setDashes; })},
	};
	return table;
}

// ---- Panel ------------------------------------------------------------------------------------------

Panel::Panel(AppliedEffect& effect, View view) : effect_(effect), view_(view), state_(std::make_unique<PanelState>())
{
	const PF_CustomEventFlags asked = effect.state.plugin().panelEvents;
	const PF_CustomEventFlags needed = view.window == PF_Window_COMP ? PF_CustomEFlag_COMP : view.window == PF_Window_LAYER ? PF_CustomEFlag_LAYER : PF_CustomEFlag_EFFECT;
	if (!has(asked, needed)) {
		broken("the effect did not register for the events of this panel");
	}
	state_->context.magic = PF_CONTEXT_MAGIC;
	state_->context.w_type = view.window;
	state_->context.reserved_paneP = state_.get();
	// The host clears nothing here, and an effect must not read it.
	state_->context.plugin_state[0] = 0x5A5A;
	state_->view = &view_;
	state_->panel = this;
	send(PF_Event_NEW_CONTEXT);
}

Panel::~Panel()
{
	send(PF_Event_CLOSE_CONTEXT);
}

Place Panel::row(int index) const
{
	return {kRowLeft, static_cast<double>(index * kRowHeight)};
}

Place Panel::fromLayer(Place layer) const
{
	const Place source = view_.window == PF_Window_COMP ? layerToComp(view_, layer) : layer;
	return {view_.origin.x + source.x * view_.zoom, view_.origin.y + source.y * view_.zoom};
}

PF_EventExtra Panel::event(PF_EventType type) const
{
	PF_EventExtra extra{};
	extra.contextH = &state_->contextP;
	extra.e_type = type;
	if (type != PF_Event_NEW_CONTEXT && type != PF_Event_CLOSE_CONTEXT) {
		extra.cbs.layer_to_comp = &layerToCompCall;
		extra.cbs.comp_to_layer = &compToLayerCall;
		extra.cbs.get_comp2layer_xform = &compToLayerMatrix;
		extra.cbs.source_to_frame = &sourceToFrame;
		extra.cbs.frame_to_source = &frameToSource;
	}
	return extra;
}

void Panel::nameRow(PF_EventExtra& extra, int index) const
{
	if (view_.window != PF_Window_EFFECT) {
		return;
	}
	const PF_ParamDef& def = effect_.state.values.at(static_cast<std::size_t>(index));
	const Place corner = row(index);
	extra.effect_win.index = index;
	extra.effect_win.area = has(def.ui_flags, PF_PUI_CONTROL) ? PF_EA_CONTROL : PF_EA_PARAM_TITLE;
	extra.effect_win.current_frame = {static_cast<A_long>(corner.x), static_cast<A_long>(corner.y), static_cast<A_long>(corner.x) + def.ui_width, static_cast<A_long>(corner.y) + def.ui_height};
}

Answer Panel::send(PF_EventExtra& extra)
{
	PanelState& state = *state_;
	state.runs = true;
	state.draws = extra.e_type == PF_Event_DRAW;
	state.redraws = false;
	state.drawings.clear();
	drawingPanel = state.draws ? &state : nullptr;
	const bool mayWrite = extra.e_type == PF_Event_DO_CLICK || extra.e_type == PF_Event_DRAG || extra.e_type == PF_Event_KEYDOWN;
	effect_.changedParams.clear();
	Answer answer;
	answer.error = effect_.send(PF_Cmd_EVENT, &extra);
	message = effect_.message;
	answer.flags = extra.evt_out_flags;
	answer.redraws = state.redraws;
	if (extra.e_type == PF_Event_DO_CLICK || extra.e_type == PF_Event_DRAG) {
		answer.drags = extra.u.do_click.send_drag != FALSE;
	}
	if (extra.e_type == PF_Event_ADJUST_CURSOR) {
		answer.cursor = extra.u.adjust_cursor.set_cursor;
	}
	if (!effect_.changedParams.empty() && !(mayWrite && answer.handled())) {
		broken("a parameter changed in an event that does not allow it, or without PF_EO_HANDLED_EVENT");
	}
	if (!state.objects.empty()) {
		broken("a Drawbot object was not released: " + (*state.objects.begin())->kind);
	}
	for (Object* object : state.objects) {
		delete object;
	}
	state.objects.clear();
	if (state.clips.size() != 1) {
		broken("the surface state was not restored");
		state.clips = {kWholePanel};
	}
	state.runs = state.draws = false;
	drawingPanel = nullptr;
	return answer;
}

Answer Panel::send(PF_EventType type)
{
	PF_EventExtra extra = event(type);
	return send(extra);
}

std::vector<Drawing> Panel::draw(int row, PF_EventInFlags flags)
{
	PF_EventExtra extra = event(PF_Event_DRAW);
	extra.evt_in_flags = flags;
	nameRow(extra, row);
	send(extra);
	return std::move(state_->drawings);
}

namespace {

PF_Point toPoint(Place at)
{
	PF_Point out{};
	out.h = static_cast<decltype(out.h)>(std::lround(at.x));
	out.v = static_cast<decltype(out.v)>(std::lround(at.y));
	return out;
}

}  // namespace

Answer Panel::click(Place at, int clicks, PF_Modifiers modifiers, int row)
{
	PF_EventExtra extra = event(PF_Event_DO_CLICK);
	extra.u.do_click.screen_point = toPoint(at);
	extra.u.do_click.num_clicks = clicks;
	extra.u.do_click.modifiers = modifiers;
	nameRow(extra, row);
	return send(extra);
}

Answer Panel::drag(Place at, bool last, PF_Modifiers modifiers, PF_EventType type)
{
	PF_EventExtra extra = event(type);
	extra.u.do_click.screen_point = toPoint(at);
	extra.u.do_click.modifiers = modifiers;
	extra.u.do_click.send_drag = TRUE;
	extra.u.do_click.last_time = last ? TRUE : FALSE;
	return send(extra);
}

Answer Panel::hover(Place at, PF_Modifiers modifiers, int row)
{
	PF_EventExtra extra = event(PF_Event_ADJUST_CURSOR);
	extra.u.adjust_cursor.screen_point = toPoint(at);
	extra.u.adjust_cursor.modifiers = modifiers;
	nameRow(extra, row);
	return send(extra);
}

Answer Panel::key(PF_KeyCode code, PF_Modifiers modifiers)
{
	PF_EventExtra extra = event(PF_Event_KEYDOWN);
	extra.u.key_down.keycode = code;
	extra.u.key_down.modifiers = modifiers;
	return send(extra);
}

}  // namespace minihost
