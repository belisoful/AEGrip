// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The bridge with effects of the test program, for what the sample plug-in does not use.
#include "Scripted.hpp"

#include "../minihost/Pipl.hpp"

#include "ae/bridge/Flags.hpp"

#include <new>
#include <stdexcept>
#include <thread>

using namespace scripted;

TEST_F(Bridge, EveryParameterTypeReachesTheHost)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const std::vector<PF_ParamDef>& p = plugin->params;
	ASSERT_EQ(p.size(), 15u);
	const std::vector<PF_ParamType> types{PF_Param_LAYER, PF_Param_FLOAT_SLIDER, PF_Param_FLOAT_SLIDER, PF_Param_GROUP_START, PF_Param_POPUP, PF_Param_COLOR, PF_Param_CHECKBOX, PF_Param_GROUP_END,
	                                      PF_Param_ANGLE, PF_Param_POINT, PF_Param_POINT_3D, PF_Param_LAYER, PF_Param_PATH, PF_Param_ARBITRARY_DATA, PF_Param_BUTTON};
	for (std::size_t i = 0; i < p.size(); ++i) {
		EXPECT_EQ(p[i].param_type, types[i]) << i;
	}
	EXPECT_EQ(p[kRadius].uu.id, 1);
	EXPECT_EQ(std::string(p[kRadius].PF_DEF_NAME), "Radius");
	EXPECT_EQ(p[kRadius].u.fs_d.valid_max, 1000.0f);
	EXPECT_EQ(p[kRadius].u.fs_d.slider_max, 100.0f);
	EXPECT_EQ(p[kCount].u.fs_d.precision, 0);
	EXPECT_EQ(plugin->paramTexts[kMode], "Soft|(-|Hard");
	EXPECT_EQ(p[kMode].u.pd.num_choices, 3);
	EXPECT_EQ(p[kMode].u.pd.dephault, 3);
	EXPECT_TRUE(has(p[kMode].flags, PF_ParamFlag_SUPERVISE));
	EXPECT_EQ(p[kTint].u.cd.dephault.red, 255);
	EXPECT_EQ(p[kTint].u.cd.dephault.green, 128);
	EXPECT_EQ(plugin->paramTexts[kInvert], "On");
	EXPECT_EQ(p[kAngle].u.ad.dephault, 45 << 16);
	EXPECT_EQ(p[kCenter].u.td.x_dephault, 50 << 16);
	EXPECT_EQ(p[kTarget].u.point3d_d.y_dephault, 50.0);
	EXPECT_TRUE(has(p[kReset].flags, PF_ParamFlag_SUPERVISE)) << "a button always notifies";
}

