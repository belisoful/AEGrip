// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Params.hpp"

#include "InputFrames.hpp"

#include "ArbitraryData.hpp"
#include "Clip.hpp"
#include "Composition.hpp"
#include "Fixed.hpp"
#include "RenderCall.hpp"

#include <aegrip/ae/host/SystemServices.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <optional>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

/*! Two keyframes of a parameter lie at least this part of a frame apart. */
constexpr double kKeyDistance = 1e-3;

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
std::string popupText(const std::vector<PopupEntry>& entries)
{
	std::string text;
	for (const PopupEntry& entry : entries) {
		text += text.empty() ? "" : "|";
		text += entry.isSeparator() ? "(-" : entry.label;
	}
	return text;
}

/*! Keeps a text for the rest of the session, because Adobe does not say how long the host reads it. One
    text always has the same address. */
const char* lasting(const std::string& text)
{
	static std::mutex mutex;
	static std::set<std::string> texts;
	const std::lock_guard lock(mutex);
	return texts.insert(text).first->c_str();
}

/*! The definition of a parameter. */
PF_ParamDef definitionOf(const PF_InData& in, const ParamSpec& spec, bool offered, bool drawsControl)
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
		def.u.bd.u.PF_DEF_NAMEPTR = lasting(spec.label);
		break;
	case ParamType::Popup:
		def.param_type = PF_Param_POPUP;
		def.u.pd.value = spec.defaultValue.toInt();
		def.u.pd.dephault = static_cast<A_short>(def.u.pd.value);
		def.u.pd.num_choices = static_cast<A_short>(spec.entries.size());
		def.u.pd.u.PF_DEF_NAMESPTR = lasting(popupText(spec.entries));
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
		def.u.button_d.u.PF_DEF_NAMESPTR = lasting(spec.label);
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

/*! The stream of a parameter, as the AEGP suites edit it. */
class ParamStream {
public:
	ParamStream(const PF_InData& in, AEGP_PluginID plugin, int index) : effects_(in), effectLife_(in), streams_(in)
	{
		static_cast<void>(effectLife_.required());
		try {
			require(effects_.required().AEGP_GetNewEffectForEffect(plugin, in.effect_ref, &effect_), "AEGP_GetNewEffectForEffect");
			require(streams_.required().AEGP_GetNewEffectStreamByIndex(plugin, effect_, index, &stream_), "AEGP_GetNewEffectStreamByIndex");
		} catch (...) {
			free();
			throw;
		}
	}
	~ParamStream() { free(); }
	ParamStream(const ParamStream&) = delete;
	ParamStream& operator=(const ParamStream&) = delete;
	AEGP_StreamRefH handle() const noexcept { return stream_; }

private:
	void free() noexcept
	{
		if (stream_ != nullptr) {
			streams_->AEGP_DisposeStream(stream_);
		}
		if (effect_ != nullptr) {
			effectLife_->AEGP_DisposeEffect(effect_);
		}
	}
	Suite<AEGP_PFInterfaceSuite1> effects_;
	Suite<AEGP_EffectSuite4> effectLife_;
	Suite<AEGP_StreamSuite5> streams_;
	AEGP_EffectRefH effect_{nullptr};
	AEGP_StreamRefH stream_{nullptr};
};

/*! The changes up to the end of the object are one step of the Undo command. */
class UndoGroup {
public:
	UndoGroup(const PF_InData& in, const std::string& name) : suite_(in) { require(suite_.required().AEGP_StartUndoGroup(name.c_str()), "AEGP_StartUndoGroup"); }
	~UndoGroup() { suite_->AEGP_EndUndoGroup(); }
	UndoGroup(const UndoGroup&) = delete;
	UndoGroup& operator=(const UndoGroup&) = delete;

private:
	Suite<AEGP_UtilitySuite6> suite_;
};

