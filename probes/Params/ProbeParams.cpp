// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeParams.cpp
	@brief Every type of parameter: what a render reads, what a write does, and how it looks.
*/
#include "../common/ProbeButton.hpp"
#include "../common/ProbeModule.hpp"
#include "../common/ProbeNote.hpp"

#include <aegrip/ae/effect/FrameKernel.hpp>

AEGRIP_DECLARE_KERNEL(ProbePixels);

using namespace aegrip;
using probe::Fields;
using probe::Note;

namespace {

/*! Changes a parameter with Adobe's functions alone, for what AEGrip refuses or does in another way. */
template <typename Change>
void changeRaw(const char* event, int index, bool isValue, const Change& change)
{
	const raw::EntryArguments* call = probe::currentCall();
	if (call == nullptr || call->params == nullptr) {
		return;
	}
	if (isValue) {
		change(*call->params[index]);
		call->params[index]->uu.change_flags = PF_ChangeFlag_CHANGED_VALUE;
		probe::write(event, Fields().add("index", index));
		return;
	}
	probe::withSuite<PF_ParamUtilsSuite3>(kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3, [&](const PF_ParamUtilsSuite3& suite, const PF_InData& in) {
		PF_ParamDef copy = *call->params[index];
		change(copy);
		probe::write(event, Fields().add("index", index).add("ui_flags", copy.ui_flags).add("error", suite.PF_UpdateParamUI(in.effect_ref, index, &copy)));
	});
}

/*! Adds two keyframes to a parameter from its button (Q-ADOBE-ANY-012). */
void addKeyframes(int index)
{
	probe::withSuite<AEGP_PFInterfaceSuite1>(kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1, [index](const AEGP_PFInterfaceSuite1& effects, const PF_InData& in) {
		probe::withSuite<AEGP_StreamSuite5>(kAEGPStreamSuite, kAEGPStreamSuiteVersion5, [&](const AEGP_StreamSuite5& streams, const PF_InData&) {
			probe::withSuite<AEGP_KeyframeSuite5>(kAEGPKeyframeSuite, kAEGPKeyframeSuiteVersion5, [&](const AEGP_KeyframeSuite5& keys, const PF_InData&) {
				probe::withSuite<AEGP_EffectSuite4>(kAEGPEffectSuite, kAEGPEffectSuiteVersion4, [&](const AEGP_EffectSuite4& references, const PF_InData&) {
					AEGP_EffectRefH effect = nullptr;
					AEGP_StreamRefH stream = nullptr;
					A_Err code = effects.AEGP_GetNewEffectForEffect(probe::pluginId(), in.effect_ref, &effect);
					if (code == A_Err_NONE) {
						code = streams.AEGP_GetNewEffectStreamByIndex(probe::pluginId(), effect, index, &stream);
					}
					for (int i = 0; i < 2 && code == A_Err_NONE; ++i) {
						const A_Time time{i, 1};
						AEGP_KeyframeIndex key = 0;
						code = keys.AEGP_InsertKeyframe(stream, AEGP_LTimeMode_LayerTime, &time, &key);
						if (code == A_Err_NONE) {
							AEGP_StreamValue2 value{};
							value.streamH = stream;
							value.val.one_d = 20 + 60 * i;
							code = keys.AEGP_SetKeyframeValue(stream, key, &value);
						}
						probe::write("keyframe", Fields().add("second", i).add("key", key).add("error", code));
					}
					if (stream != nullptr) {
						streams.AEGP_DisposeStream(stream);
					}
					if (effect != nullptr) {
						references.AEGP_DisposeEffect(effect);
					}
				});
			});
		});
	});
}

class ProbeParams final : public Effect {
	static constexpr LayerRequest kSource{1};
	static constexpr LayerRequest kOther{2};

	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe Params";
		effect.matchName = "BELI AEGrip Probe Params";
		effect.category = "AEGrip Probes";
		effect.version = {0, 1, 0};
		effect.about = "Logs the values of every type of parameter.";
		effect.rendersOnGpu = true;
		effect.updatesParameterUI = true;
	}

	void declareParams(ParamDeclarations& params) override
	{
		number_ = params.floatSlider(1, "Number").range(-1000, 1000).slider(0, 100).defaultValue(12.5).notifies();
		whole_ = params.integerSlider(2, "Whole number").range(0, 20).defaultValue(7);
		angle_ = params.angle(3, "Angle").defaultValue(30);
		check_ = params.checkbox(4, "Check").defaultValue(true);
		popup_ = params.popup(5, "Popup", {{"first", "First"}, {"second", "Second"}, PopupEntry::separator(), {"fourth", "Fourth"}}).defaultEntry("second");
		color_ = params.color(6, "Color").defaultValue(RGB{0.25, 0.5, 0.75}).notifies();
		point_ = params.point(7, "Point").defaultValue(Point2D{25, 75});
		point3D_ = params.point3D(8, "Point 3D").defaultValue(Point3D{25, 75, 10});
		layer_ = params.layer(9, "Layer or track");
		path_ = params.path(10, "Mask");
		note_ = params.arbitrary<Note>(11, "Note").defaultValue(Note{3});
		params.topic(20, 21, "Look", [&] {
			hidden_ = params.checkbox(22, "Hide the target").notifies().notAnimated();
			disabled_ = params.checkbox(23, "Disable the target").notifies().notAnimated();
			renamed_ = params.checkbox(24, "Rename the target").notifies().notAnimated();
			target_ = params.floatSlider(25, "Target").defaultValue(50);
			rawTarget_ = params.floatSlider(26, "Raw target").defaultValue(50);
			rawHide_ = probe::button(params, 27, "Raw target", "Hide raw");
			rawShow_ = probe::button(params, 28, "Raw target", "Show raw");
			rawLook_ = probe::button(params, 29, "Raw target", "Disable and rename raw");
		});
		params.topic(30, 31, "Writes", [&] {
			write_ = probe::button(params, 32, "Write", "Add 10 to Number");
			rawWrite_ = probe::button(params, 33, "Raw write", "Add 10 to Number raw");
			keys_ = probe::button(params, 34, "Keyframes", "Add two to Number");
			read_ = probe::button(params, 35, "Read", "Write to log");
			noteWrite_ = probe::button(params, 36, "Note", "Add 1 to Note");
		});
	}