TEST_F(Bridge, EveryValueArrivesInTheRender)
{
	std::vector<std::string> wrong;
	script.render = [&wrong](const Everything& e, const RenderFrame& frame) {
		const auto check = [&wrong](bool good, const char* what) {
			if (!good) {
				wrong.emplace_back(what);
			}
		};
		check(frame.value(e.radius) == 12.25, "radius");
		check(frame.value(e.count) == 7, "count");
		check(frame.entry(e.mode) == "soft", "mode");
		check(frame.value(e.tint) == aegrip::RGB{0.125, 2.5, 0.75}, "tint");
		check(frame.value(e.invert), "invert");
		check(frame.value(e.angle) == -400.5, "angle");
		check(frame.value(e.center) == aegrip::Point2D{10.5, -3.25}, "center");
		check(frame.value(e.target) == aegrip::Point3D{1, 2, 3}, "target");
		check(frame.value(e.gradient) == Gradient{0.25, 0.5}, "gradient");
		check(frame.instanceData<Note>().text == "new", "note");
		return frame.copy(Everything::kInput);
	};
	const auto apply = [this] {
		AppliedEffect effect(*plugin, layer());
		std::vector<PF_ParamDef>& v = effect.state.values;
		v[kRadius].u.fs_d.value = 12.25;
		v[kCount].u.fs_d.value = 7;
		v[kMode].u.pd.value = 1;
		effect.state.colors[kTint] = {1.0f, 0.125f, 2.5f, 0.75f};
		v[kInvert].u.bd.value = 1;
		v[kAngle].u.ad.value = -400 * 65536 - 32768;
		v[kCenter].u.td.x_value = 10 * 65536 + 32768;
		v[kCenter].u.td.y_value = -3 * 65536 - 16384;
		v[kTarget].u.point3d_d.x_value = 1;
		v[kTarget].u.point3d_d.y_value = 2;
		v[kTarget].u.point3d_d.z_value = 3;
		const Arbitrary gradient(*plugin, kGradient);
		gradient.dispose(v[kGradient].u.arb_d.value);
		v[kGradient].u.arb_d.value = gradient.scan("0.25 0.5");
		return effect.render();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	const Rendered frame = apply();
	EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(wrong, std::vector<std::string>{});
	EXPECT_EQ(frame.result, (PixelRect{0, 0, 40, 30}));
	EXPECT_EQ(frame.at(3, 4).r, ramp(3.5, 4.5, 0).r);

	// Without the exact suites the definitions' own numbers serve. Only a color loses by it.
	wrong.clear();
	ASSERT_EQ(load({kAppID_AfterEffects, {13, 27}, {kPFColorParamSuite, kPFPointParamSuite, kPFAngleParamSuite, kPFIterate8Suite}}), PF_Err_NONE);
	EXPECT_EQ(apply().error, PF_Err_NONE);
	EXPECT_EQ(wrong, std::vector<std::string>{"tint"});
}

TEST_F(Bridge, TheRenderInfoDescribesTheFrame)
{
	RenderInfo info;
	std::mutex mutex;
	script.pre = [&](const Everything&, PreRender& pre) {
		const std::lock_guard lock(mutex);
		info = pre.info();
		pre.request(Everything::kSource, pre.requested());
		pre.resultFrom(Everything::kSource);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, {41, 31, &ramp});
	RenderSettings settings;
	settings.bits = 16;
	settings.time = 2002;
	settings.timeStep = -1001;
	settings.downsampleX = 2;
	settings.downsampleY = 3;
	settings.field = PF_Field_LOWER;
	settings.pixelAspect = {10, 11};
	settings.quality = PF_Quality_LO;
	settings.requested = PixelRect{1, 2, 9, 8};
	ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	EXPECT_EQ(info.time, HostTime(2002, 24000));
	EXPECT_EQ(info.frameRate.num, 24000);
	EXPECT_EQ(info.frameRate.den, 1001);
	EXPECT_EQ(info.requested, *settings.requested);
	EXPECT_EQ(info.layerWidth, 21);
	EXPECT_EQ(info.layerHeight, 11);
	EXPECT_EQ(info.downsample, (aegrip::Point2D{0.5, 1.0 / 3}));
	EXPECT_DOUBLE_EQ(info.pixelAspect, 10.0 / 11);
	EXPECT_EQ(info.field, aegrip::Field::Lower);
	EXPECT_EQ(info.depth, aegrip::BitDepth::UInt15);
	EXPECT_TRUE(info.draft);
	EXPECT_FALSE(info.gpu);
	settings.timeStep = 0;
	settings.quality = PF_Quality_HI;
	ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	EXPECT_EQ(info.frameRate.num, RenderInfo{}.frameRate.num) << "a host without a step";
	EXPECT_FALSE(info.draft);
}

TEST_F(Bridge, OtherTimesReachTheHostExactly)
{
	script.describe = [](auto& d) { d.readsOtherTimes = true; };
	std::vector<double> radii;
	script.pre = [&radii](const Everything& e, PreRender& pre) {
		radii = {pre.value(e.radius), pre.valueAt(e.radius, HostTime(1, 48)), pre.valueAt(e.radius, HostTime(3003, 24000))};
		pre.request(Everything::kSource, pre.requested(), HostTime(1, 48));
		pre.resultFrom(Everything::kSource);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_WIDE_TIME_INPUT));
	AppliedEffect effect(*plugin, {40, 30, [](double, double, double seconds) { return PixelF{static_cast<float>(seconds), 0, 0, 1}; }});
	effect.state.animated[kRadius] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = seconds * 100; };
	RenderSettings settings;
	settings.time = 1001;
	const Rendered frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(radii, (std::vector<double>{1001.0 / 24000 * 100, 1.0 / 48 * 100, 3003.0 / 24000 * 100}));
	EXPECT_EQ(frame.checkouts.at(0).seconds, 1.0 / 48);
	EXPECT_EQ(frame.at(0, 0).r, static_cast<float>(1.0 / 48));
}

TEST_F(Bridge, AnErrorNamesTheEffectAndKeepsTheHostsCode)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	const auto renderWith = [&](std::function<Error()> fail) {
		script.render = [fail](const Everything&, const RenderFrame&) { return fail(); };
		return effect.render();
	};
	Rendered frame = renderWith([] { return Error::make(ErrorCode::Failed, "No light.", "the lamp is off"); });
	EXPECT_EQ(frame.error, PF_Err_INTERNAL_STRUCT_DAMAGED);
	EXPECT_EQ(frame.message, "Everything: No light. (the lamp is off)");
	frame = renderWith([]() -> Error { throw std::runtime_error("sudden"); });
	EXPECT_EQ(frame.message, "Everything: The effect failed. (sudden)");
	frame = renderWith([]() -> Error { throw 5; });
	EXPECT_EQ(frame.error, PF_Err_INTERNAL_STRUCT_DAMAGED);
	frame = renderWith([]() -> Error { throw std::bad_alloc(); });
	EXPECT_EQ(frame.error, PF_Err_OUT_OF_MEMORY);
	frame = renderWith([] { return Error::cancelled(); });
	EXPECT_EQ(frame.error, PF_Interrupt_CANCEL);
	EXPECT_EQ(frame.message, "");
	const std::string longText(400, 'x');
	frame = renderWith([&] { return Error::make(ErrorCode::Failed, longText); });
	EXPECT_EQ(frame.message.size(), 255u) << "cut to what the host holds";
	PF_UserChangedParamExtra extra{99};
	EXPECT_EQ(effect.send(PF_Cmd_USER_CHANGED_PARAM, &extra), PF_Err_INVALID_INDEX);
}

