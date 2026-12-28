// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Params.hpp"

#include "InputFrames.hpp"

#include "ArbitraryData.hpp"
#include "Clip.hpp"
#include "Fixed.hpp"
#include "RenderCall.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

A_u_char toByte(double value) noexcept
{
	return static_cast<A_u_char>(std::lround(std::clamp(value, 0.0, 1.0) * PF_MAX_CHAN8));
}

PF_UnionablePixel toPixel(const RGB& color) noexcept
{
	PF_UnionablePixel pixel{};
	pixel.alpha = PF_MAX_CHAN8;
	pixel.red = toByte(color.r);
	pixel.green = toByte(color.g);
	pixel.blue = toByte(color.b);
	return pixel;
}

/*! The entries as Adobe takes them: the labels with a mark between them, and "(-" for a line. */
std::string popupText(const ParamSpec& spec)
{
	std::string text;
	for (const PopupEntry& entry : spec.entries) {
		text += text.empty() ? "" : "|";
		text += entry.isSeparator() ? "(-" : entry.label;
	}
	return text;
}

/*! The definition of a parameter. `text` holds what it points at. */
PF_ParamDef definitionOf(const PF_InData& in, const ParamSpec& spec, bool offered, bool drawsControl, std::string& text)
{
	PF_ParamDef def{};
	def.uu.id = static_cast<A_long>(spec.id);
	copyText(spec.name, def.PF_DEF_NAME, sizeof def.PF_DEF_NAME);
	if (!offered) {
		def.param_type = PF_Param_NO_DATA;
		def.ui_flags = PF_PUI_INVISIBLE;
		return def;
	}
	def.flags = (spec.notifies ? PF_ParamFlag_SUPERVISE : 0) | (spec.animates ? 0 : PF_ParamFlag_CANNOT_TIME_VARY) | (spec.collapsed ? PF_ParamFlag_START_COLLAPSED : 0);
	def.ui_flags = spec.hidden ? PF_PUI_INVISIBLE : PF_PUI_NONE;
	if (drawsControl) {
		def.ui_flags |= PF_PUI_CONTROL;
		def.ui_width = static_cast<A_short>(spec.controlWidth);
		def.ui_height = static_cast<A_short>(spec.controlHeight);
	}
	switch (spec.type) {
	case ParamType::FloatSlider: {
		PF_FloatSliderDef& slider = def.u.fs_d;
		def.param_type = PF_Param_FLOAT_SLIDER;
		slider.value = spec.defaultValue.toDouble();
		slider.dephault = static_cast<PF_FpShort>(slider.value);
		slider.valid_min = static_cast<PF_FpShort>(spec.min);
		slider.valid_max = static_cast<PF_FpShort>(spec.max);
		slider.slider_min = static_cast<PF_FpShort>(spec.sliderMin);
		slider.slider_max = static_cast<PF_FpShort>(spec.sliderMax);
		slider.precision = static_cast<PF_Precision>(spec.precision);
		slider.display_flags = static_cast<PF_ValueDisplayFlags>(spec.display == SliderDisplay::Percent ? PF_ValueDisplayFlag_PERCENT : spec.display == SliderDisplay::PixelValue ? PF_ValueDisplayFlag_PIXEL : PF_ValueDisplayFlag_NONE);
		break;
	}
	case ParamType::Angle:
		def.param_type = PF_Param_ANGLE;
		def.u.ad.value = def.u.ad.dephault = toFixed(spec.defaultValue.toDouble());
		break;
	case ParamType::Checkbox:
		def.param_type = PF_Param_CHECKBOX;
		def.u.bd.value = spec.defaultValue.toBool() ? 1 : 0;
		def.u.bd.dephault = static_cast<PF_Boolean>(def.u.bd.value);
		text = spec.label;
		def.u.bd.u.PF_DEF_NAMEPTR = text.c_str();
		break;
	case ParamType::Popup:
		def.param_type = PF_Param_POPUP;
		def.u.pd.value = spec.defaultValue.toInt();
		def.u.pd.dephault = static_cast<A_short>(def.u.pd.value);
		def.u.pd.num_choices = static_cast<A_short>(spec.entries.size());
		text = popupText(spec);
		def.u.pd.u.PF_DEF_NAMESPTR = text.c_str();
		break;
	case ParamType::Color:
		def.param_type = PF_Param_COLOR;
		def.u.cd.value = def.u.cd.dephault = toPixel(spec.defaultValue.as<RGB>());
		break;
	case ParamType::Point: {
		const Point2D percent = spec.defaultValue.as<Point2D>();
		def.param_type = PF_Param_POINT;
		def.u.td.x_value = def.u.td.x_dephault = toFixed(percent.x);
		def.u.td.y_value = def.u.td.y_dephault = toFixed(percent.y);
		break;
	}
	case ParamType::Point3D: {
		const Point3D percent = spec.defaultValue.as<Point3D>();
		def.param_type = PF_Param_POINT_3D;
		def.u.point3d_d.x_value = def.u.point3d_d.x_dephault = percent.x;
		def.u.point3d_d.y_value = def.u.point3d_d.y_dephault = percent.y;
		def.u.point3d_d.z_value = def.u.point3d_d.z_dephault = percent.z;
		break;
	}
	case ParamType::Layer:
		def.param_type = PF_Param_LAYER;
		def.u.ld.dephault = spec.layer == LayerDefault::Self ? PF_LayerDefault_MYSELF : PF_LayerDefault_NONE;
		break;
	case ParamType::Path:
		def.param_type = PF_Param_PATH;
		break;
	case ParamType::Arbitrary:
		def.param_type = PF_Param_ARBITRARY_DATA;
		def.u.arb_d.id = static_cast<A_short>(spec.id);
		def.u.arb_d.dephault = newArbitrary(in, spec.arbitrary->make());
		// Without a control of the effect the panel has nothing to show.
		def.ui_flags |= drawsControl ? PF_PUI_NONE : PF_PUI_NO_ECW_UI;
		break;
	case ParamType::TopicStart:
		def.param_type = PF_Param_GROUP_START;
		break;
	case ParamType::TopicEnd:
		def.param_type = PF_Param_GROUP_END;
		break;
	case ParamType::Button:
		def.param_type = PF_Param_BUTTON;
		text = spec.label;
		def.u.button_d.u.PF_DEF_NAMESPTR = text.c_str();
		break;
	}
	return def;
}