	Error paramChanged(ParamChange& change) const override
	{
		const ParamTable& table = change.table();
		if (change.is(write_)) {
			const Error error = change.set(number_, change.value(number_) + 10);
			probe::write("write", Fields().add("ok", error.ok()).add("detail", error.message()));
		} else if (change.is(noteWrite_)) {
			const Error error = change.set(note_, Note{change.value(note_).value + 1});
			probe::write("write_note", Fields().add("ok", error.ok()).add("detail", error.message()));
		} else if (change.is(rawWrite_)) {
			changeRaw("raw_write", table.indexOf(number_.id), true, [](PF_ParamDef& def) { def.u.fs_d.value += 10; });
		} else if (change.is(rawHide_) || change.is(rawShow_)) {
			const bool hides = change.is(rawHide_);
			changeRaw("raw_look", table.indexOf(rawTarget_.id), false, [hides](PF_ParamDef& def) { def.ui_flags = hides ? def.ui_flags | PF_PUI_INVISIBLE : def.ui_flags & ~PF_PUI_INVISIBLE; });
		} else if (change.is(rawLook_)) {
			changeRaw("raw_look", table.indexOf(rawTarget_.id), false, [](PF_ParamDef& def) {
				def.ui_flags |= PF_PUI_DISABLED;
				std::snprintf(def.PF_DEF_NAME, sizeof def.PF_DEF_NAME, "%s", "Raw new name");
			});
		} else if (change.is(keys_)) {
			addKeyframes(table.indexOf(number_.id));
		}
		logValues("change_values", change);
		return Error::none();
	}

	Error updateParamsUI(ParamAppearance& params, const Instance&) const override
	{
		const Error hidden = params.setHidden(target_, params.value(hidden_));
		const Error enabled = params.setEnabled(target_, !params.value(disabled_));
		const Error named = params.setName(target_, params.value(renamed_) ? "Target, new name" : "Target");
		probe::write("look", Fields().add("hidden_ok", hidden.ok()).add("enabled_ok", enabled.ok()).add("name_ok", named.ok()));
		return Error::none();
	}

	Error preRender(PreRender& pre) const override
	{
		pre.request(kSource, pre.requested());
		pre.request(kOther, layer_, pre.requested());
		pre.resultFrom(kSource);
		return Error::none();
	}

	Error render(const RenderFrame& frame) const override
	{
		logValues("render_values", frame);
		Fields facts;
		facts.add("gpu", frame.isGpu()).add("downsample", {frame.info().downsample.x, frame.info().downsample.y}).add("layer_width", frame.info().layerWidth).add("layer_height", frame.info().layerHeight);
		facts.add("layer_connected", frame.snapshot().layer(kOther)->extent.connected).add("whole", frame.value(whole_)).add("check", frame.value(check_));
		const PathData& path = frame.path(path_);
		facts.add("vertices", path.vertices().size());
		if (!path.empty()) {
			facts.add("first_vertex", {path.vertices().front().location.x, path.vertices().front().location.y});
		}
		probe::write("render_frame", facts);
		return kernel_.run(frame, {{"mode", 1}}, {kSource, kOther});
	}

	/*! The values that a render and a click both read. */
	template <typename Values>
	void logValues(const char* event, const Values& values) const
	{
		const RGB color = values.value(color_);
		const Point2D point = values.value(point_);
		const Point3D point3D = values.value(point3D_);
		Fields facts;
		facts.add("number", values.value(number_)).add("angle", values.value(angle_)).add("popup", values.value(popup_)).add("note", values.value(note_).value);
		facts.add("color", {color.r, color.g, color.b}).add("point", {point.x, point.y}).add("point3d", {point3D.x, point3D.y, point3D.z});
		if (const raw::EntryArguments* call = probe::currentCall(); call != nullptr && call->command == PF_Cmd_USER_CHANGED_PARAM && call->params != nullptr) {
			// The 8-bit form of the color beside the exact one (Q-ADOBE-ANY-008).
			const PF_Pixel& bytes = call->params[6]->u.cd.value;
			facts.add("color_bytes", {static_cast<double>(bytes.alpha), static_cast<double>(bytes.red), static_cast<double>(bytes.green), static_cast<double>(bytes.blue)});
		}
		probe::write(event, facts);
	}

	FloatSliderParam number_;
	IntegerSliderParam whole_;
	AngleParam angle_;
	CheckboxParam check_;
	PopupParam popup_;
	ColorParam color_;
	PointParam point_;
	Point3DParam point3D_;
	LayerParam layer_;
	PathParam path_;
	ArbitraryParam<Note> note_;
	CheckboxParam hidden_;
	CheckboxParam disabled_;
	CheckboxParam renamed_;
	FloatSliderParam target_;
	FloatSliderParam rawTarget_;
	ButtonParam rawHide_;
	ButtonParam rawShow_;
	ButtonParam rawLook_;
	ButtonParam write_;
	ButtonParam rawWrite_;
	ButtonParam keys_;
	ButtonParam read_;
	ButtonParam noteWrite_;
	FrameKernel kernel_{AEGRIP_KERNEL(ProbePixels)};
};

}  // namespace

AEGRIP_PROBE(ProbeParams, {.name = "Params"})