TEST_F(Bridge, IncompleteCommandsFailAndUnknownOnesSucceed)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	for (const PF_Cmd command : {PF_Cmd_SMART_PRE_RENDER, PF_Cmd_SMART_RENDER, PF_Cmd_SMART_RENDER_GPU, PF_Cmd_GPU_DEVICE_SETUP, PF_Cmd_GPU_DEVICE_SETDOWN, PF_Cmd_USER_CHANGED_PARAM,
	                             PF_Cmd_ARBITRARY_CALLBACK, PF_Cmd_GET_EXTERNAL_DEPENDENCIES, PF_Cmd_RENDER}) {
		EXPECT_NE(effect.send(command), PF_Err_NONE) << command;
		EXPECT_TRUE(has(effect.lastFlags, PF_OutFlag_DISPLAY_ERROR_MESSAGE)) << command;
	}
	for (const PF_Cmd command : std::vector<PF_Cmd>{PF_Cmd_FRAME_SETUP, PF_Cmd_EVENT, 4711}) {
		EXPECT_EQ(effect.send(command), PF_Err_NONE) << command;
	}
	PF_SmartRenderInput input{};
	PF_SmartRenderExtra extra{&input, nullptr};
	EXPECT_NE(effect.send(PF_Cmd_SMART_RENDER, &extra), PF_Err_NONE) << "without data from the pre-render";
	aegrip::EffectModule module([]() -> std::unique_ptr<aegrip::Effect> { return std::make_unique<Scripted>(); });
	EXPECT_EQ(module.handle(0, nullptr, nullptr, nullptr, nullptr, nullptr), PF_Err_BAD_CALLBACK_PARAM);
	EXPECT_EQ(seen.back(), Command::SmartRender);
}

TEST_F(Bridge, AWrongDeclarationOrAnOldHostIsRefusedAtSetup)
{
	script.describe = [](auto& d) { d.name.clear(); };
	EXPECT_NE(load(), PF_Err_NONE);
	EXPECT_NE(plugin->message.find("the name is empty"), std::string::npos) << plugin->message;
	script.describe = {};
	EXPECT_NE(load({kAppID_AfterEffects, {13, 2}, {}}), PF_Err_NONE);
	EXPECT_NE(plugin->message, "");
}

// ---- sequence data ----------------------------------------------------------------------------------

TEST_F(Bridge, SequenceDataLivesFromSetupToSetdown)
{
	script.created = [](Instance& instance) {
		instance.edit<Note>().text = "first";
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	Bytes saved;
	{
		AppliedEffect effect(*plugin, layer());
		saved = effect.save();
		EXPECT_EQ(effect.flatten(), saved) << "both ways to save give the same bytes";
	}
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed first"})) << "the effect lives on after a save";
	lives.clear();
	script.created = {};
	{
		AppliedEffect opened(*plugin, layer(), saved);
		EXPECT_EQ(opened.save(), saved);
	}
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed new", "restored first", "destroyed first"}));
}

TEST_F(Bridge, EachStartOfAnEffectHasOneEnd)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_NONE);
		EXPECT_EQ(lives, std::vector<std::string>{"created"}) << "the data was set up already";
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_FLATTEN), PF_Err_NONE);
		{
			AppliedEffect duplicate(*plugin, layer(), bytesOf(effect.state.sequence));
			ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_NONE);
		}
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_FLATTEN), PF_Err_NONE);
	}
	const auto starts = std::count_if(lives.begin(), lives.end(), [](const std::string& each) { return !each.starts_with("destroyed"); });
	EXPECT_EQ(static_cast<std::size_t>(starts) * 2, lives.size());
}

TEST_F(Bridge, DamagedSequenceDataStartsAgainWithTheDefaults)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	Bytes saved = AppliedEffect(*plugin, layer()).save();
	for (std::size_t size = 0; size < saved.size(); ++size) {
		// The host's handle is larger than the data. The rest of it is not part of the form.
		AppliedEffect opened(*plugin, layer(), Bytes(saved.begin(), saved.begin() + static_cast<std::ptrdiff_t>(size)));
		EXPECT_EQ(opened.render().error, PF_Err_NONE) << size;
	}
	for (std::size_t i = 0; i < saved.size(); ++i) {
		Bytes damaged = saved;
		damaged[i] ^= 0xFF;
		AppliedEffect opened(*plugin, layer(), damaged);
		EXPECT_EQ(opened.render().error, PF_Err_NONE) << i;
	}
}