/*! A parameter from the host, which goes back on every way out. */
class CheckedOutParam {
public:
	CheckedOutParam(const PF_InData& in, int index, const TimeArguments& at) : in_(in)
	{
		require(in.inter.checkout_param(in.effect_ref, index, at.time, at.step, at.scale, &def_), "checkout_param");
	}
	~CheckedOutParam() { in_.inter.checkin_param(in_.effect_ref, &def_); }
	CheckedOutParam(const CheckedOutParam&) = delete;
	CheckedOutParam& operator=(const CheckedOutParam&) = delete;
	const PF_ParamDef& def() const noexcept { return def_; }

private:
	const PF_InData& in_;
	PF_ParamDef def_{};
};

std::optional<A_long> fitting(std::int64_t value) noexcept
{
	if (value < std::numeric_limits<A_long>::min() || value > std::numeric_limits<A_long>::max()) {
		return std::nullopt;
	}
	return static_cast<A_long>(value);
}

}  // namespace

void addParams(const PF_InData& in, PF_OutData& out, const ParamTable& params, const HostProfile& profile)
{
	for (const ParamSpec& spec : params.specs()) {
		std::string text;
		const bool takesControl = profile.supports(Capability::CustomUI) && (spec.type == ParamType::Arbitrary || profile.supports(Capability::CustomUIOnStandardParameters));
		PF_ParamDef def = definitionOf(in, spec, spec.isOfferedBy(profile), spec.hasControl() && takesControl, text);
		if (spec.oldProjectValue && spec.isOfferedBy(profile)) {
			def.flags |= PF_ParamFlag_USE_VALUE_FOR_OLD_PROJECTS;
			setValue(in, spec, *spec.oldProjectValue, def);
		}
		// The index -1 adds at the end. The host owns the values of an arbitrary parameter from here on.
		if (Error error = hostError(in.inter.add_param(in.effect_ref, -1, &def), "add_param")) {
			throw AEGripException(error.with("parameter", spec.name));
		}
	}
	out.num_params = params.hostCount();
}