/*! A value as a stream holds it. A color of a stream has no limit of 8 bits. */
AEGP_StreamValue2 streamValue(AEGP_StreamRefH stream, const ParamSpec& spec, const Value& value)
{
	AEGP_StreamValue2 out{};
	out.streamH = stream;
	switch (spec.type) {
	case ParamType::Color: {
		const RGB color = value.as<RGB>();
		out.val.color = {1, color.r, color.g, color.b};
		break;
	}
	case ParamType::Point: {
		const Point2D point = value.as<Point2D>();
		out.val.two_d = {point.x, point.y};
		break;
	}
	case ParamType::Point3D: {
		const Point3D point = value.as<Point3D>();
		out.val.three_d = {point.x, point.y, point.z};
		break;
	}
	case ParamType::Checkbox:
		out.val.one_d = value.toBool() ? 1 : 0;
		break;
	default:
		out.val.one_d = value.toDouble();
		break;
	}
	return out;
}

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
		const bool takesControl = profile.supports(Capability::CustomUI) && (spec.type == ParamType::Arbitrary || profile.supports(Capability::CustomUIOnStandardParameters));
		PF_ParamDef def = definitionOf(in, spec, spec.isOfferedBy(profile), spec.hasControl() && takesControl);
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

void nameOptionsButton(const PF_InData& in, const std::string& name, const HostProfile& profile)
{
	if (name.empty() || profile.has(Quirk::NoOptionsButtonRename)) {
		return;
	}
	const Suite<PF_EffectUISuite1> suite(in);
	if (!suite) {
		return;
	}
	if (const Error error = hostError(suite->PF_SetOptionsButtonName(in.effect_ref, name.c_str()), "PF_SetOptionsButtonName")) {
		systemLog().warning("The Options button keeps the host's name: " + error.describe());
	}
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
	out = params_ != nullptr && !rekeyed_.contains(index) ? valueOf(in_, spec, *params_[index]) : checkedOutValue(in_, spec, index, currentTime());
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
	rekeyed_.erase(index);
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

Error CommandParams::editKeys(const ParamSpec& spec, int index, const ParamKeyEdit& edit)
{
	const Suite<AEGP_KeyframeSuite4> keys(in_);
	if (!profile_.supports(Capability::Aegp) || !keys) {
		return ParamHost::editKeys(spec, index, edit);
	}
	const Rational rate = frameRate();
	// A caller's time can come from another suite or from a number of frames, and either is rounded.
	const auto areOne = [rate](HostTime a, HostTime b) { return a == b || std::abs(a.frames(rate) - b.frames(rate)) < kKeyDistance; };
	// The keyframes that stay, in order.
	std::vector<A_Time> kept;
	const auto timeOf = [&](HostTime time) {
		const auto near = std::find_if(kept.begin(), kept.end(), [&](const A_Time& each) { return areOne({each.value, each.scale}, time); });
		if (near != kept.end()) {
			return *near;
		}
		const TimeArguments at = timeArguments(in_, time);
		return A_Time{at.time, at.scale};
	};
	const UndoGroup group(in_, spec.name);
	const ParamStream stream(in_, plugin_, index);
	A_long count = 0;
	require(keys->AEGP_GetStreamNumKFs(stream.handle(), &count), "AEGP_GetStreamNumKFs");
	// Backward, because a removal moves the later ones up. A stream without keyframes can answer with a
	// negative number.
	for (A_long key = count - 1; key >= 0; --key) {
		A_Time time{0, 1};
		require(keys->AEGP_GetKeyframeTime(stream.handle(), key, AEGP_LTimeMode_LayerTime, &time), "AEGP_GetKeyframeTime");
		const HostTime at(time.value, time.scale);
		if (edit.removesAll || std::any_of(edit.removed.begin(), edit.removed.end(), [&](HostTime each) { return areOne(at, each); })) {
			require(keys->AEGP_DeleteKeyframe(stream.handle(), key), "AEGP_DeleteKeyframe");
		} else if (!edit.written.empty()) {
			kept.push_back(time);
		}
	}
	for (const ParamKey& key : edit.written) {
		const A_Time time = timeOf(key.time);
		AEGP_KeyframeIndex place = 0;
		require(keys->AEGP_InsertKeyframe(stream.handle(), AEGP_LTimeMode_LayerTime, &time, &place), "AEGP_InsertKeyframe");
		const AEGP_StreamValue2 value = streamValue(stream.handle(), spec, key.value.value);
		require(keys->AEGP_SetKeyframeValue(stream.handle(), place, &value), "AEGP_SetKeyframeValue");
	}
	noteKeys(index, edit);
	return Error::none();
}

void CommandParams::noteKeys(int index, const ParamKeyEdit& edit)
{
	if (params_ == nullptr) {
		return;
	}
	auto& flags = params_[index]->uu.change_flags;
	// The host stores a plain value after the command, on top of the keyframes. An older one than the new
	// keyframes would replace theirs.
	const bool replacesPlain = !edit.written.empty() && (edit.removesAll || std::any_of(edit.written.begin(), edit.written.end(), [this](const ParamKey& key) { return key.time == currentTime(); }));
	if (replacesPlain) {
		flags &= ~static_cast<PF_ChangeFlags>(PF_ChangeFlag_CHANGED_VALUE);
	}
	if ((flags & PF_ChangeFlag_CHANGED_VALUE) == 0) {
		rekeyed_.insert(index);
	}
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

Error CommandParams::movePlayhead(HostTime time)
{
	if (!profile_.supports(Capability::Aegp)) {
		return ParamHost::movePlayhead(time);
	}
	moveTimeMarker(in_, time);
	return Error::none();
}

Result<std::vector<HostTime>> CommandParams::effectStarts()
{
	return profile_.supports(Capability::Aegp) ? startsOfEffect(in_, plugin_) : ParamHost::effectStarts();
}

Result<std::optional<RGB>> CommandParams::pickColor(const std::string& title, const RGB& start)
{
	const Suite<PFAppSuite4> suite(in_);
	if (profile_.has(Quirk::NoColorPickerDialog) || !suite) {
		return ParamHost::pickColor(title, start);
	}
	const PF_PixelFloat from{1, static_cast<PF_FpShort>(start.r), static_cast<PF_FpShort>(start.g), static_cast<PF_FpShort>(start.b)};
	PF_PixelFloat picked = from;
	// The color goes into a render, so it stays in the project's color space.
	const PF_Err code = suite->PF_AppColorPickerDialog(title.c_str(), &from, TRUE, &picked);
	if (code == PF_Interrupt_CANCEL) {
		return std::optional<RGB>();
	}
	require(code, "PF_AppColorPickerDialog");
	return std::optional<RGB>(RGB{picked.red, picked.green, picked.blue});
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

Error CommandParams::setEntries(const ParamSpec&, int index, const std::vector<PopupEntry>& entries)
{
	PF_ParamDef& def = shown(index);
	const char* text = lasting(popupText(entries));
	// The host's pointer is compared and never read, because Adobe does not say who owns its text.
	if (def.u.pd.u.PF_DEF_NAMESPTR != text) {
		def.u.pd.num_choices = static_cast<A_short>(entries.size());
		def.u.pd.u.PF_DEF_NAMESPTR = text;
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
	const Suite<AEGP_DynamicStreamSuite4> flags(in_);
	const ParamStream stream(in_, plugin_, index);
	AEGP_DynStreamFlags now = 0;
	require(flags.required().AEGP_GetDynamicStreamFlags(stream.handle(), &now), "AEGP_GetDynamicStreamFlags");
	if (((now & AEGP_DynStreamFlag_HIDDEN) != 0) != hidden) {
		require(flags->AEGP_SetDynamicStreamFlag(stream.handle(), AEGP_DynStreamFlag_HIDDEN, FALSE, hidden ? TRUE : FALSE), "AEGP_SetDynamicStreamFlag");
	}
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