TEST_F(Bridge, DataOfANewerFormKeepsTheAuthorsPart)
{
	script.created = [](Instance& instance) {
		instance.edit<Note>().text = "kept";
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	Bytes newer = AppliedEffect(*plugin, layer()).save();
	newer.at(4) = 2;
	newer.insert(newer.end(), {1, 2, 3});
	lives.clear();
	{
		AppliedEffect opened(*plugin, layer(), newer);
	}
	EXPECT_EQ(lives.back(), "destroyed kept");
}

TEST_F(Bridge, SequenceDataThatCannotBeReadStaysAsItIsUntilAnEdit)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	const Bytes saved = AppliedEffect(*plugin, layer()).save();
	Bytes damaged = saved;
	damaged.at(0) ^= 0xFF;
	Bytes newer = saved;
	// The form of the instance, after the handle's own 12 bytes.
	newer.at(16) = 2;
	for (const Bytes& bytes : {damaged, newer}) {
		// The rest of the host's larger handle cannot be told from the data.
		const auto keeps = [&bytes](const Bytes& now) { return now.size() >= bytes.size() && std::equal(bytes.begin(), bytes.end(), now.begin()); };
		AppliedEffect opened(*plugin, layer(), bytes);
		EXPECT_TRUE(keeps(opened.save()));
		EXPECT_TRUE(keeps(opened.flatten()));
		EXPECT_EQ(opened.change(kReset), PF_Err_NONE);
		EXPECT_TRUE(keeps(opened.save())) << "nothing was edited";
	}
	script.changed = [](const Everything&, ParamChange& change) {
		change.instance().edit<Note>().text = "edited";
		return Error::none();
	};
	AppliedEffect opened(*plugin, layer(), damaged);
	ASSERT_EQ(opened.change(kReset), PF_Err_NONE);
	lives.clear();
	{
		AppliedEffect again(*plugin, layer(), opened.save());
	}
	EXPECT_EQ(lives.back(), "destroyed edited");
}

TEST_F(Bridge, ADuplicateGetsItsOwnIdentityAtTheFirstChange)
{
	std::vector<std::string> ids;
	script.changed = [&ids](const Everything&, ParamChange& change) {
		ids.push_back(change.instance().id());
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect original(*plugin, layer());
	AppliedEffect duplicate(*plugin, layer(), original.save());
	original.change(kReset);
	duplicate.change(kReset);
	duplicate.change(kReset);
	original.change(kReset);
	ASSERT_EQ(ids.size(), 4u);
	EXPECT_NE(ids[0], ids[1]);
	EXPECT_EQ(ids[1], ids[2]) << "the new identity stays";
	EXPECT_EQ(ids[0], ids[3]);
}

TEST_F(Bridge, AChangeOfTheDataReachesTheRenderThreads)
{
	std::string rendered;
	script.render = [&rendered](const Everything&, const RenderFrame& frame) {
		rendered = frame.instanceData<Note>().text;
		return frame.copy(Everything::kInput);
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	effect.render();
	EXPECT_EQ(rendered, "new");
	EXPECT_EQ(effect.renderCopies, 1);
	effect.change(kReset);
	EXPECT_FALSE(has(effect.lastFlags, PF_OutFlag_FORCE_RERENDER)) << "nothing changed";
	script.changed = [](const Everything&, ParamChange& change) {
		change.instance().edit<Note>().text = "edited";
		return Error::none();
	};
	effect.change(kReset);
	EXPECT_TRUE(has(effect.lastFlags, PF_OutFlag_FORCE_RERENDER));
	effect.render();
	EXPECT_EQ(rendered, "edited");
	for (const bool suite : {true, false}) {
		for (const bool flat : {true, false}) {
			rendered.clear();
			RenderSettings settings;
			settings.sequenceSuite = suite;
			settings.flatSequence = flat;
			EXPECT_EQ(effect.render(settings).error, PF_Err_NONE);
			EXPECT_EQ(rendered, "edited") << suite << flat;
		}
	}
	script.changed = [](const Everything&, ParamChange& change) {
		change.instance().edit<Note>().text = "lost";
		return Error::make(ErrorCode::Failed, "No.");
	};
	EXPECT_NE(effect.change(kReset), PF_Err_NONE);
	effect.render();
	EXPECT_EQ(rendered, "edited") << "a failed change leaves the data";
}

// ---- user interface ---------------------------------------------------------------------------------

TEST_F(Bridge, AChangeWritesParameters)
{
	script.changed = [](const Everything& e, ParamChange& change) {
		EXPECT_EQ(change.changed(), 12u);
		EXPECT_EQ(change.value(e.radius), 10.0);
		for (const Error& error : {change.set(e.radius, 33.5), change.set(e.count, 9), change.set(e.invert, true), change.set(e.angle, 720.25), change.set(e.tint, aegrip::RGB{1, 0, 0.5}),
		                           change.set(e.center, aegrip::Point2D{-7.5, 8}), change.set(e.target, aegrip::Point3D{4, 5, 6}), change.set(e.gradient, Gradient{0.5, 0.75})}) {
			EXPECT_TRUE(error.ok()) << error.describe();
		}
		return change.setEntry(e.mode, "soft");
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(kReset), PF_Err_NONE) << effect.message;
	const std::vector<PF_ParamDef>& v = effect.state.values;
	EXPECT_EQ(v[kRadius].u.fs_d.value, 33.5);
	EXPECT_EQ(v[kCount].u.fs_d.value, 9.0);
	EXPECT_EQ(v[kMode].u.pd.value, 1);
	EXPECT_EQ(v[kInvert].u.bd.value, 1);
	EXPECT_EQ(v[kAngle].u.ad.value, 720 * 65536 + 16384);
	EXPECT_EQ(v[kTint].u.cd.value.blue, 128);
	EXPECT_EQ(v[kCenter].u.td.x_value, -7 * 65536 - 32768);
	EXPECT_EQ(v[kTarget].u.point3d_d.z_value, 6.0);
	EXPECT_EQ(Arbitrary(*plugin, kGradient).print(v[kGradient].u.arb_d.value), "0.500000 0.750000");
	EXPECT_EQ(Arbitrary(*plugin, kGradient).print(plugin->params[kGradient].u.arb_d.dephault), "0.000000 1.000000") << "the default is another value";
}

TEST_F(Bridge, ThePanelFollowsTheParameters)
{
	script.describe = [](auto& d) { d.updatesParameterUI = true; };
	script.appearance = [](const Everything& e, ParamAppearance& appearance, const Instance& instance) {
		EXPECT_EQ(instance.data<Note>().text, "new");
		const bool on = appearance.value(e.invert);
		for (const Error& error : {appearance.setEnabled(e.radius, on), appearance.setName(e.radius, on ? "Radius" : "Unused"), appearance.setHidden(e.angle, !on)}) {
			EXPECT_TRUE(error.ok()) << error.describe();
		}
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_SEND_UPDATE_PARAMS_UI));
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE) << effect.message;
	EXPECT_TRUE(has(effect.shown.at(kRadius).ui_flags, PF_PUI_DISABLED));
	EXPECT_EQ(std::string(effect.shown.at(kRadius).PF_DEF_NAME), "Unused");
	EXPECT_EQ(effect.hidden, std::set<int>{kAngle});
	effect.shown.clear();
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE) << effect.message;
	EXPECT_TRUE(effect.shown.empty()) << "the panel already shows it";
	effect.state.values[kInvert].u.bd.value = 1;
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE) << effect.message;
	EXPECT_FALSE(has(effect.shown.at(kRadius).ui_flags, PF_PUI_DISABLED));
	EXPECT_TRUE(effect.hidden.empty());
}