ParamValue valueOf(const PF_InData& in, const ParamSpec& spec, const PF_ParamDef& def)
{
	switch (spec.type) {
	case ParamType::FloatSlider:
		return {Value(def.u.fs_d.value), nullptr};
	case ParamType::Angle: {
		const Suite<PF_AngleParamSuite1> suite(in);
		A_FpLong degrees = fromFixed(def.u.ad.value);
		if (suite) {
			require(suite->PF_GetFloatingPointValueFromAngleDef(in.effect_ref, &def, &degrees), "PF_GetFloatingPointValueFromAngleDef");
		}
		return {Value(degrees), nullptr};
	}
	case ParamType::Checkbox:
		return {Value(def.u.bd.value != 0), nullptr};
	case ParamType::Popup:
		return {Value(static_cast<int>(def.u.pd.value)), nullptr};
	case ParamType::Color: {
		const Suite<PF_ColorParamSuite1> suite(in);
		if (suite) {
			// The bytes of the definition hold 8 bits a channel. The suite gives the color the user chose.
			PF_PixelFloat color{};
			require(suite->PF_GetFloatingPointColorFromColorDef(in.effect_ref, &def, &color), "PF_GetFloatingPointColorFromColorDef");
			return {Value(RGB{static_cast<double>(color.red), static_cast<double>(color.green), static_cast<double>(color.blue)}), nullptr};
		}
		const PF_UnionablePixel& color = def.u.cd.value;
		return {Value(RGB{color.red / 255.0, color.green / 255.0, color.blue / 255.0}), nullptr};
	}
	case ParamType::Point: {
		const Suite<PF_PointParamSuite1> suite(in);
		A_FloatPoint point{fromFixed(def.u.td.x_value), fromFixed(def.u.td.y_value)};
		if (suite) {
			require(suite->PF_GetFloatingPointValueFromPointDef(in.effect_ref, &def, &point), "PF_GetFloatingPointValueFromPointDef");
		}
		return {Value(Point2D{point.x, point.y}), nullptr};
	}
	case ParamType::Point3D:
		return {Value(Point3D{def.u.point3d_d.x_value, def.u.point3d_d.y_value, def.u.point3d_d.z_value}), nullptr};
	case ParamType::Arbitrary:
		return {{}, arbitraryIn(in, def.u.arb_d.value)};
	default:
		return {};
	}
}

void setValue(const PF_InData& in, const ParamSpec& spec, const ParamValue& value, PF_ParamDef& def)
{
	switch (spec.type) {
	case ParamType::FloatSlider:
		def.u.fs_d.value = value.value.toDouble();
		break;
	case ParamType::Angle:
		def.u.ad.value = toFixed(value.value.toDouble());
		break;
	case ParamType::Checkbox:
		def.u.bd.value = value.value.toBool() ? 1 : 0;
		break;
	case ParamType::Popup:
		def.u.pd.value = value.value.toInt();
		break;
	case ParamType::Color:
		def.u.cd.value = toPixel(value.value.as<RGB>());
		break;
	case ParamType::Point: {
		const Point2D point = value.value.as<Point2D>();
		def.u.td.x_value = toFixed(point.x);
		def.u.td.y_value = toFixed(point.y);
		break;
	}
	case ParamType::Point3D: {
		const Point3D point = value.value.as<Point3D>();
		def.u.point3d_d.x_value = point.x;
		def.u.point3d_d.y_value = point.y;
		def.u.point3d_d.z_value = point.z;
		break;
	}
	case ParamType::Arbitrary:
		replaceArbitrary(in, def.u.arb_d.value, value.arbitrary);
		break;
	default:
		break;
	}
}

TimeArguments timeArguments(const PF_InData& in, HostTime time) noexcept
{
	const std::int64_t hostScale = std::max<std::int64_t>(in.time_scale, 1);
	if (const std::optional<HostTime> exact = time.atScale(hostScale)) {
		if (const std::optional<A_long> value = fitting(exact->value())) {
			return {*value, in.time_step, in.time_scale};
		}
	}
	const double step = static_cast<double>(in.time_step) / static_cast<double>(hostScale);
	const std::optional<A_long> value = fitting(time.value());
	const std::optional<A_long> scale = fitting(time.scale());
	if (value && scale) {
		const double scaled = std::clamp(std::round(step * static_cast<double>(*scale)), 1.0, 2147483647.0);
		return {*value, static_cast<A_long>(scaled), static_cast<A_u_long>(*scale)};
	}
	const double nearest = std::clamp(std::round(time.seconds() * static_cast<double>(hostScale)), -2147483647.0, 2147483647.0);
	return {static_cast<A_long>(nearest), in.time_step, in.time_scale};
}