TEST_F(Bridge, DialogsMessagesAndDependenciesReachTheEffect)
{
	script.describe = [](auto& d) { d.optionsDialog = d.externalDependencies = true; };
	script.options = [](Instance& instance, std::string& message) {
		message = "The note is kept.";
		instance.edit<Note>().text = "chosen";
		return Error::none();
	};
	script.message = [](Instance& instance, void* message) {
		*static_cast<std::string*>(message) = instance.data<Note>().text;
		return Error::none();
	};
	script.dependencies = [](bool missingOnly) { return std::string(missingOnly ? "" : "Font A\nFont B"); };
	ASSERT_EQ(load(), PF_Err_NONE);
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_I_DO_DIALOG));
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_I_HAVE_EXTERNAL_DEPENDENCIES));
	AppliedEffect effect(*plugin, layer());
	EXPECT_EQ(effect.send(PF_Cmd_DO_DIALOG), PF_Err_NONE);
	EXPECT_EQ(effect.message, "The note is kept.");
	std::string message;
	EXPECT_EQ(effect.send(PF_Cmd_COMPLETELY_GENERAL, &message), PF_Err_NONE);
	EXPECT_EQ(message, "chosen");
	PF_ExtDependenciesExtra extra{};
	extra.check_type = PF_DepCheckType_ALL_DEPENDENCIES;
	EXPECT_EQ(effect.send(PF_Cmd_GET_EXTERNAL_DEPENDENCIES, &extra), PF_Err_NONE);
	ASSERT_NE(extra.dependencies_strH, nullptr);
	EXPECT_STREQ(static_cast<const char*>(*extra.dependencies_strH), "Font A\nFont B");
	dispose(extra.dependencies_strH);
	for (const PF_DepCheckType type : {PF_DepCheckType_MISSING_DEPENDENCIES, PF_DepCheckType_NONE}) {
		extra.check_type = type;
		EXPECT_EQ(effect.send(PF_Cmd_GET_EXTERNAL_DEPENDENCIES, &extra), PF_Err_NONE);
		EXPECT_EQ(extra.dependencies_strH, nullptr);
	}
}

TEST_F(Bridge, DynamicFlagsFollowTheParameters)
{
	script.describe = [](auto& d) { d.dynamicFlags = d.variesOverTime = true; };
	script.dynamic = [](const Everything& e, const ParamReader& params, DynamicFlags& flags) {
		flags.variesOverTime = params.value(e.invert);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_NON_PARAM_VARY));
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.send(PF_Cmd_QUERY_DYNAMIC_FLAGS), PF_Err_NONE) << effect.message;
	EXPECT_FALSE(has(effect.lastFlags, PF_OutFlag_NON_PARAM_VARY));
	EXPECT_EQ(effect.lastFlags2, plugin->flags2);
	effect.state.values[kInvert].u.bd.value = 1;
	ASSERT_EQ(effect.send(PF_Cmd_QUERY_DYNAMIC_FLAGS), PF_Err_NONE);
	EXPECT_EQ(effect.lastFlags, plugin->flags);
	script.dynamic = [](const Everything&, const ParamReader&, DynamicFlags& flags) {
		flags.readsOtherTimes = true;
		return Error::none();
	};
	EXPECT_NE(effect.send(PF_Cmd_QUERY_DYNAMIC_FLAGS), PF_Err_NONE) << "a flag the descriptor does not state";
}

// ---- arbitrary values -------------------------------------------------------------------------------

TEST_F(Bridge, ArbitraryValuesKeepTheirMeaningThroughEveryCallback)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	const Arbitrary gradient(*plugin, kGradient);
	const PF_ArbitraryH fresh = gradient.make();
	const PF_ArbitraryH fromNothing = gradient.copy(nullptr);
	const PF_ArbitraryH low = gradient.scan("0 4");
	const PF_ArbitraryH high = gradient.scan("2 8");
	const PF_ArbitraryH middle = gradient.interpolate(low, high, 0.25);
	EXPECT_EQ(gradient.compare(fresh, fromNothing), PF_ArbCompare_EQUAL);
	EXPECT_EQ(gradient.compare(low, high), PF_ArbCompare_LESS);
	EXPECT_EQ(gradient.compare(high, low), PF_ArbCompare_MORE);
	EXPECT_EQ(gradient.print(middle), "0.500000 5.000000");
	EXPECT_EQ(gradient.scan("nonsense"), nullptr);
	const Bytes flat = gradient.flatten(middle);
	std::vector<PF_ArbitraryH> damaged;
	for (std::size_t size = 0; size < flat.size(); ++size) {
		damaged.push_back(gradient.unflatten(Bytes(flat.begin(), flat.begin() + static_cast<std::ptrdiff_t>(size))));
		EXPECT_EQ(gradient.print(damaged.back()), gradient.print(fresh)) << "damaged bytes give the default, size " << size;
	}
	damaged.insert(damaged.end(), {fresh, fromNothing, low, high, middle});
	for (const PF_ArbitraryH value : damaged) {
		gradient.dispose(value);
	}
	gradient.dispose(nullptr);
}

TEST_F(Bridge, AnArbitraryValueThatCannotBeReadStaysAsItIsUntilAnEdit)
{
	script.changed = [](const Everything& e, ParamChange& change) { return change.set(e.gradient, Gradient{0.5, 0.75}); };
	ASSERT_EQ(load(), PF_Err_NONE);
	const Arbitrary gradient(*plugin, kGradient);
	AppliedEffect effect(*plugin, layer());
	PF_ArbitraryH& value = effect.state.values[kGradient].u.arb_d.value;
	Bytes stored = gradient.flatten(value);
	// The version of the type stands after the four letters and the form.
	stored.at(6) = 9;
	gradient.dispose(value);
	value = gradient.unflatten(stored);
	const PF_ArbitraryH copy = gradient.copy(value);
	const PF_ArbitraryH fresh = gradient.make();
	EXPECT_EQ(gradient.print(value), gradient.print(fresh)) << "the default shows";
	EXPECT_EQ(gradient.flatten(value), stored);
	EXPECT_EQ(gradient.flatten(copy), stored);
	EXPECT_EQ(gradient.compare(value, copy), PF_ArbCompare_EQUAL);
	EXPECT_EQ(gradient.compare(value, fresh), PF_ArbCompare_NOT_EQUAL);
	ASSERT_EQ(effect.change(kReset), PF_Err_NONE);
	EXPECT_EQ(gradient.print(effect.state.values[kGradient].u.arb_d.value), "0.500000 0.750000");
	EXPECT_NE(gradient.flatten(effect.state.values[kGradient].u.arb_d.value), stored);
	gradient.dispose(copy);
	gradient.dispose(fresh);
}