ParamValue checkedOutValue(const PF_InData& in, const ParamSpec& spec, int index, HostTime time)
{
	const CheckedOutParam param(in, index, timeArguments(in, time));
	return valueOf(in, spec, param.def());
}

PathData checkedOutPath(const PF_InData& in, int index, HostTime time)
{
	const Suite<PF_PathQuerySuite1> masks(in);
	const Suite<PF_PathDataSuite1> data(in);
	if (!masks || !data) {
		return {};
	}
	const TimeArguments at = timeArguments(in, time);
	const CheckedOutParam param(in, index, at);
	const PF_PathID id = param.def().u.path_d.path_id;
	if (id == PF_PathID_NONE) {
		return {};
	}
	PF_PathOutlinePtr outline = nullptr;
	require(masks->PF_CheckoutPath(in.effect_ref, id, at.time, at.step, at.scale, &outline), "PF_CheckoutPath");
	if (outline == nullptr) {
		// The mask was deleted.
		return {};
	}
	/*! Gives the mask back on every way out. */
	struct CheckIn {
		const PF_InData& in;
		const PF_PathQuerySuite1& masks;
		PF_PathID id;
		PF_PathOutlinePtr outline;
		~CheckIn() { masks.PF_CheckinPath(in.effect_ref, id, FALSE, outline); }
	} checkIn{in, *masks.operator->(), id, outline};

	PF_Boolean open = FALSE;
	A_long segments = 0;
	require(data->PF_PathIsOpen(in.effect_ref, outline, &open), "PF_PathIsOpen");
	require(data->PF_PathNumSegments(in.effect_ref, outline, &segments), "PF_PathNumSegments");
	// The last vertex of a closed path is its first one again.
	const A_long count = open != FALSE ? segments + 1 : segments;
	const Point2D scale{ratioOf(in.downsample_x), ratioOf(in.downsample_y)};
	std::vector<PathVertex> vertices;
	for (A_long i = 0; i < count; ++i) {
		PF_PathVertex vertex{};
		require(data->PF_PathVertexInfo(in.effect_ref, outline, i, &vertex), "PF_PathVertexInfo");
		PathVertex out;
		out.location = {vertex.x * scale.x, vertex.y * scale.y};
		out.inTangent = {vertex.tan_in_x * scale.x, vertex.tan_in_y * scale.y};
		out.outTangent = {vertex.tan_out_x * scale.x, vertex.tan_out_y * scale.y};
		out.style = PathStyle::Bezier;
		vertices.push_back(out);
	}
	return PathData(vertices, open == FALSE);
}

// ---- CommandParams ----------------------------------------------------------------------------------

Error CommandParams::readCurrent(const ParamSpec& spec, int index, ParamValue& out)
{
	out = params_ != nullptr ? valueOf(in_, spec, *params_[index]) : checkedOutValue(in_, spec, index, HostTime(in_.current_time, in_.time_scale));
	return Error::none();
}

Error CommandParams::write(const ParamSpec& spec, int index, const ParamValue& value)
{
	if (params_ == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The application does not support this change.", "this command takes no parameter values").with("parameter", spec.name);
	}
	PF_ParamDef& def = *params_[index];
	setValue(in_, spec, value, def);
	def.uu.change_flags = PF_ChangeFlag_CHANGED_VALUE;
	return Error::none();
}

Error CommandParams::readAt(const ParamSpec& spec, int index, HostTime time, ParamValue& out)
{
	out = checkedOutValue(in_, spec, index, time);
	return Error::none();
}

Result<std::vector<HostTime>> CommandParams::keyTimes(const ParamSpec& spec, int index)
{
	const Suite<PF_ParamUtilsSuite3> suite(in_);
	if (!suite) {
		return Error::make(ErrorCode::Unsupported, "The application does not support this request.", "the host does not tell a parameter's keyframes").with("parameter", spec.name);
	}
	PF_KeyIndex count = 0;
	require(suite->PF_GetKeyframeCount(in_.effect_ref, index, &count), "PF_GetKeyframeCount");
	std::vector<HostTime> times;
	// A parameter without keyframes answers with a negative number.
	for (PF_KeyIndex key = 0; key < count; ++key) {
		A_long time = 0;
		A_u_long scale = 1;
		require(suite->PF_KeyIndexToTime(in_.effect_ref, index, key, &time, &scale), "PF_KeyIndexToTime");
		times.emplace_back(time, scale);
	}
	return times;
}