TEST_F(Bridge, WrongArbitraryCallbacksFail)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	const Arbitrary gradient(*plugin, kGradient);
	PF_ArbParamsExtra extra{};
	extra.id = 4242;
	EXPECT_EQ(gradient.send(extra), PF_Err_UNRECOGNIZED_PARAM_TYPE);
	extra.id = 1;
	EXPECT_EQ(gradient.send(extra), PF_Err_UNRECOGNIZED_PARAM_TYPE) << "a slider";
	extra.id = plugin->params[kGradient].u.arb_d.id;
	extra.which_function = 99;
	EXPECT_EQ(gradient.send(extra), PF_Err_INVALID_CALLBACK);
	for (const PF_FunctionSelector function : {PF_Arbitrary_NEW_FUNC, PF_Arbitrary_COPY_FUNC, PF_Arbitrary_FLAT_SIZE_FUNC, PF_Arbitrary_FLATTEN_FUNC, PF_Arbitrary_UNFLATTEN_FUNC, PF_Arbitrary_INTERP_FUNC,
	                                           PF_Arbitrary_COMPARE_FUNC, PF_Arbitrary_PRINT_SIZE_FUNC, PF_Arbitrary_PRINT_FUNC, PF_Arbitrary_SCAN_FUNC}) {
		extra.which_function = function;
		EXPECT_NE(gradient.send(extra), PF_Err_NONE) << "no place for the answer of " << function;
	}
}

// ---- rendering --------------------------------------------------------------------------------------

TEST_F(Bridge, DependenciesAndLayersReachTheHost)
{
	std::atomic<bool> connected{true};
	script.pre = [&connected](const Everything& e, PreRender& pre) {
		connected = pre.request(Everything::kMatte, e.matte, pre.requested()).connected;
		pre.request(Everything::kSource, pre.requested());
		pre.resultFrom(Everything::kSource);
		pre.dependsOn([](aegrip::ByteWriter& writer) { writer.raw("abc"); });
		return Error::none();
	};
	script.describe = [](auto& d) { d.mixesDependencies = true; };
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	Rendered frame = effect.render();
	const std::string_view mixed(reinterpret_cast<const char*>(frame.dependencies.data()), frame.dependencies.size());
	EXPECT_TRUE(mixed.ends_with("abc"));
	EXPECT_FALSE(connected) << "the matte is None";
	effect.state.layers[kMatte] = {5, 5, &ramp};
	RenderSettings settings;
	settings.requested = PixelRect{20, 20, 30, 30};
	frame = effect.render(settings);
	EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_TRUE(connected) << "a layer outside the request is still connected";
}

TEST_F(Bridge, AnEditOfTheDataChangesTheCacheKeyAndADuplicateSharesIt)
{
	script.describe = [](auto& d) { d.mixesDependencies = true; };
	script.changed = [](const Everything&, ParamChange& change) {
		change.instance().edit<Note>().text = "edited";
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	AppliedEffect other(*plugin, layer());
	const Bytes before = effect.render().dependencies;
	EXPECT_EQ(other.render().dependencies, before);
	ASSERT_EQ(effect.change(kReset), PF_Err_NONE);
	EXPECT_NE(effect.render().dependencies, before);
}

TEST_F(Bridge, AMenuEntryOfAnotherReleaseRendersAsTheDefaultEntry)
{
	std::string entry;
	script.render = [&entry](const Everything& e, const RenderFrame& frame) {
		entry = frame.entry(e.mode);
		return frame.copy(Everything::kInput);
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	effect.state.values[kMode].u.pd.value = 9;
	const Rendered frame = effect.render();
	EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(entry, "hard");
}

TEST_F(Bridge, TheColorUnderZeroAlphaIsAskedForWhenTheHostOrTheEffectNeedsIt)
{
	for (const bool effectReads : {false, true}) {
		script.describe = [effectReads](auto& d) { d.readsTransparentPixels = effectReads; };
		ASSERT_EQ(load(), PF_Err_NONE);
		AppliedEffect effect(*plugin, layer());
		for (const bool hostWants : {false, true}) {
			RenderSettings settings;
			settings.wantsTransparentColor = hostWants;
			const Rendered frame = effect.render(settings);
			ASSERT_EQ(frame.checkouts.size(), 1u);
			EXPECT_EQ(frame.checkouts[0].request.preserve_rgb_of_zero_alpha != FALSE, effectReads || hostWants);
		}
	}
}

TEST_F(Bridge, AnEffectWithoutKernelsRendersOnTheCpuBesideAGpu)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	EXPECT_FALSE(has(plugin->flags2, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32));
	EXPECT_FALSE(plugin->setUpGpu());
	PF_GPUDeviceSetupInput input{PF_GPU_Framework_CUDA, 0};
	PF_GPUDeviceSetupOutput output{};
	PF_GPUDeviceSetupExtra extra{&input, &output};
	EXPECT_EQ(plugin->send(PF_Cmd_GPU_DEVICE_SETUP, &extra), PF_Err_NONE);
	EXPECT_EQ(output.gpu_data, nullptr);
}

TEST_F(Bridge, AHostWithoutTheIterateSuiteRendersOnOneThread)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	const Rendered threaded = AppliedEffect(*plugin, layer()).render();
	ASSERT_EQ(load({kAppID_AfterEffects, {13, 27}, {kPFIterate8Suite}}), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	EXPECT_TRUE(effect.render() == threaded);
	RenderSettings settings;
	settings.cancelAfter = 2;
	EXPECT_EQ(effect.render(settings).error, PF_Interrupt_CANCEL);
}

TEST_F(Bridge, TheEffectSeesEveryCommandFirst)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	plugin->tearDown();
	EXPECT_EQ(seen.front(), Command::GlobalSetup);
	EXPECT_EQ(seen.at(1), Command::ParamsSetup);
	EXPECT_EQ(seen.back(), Command::GlobalSetdown);
	EXPECT_EQ(lives.back(), "teardown");
	EXPECT_EQ(aegrip::toString(Command::SmartPreRender), "SmartPreRender");
	EXPECT_EQ(aegrip::toString(Command::CompletelyGeneral), "CompletelyGeneral");
	EXPECT_EQ(aegrip::toString(static_cast<Command>(200)), "Unknown");
}

TEST_F(Bridge, OnlyABuildWithABackendDeclaresAGpuRender)
{
	const auto onGpu = [](auto& d) { d.rendersOnGpu = true; };
	const sample::Declared declared = sample::declare({}, onGpu);
	const aegrip::EffectFlags& flags = declared.declaration->flags();
	const aegrip::bridge::OutFlags with = aegrip::bridge::outFlags(flags, true);
	const aegrip::bridge::OutFlags without = aegrip::bridge::outFlags(flags, false);
	EXPECT_EQ(with.second, without.second | PF_OutFlag2_SUPPORTS_GPU_RENDER_F32);
	EXPECT_FALSE(has(without.second, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32));
	EXPECT_EQ(with.first, without.first);

	script.describe = onGpu;
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(has(plugin->flags2, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32), aegrip::bridge::kHasGpuBackend);
	const minihost::Pipl pipl = minihost::Pipl::fromWindows(aegrip::bridge::windowsPipl(*declared.declaration, "EffectMain"));
	EXPECT_EQ(has(static_cast<A_long>(pipl.number("eGL2")), PF_OutFlag2_SUPPORTS_GPU_RENDER_F32), aegrip::bridge::kHasGpuBackend);
}

TEST_F(Bridge, TheResourceSourceIsPlainAscii)
{
	const sample::Declared declared = sample::declare({}, [](auto& d) {
		d.name = "Gl\xC3\xBChen \"1\"";
		d.version = {1, 2, 3};
	});
	const std::string source = aegrip::bridge::piplSource(*declared.declaration, "EffectMain");
	EXPECT_NE(source.find(R"(Name { "Gl\0xC3\0xBChen \0x221\0x22" })"), std::string::npos) << source;
	EXPECT_TRUE(std::all_of(source.begin(), source.end(), [](char c) { return static_cast<unsigned char>(c) < 0x80; }));
	EXPECT_EQ(aegrip::bridge::packedVersion({1, 2, 3}), PF_VERSION(1, 2, 3, PF_Stage_RELEASE, 1));
}

TEST_F(Bridge, TheWindowsResourceKeepsEveryByte)
{
	const sample::Declared declared = sample::declare({}, [](auto& d) {
		d.name = "Gl\xC3\xBC" "ck";
		d.version = {1, 2, 3};
		d.supportUrl = std::string(255, 'u');
	});
	const std::string bytes = aegrip::bridge::windowsPipl(*declared.declaration, "EffectMain");
	// The header, and the first two properties: the kind, and a name of six bytes behind its length.
	const std::string start("\x01\0\0\0\0\0\x0E\0\0\0"
	                        "MIB8dnik\0\0\0\0\x04\0\0\0TKFe"
	                        "MIB8eman\0\0\0\0\x08\0\0\0\x06Gl\xC3\xBC" "ck\0",
	                        54);
	EXPECT_EQ(bytes.substr(0, start.size()), start);
	// The one property whose length leaves out the padding, as Adobe's tool writes it.
	EXPECT_NE(bytes.find(std::string("MIB8FNIe\0\0\0\0\x02\0\0\0\0\0\0\0MIB8", 24)), std::string::npos);
	const minihost::Pipl pipl = minihost::Pipl::fromWindows(bytes);
	EXPECT_EQ(pipl.text("name"), "Gl\xC3\xBC" "ck");
	EXPECT_EQ(pipl.text("eURL"), std::string(255, 'u'));
	EXPECT_EQ(pipl.number("eVER"), PF_VERSION(1, 2, 3, PF_Stage_RELEASE, 1));
	EXPECT_EQ(pipl.entryPoint(), "EffectMain");
	EXPECT_THROW(minihost::Pipl::fromWindows(bytes.substr(0, bytes.size() - 4)), std::runtime_error);
}