Rational CommandParams::frameRate() const
{
	return bridge::frameRate(in_);
}

std::optional<ClipInfo> CommandParams::clip() const
{
	return clipInfo(in_, profile_);
}

Error CommandParams::readInput(HostTime time, const InputUse& use)
{
	return profile_.supports(Capability::Aegp) ? readInputFrame(in_, plugin_, time, use) : ParamHost::readInput(time, use);
}

std::unique_ptr<ProgressDialog> CommandParams::startProgress(const std::string& title)
{
	return newProgressDialog(in_, title);
}

PF_ParamDef& CommandParams::shown(int index)
{
	return shown_.try_emplace(index, *params_[index]).first->second;
}

void CommandParams::show(int index)
{
	const Suite<PF_ParamUtilsSuite3> suite(in_);
	require(suite.required().PF_UpdateParamUI(in_.effect_ref, index, &shown(index)), "PF_UpdateParamUI");
}

Error CommandParams::setEnabled(const ParamSpec&, int index, bool enabled)
{
	PF_ParamDef& def = shown(index);
	const bool isEnabled = (def.ui_flags & PF_PUI_DISABLED) == 0;
	if (isEnabled != enabled) {
		def.ui_flags ^= PF_PUI_DISABLED;
		show(index);
	}
	return Error::none();
}

Error CommandParams::setName(const ParamSpec&, int index, const std::string& name)
{
	PF_ParamDef& def = shown(index);
	if (name != def.PF_DEF_NAME) {
		copyText(name, def.PF_DEF_NAME, sizeof def.PF_DEF_NAME);
		show(index);
	}
	return Error::none();
}

Error CommandParams::setHidden(const ParamSpec&, int index, bool hidden)
{
	// After Effects reads the invisible flag once. Its panel follows a flag of the parameter's stream
	// (Q-AE-007).
	if (profile_.has(Quirk::InvisibleNotDynamicInAE)) {
		hideStream(index, hidden);
		return Error::none();
	}
	PF_ParamDef& def = shown(index);
	const bool isHidden = (def.ui_flags & PF_PUI_INVISIBLE) != 0;
	if (isHidden != hidden) {
		def.ui_flags ^= PF_PUI_INVISIBLE;
		show(index);
	}
	return Error::none();
}

void CommandParams::hideStream(int index, bool hidden)
{
	const Suite<AEGP_PFInterfaceSuite1> effects(in_);
	const Suite<AEGP_EffectSuite4> effectLife(in_);
	const Suite<AEGP_StreamSuite5> streams(in_);
	const Suite<AEGP_DynamicStreamSuite4> flags(in_);
	/*! Frees the two references on every way out. */
	struct References {
		const AEGP_EffectSuite4& effectLife;
		const AEGP_StreamSuite5& streams;
		AEGP_EffectRefH effect{nullptr};
		AEGP_StreamRefH stream{nullptr};
		~References()
		{
			if (stream != nullptr) {
				streams.AEGP_DisposeStream(stream);
			}
			if (effect != nullptr) {
				effectLife.AEGP_DisposeEffect(effect);
			}
		}
	} held{effectLife.required(), streams.required()};
	require(effects.required().AEGP_GetNewEffectForEffect(plugin_, in_.effect_ref, &held.effect), "AEGP_GetNewEffectForEffect");
	require(held.streams.AEGP_GetNewEffectStreamByIndex(plugin_, held.effect, index, &held.stream), "AEGP_GetNewEffectStreamByIndex");
	AEGP_DynStreamFlags now = 0;
	require(flags.required().AEGP_GetDynamicStreamFlags(held.stream, &now), "AEGP_GetDynamicStreamFlags");
	if (((now & AEGP_DynStreamFlag_HIDDEN) != 0) != hidden) {
		require(flags->AEGP_SetDynamicStreamFlag(held.stream, AEGP_DynStreamFlag_HIDDEN, FALSE, hidden ? TRUE : FALSE), "AEGP_SetDynamicStreamFlag");
	}
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
