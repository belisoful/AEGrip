// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Effects in FxGrip's model, run by the bridge in the mini host.
#include "../TestEnvironment.hpp"
#include "FxModel.hpp"

#include <limits>

#include <aegrip/adapters/fxgrip/Presets.hpp>
#include <aegrip/adapters/fxgrip/Telemetry.hpp>

#include <fstream>
#include <map>
#include <mutex>

using namespace fxmodel;

namespace {

/*! Counts the events by name. */
struct Counter final : TelemetrySink {
	void log(std::string_view, std::string_view event, const std::map<std::string, Value>&) override
	{
		const std::lock_guard<std::mutex> lock(mutex);
		++counts[std::string(event)];
	}
	std::mutex mutex;
	std::map<std::string, int> counts;
};

}  // namespace

TEST_F(FxGripEffect, ANewEffectRendersWithItsDefaults)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.time = 1001 * 48;
	const Rendered frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(30, 4), scaled(30.5, 4.5, 1, 2.002)), 1e-5f);
	ASSERT_EQ(seen.size(), 1u);
	const RenderSnapshot& snapshot = seen.back();
	EXPECT_EQ(snapshot.number(kGain), 1);
	EXPECT_EQ(snapshot.number(kAmount), 0.5);
	EXPECT_EQ(snapshot.point(kCenter), (Point2D{10, 22.5})) << "from the bottom left";
	EXPECT_EQ(snapshot.integer(kLook, -1), 0);
	EXPECT_NEAR(snapshot.rgba(kTint).g, 0.5, 1.0 / 255);
	EXPECT_NEAR(snapshot.rgba(kTint).a, 0.5, 1e-9);
	EXPECT_EQ(snapshot.string(kTitle), "Hello");
	EXPECT_EQ(snapshot.string(kFont), "Lato");
	EXPECT_EQ(snapshot.rgba(kPlain).a, 0.5) << "the alpha is the amount";
	EXPECT_EQ(snapshot.integer(kSeed), 107);
	EXPECT_FALSE(snapshot.has(kGo));
	EXPECT_EQ(snapshot.info().time, 48);
	EXPECT_NEAR(snapshot.info().frameRate, 24000.0 / 1001, 1e-9);
	EXPECT_EQ(snapshot.info().projectSize, (Point2D{40, 30}));
	EXPECT_EQ(snapshot.info().renderScale, (Point2D{1, 1}));
}

TEST_F(FxGripEffect, TheRenderSeesPremultipliedPixelsAtEveryDepth)
{
	std::vector<float> read;
	script.render = [&](RenderContext& context) {
		const auto* pixel = reinterpret_cast<const float*>(context.source()->view().pixel(20, 10));
		read.assign(pixel, pixel + 4);
		return scale(context);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const PixelF color = gradient(20.5, 19.5, 0).premultiplied();
	for (const auto& [bits, step] : {std::pair{8, 1.0f / 255}, std::pair{16, 1.0f / 32768}, std::pair{32, 1e-6f}}) {
		RenderSettings settings;
		settings.bits = bits;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_NEAR(read[0], color.r, step * 1.5f);
		EXPECT_NEAR(read[1], color.g, step * 1.5f);
		EXPECT_NEAR(read[3], color.a, step * 1.5f);
		EXPECT_LT(worst(frame.at(20, 19), gradient(20.5, 19.5, 0)), step * 1.5f);
	}
}

TEST_F(FxGripEffect, AMenusTargetPresetWritesValuesFlagsLabelsAndMeta)
{
	std::string unit;
	std::vector<std::string> tags;
	script.changed = [&](Effect& effect, const ChangeEvent& change) {
		if (change.parameter == kGo && effect.meta() != nullptr) {
			unit = effect.meta()->meta(kGain, "unit").value_or(Value(std::string("none"))).as<std::string>();
			tags = effect.meta()->tags(kGain);
		}
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	Project project;
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(choose(effect, 2), PF_Err_NONE) << effect.message;
		EXPECT_EQ(def(effect, kGain).u.fs_d.value, 3);
		EXPECT_EQ(def(effect, kTint).u.cd.value.red, 255);
		EXPECT_EQ(def(effect, kTint + 5000).u.fs_d.value, 25);
		EXPECT_EQ(text(effect, kTitle), "Strong");
		ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
		EXPECT_TRUE(has(effect.shown[index(kAmount)].ui_flags, PF_PUI_DISABLED));
		EXPECT_EQ(std::string(effect.shown[index(kGain)].PF_DEF_NAME), "Power");
		EXPECT_TRUE(effect.hidden.count(index(kPlain)) != 0);
		project = effect.project();
	}
	// The project keeps the panel's state, the tags, and the meta.
	AppliedEffect opened(*plugin, layer(), project);
	ASSERT_EQ(opened.updateUI(), PF_Err_NONE);
	EXPECT_EQ(std::string(opened.shown[index(kGain)].PF_DEF_NAME), "Power");
	EXPECT_TRUE(opened.hidden.count(index(kPlain)) != 0);
	ASSERT_EQ(opened.change(index(kGo)), PF_Err_NONE) << opened.message;
	EXPECT_EQ(unit, "dB");
	EXPECT_EQ(tags, std::vector<std::string>{"loud"});
	ASSERT_EQ(choose(opened, 1), PF_Err_NONE);
	ASSERT_EQ(opened.updateUI(), PF_Err_NONE);
	EXPECT_FALSE(has(opened.shown[index(kAmount)].ui_flags, PF_PUI_DISABLED));
	EXPECT_TRUE(opened.hidden.count(index(kPlain)) == 0);
}

TEST_F(FxGripEffect, AButtonRunsItsActionAndStoresData)
{
	script.created = [](Effect& effect) {
		EXPECT_EQ(effect.services().parameters().setCurrent(kGain, Value(2.0)).code(), ErrorCode::WrongPhase);
		effect.setClickAction("go", [&effect](ParameterId, Time) {
			HostServices& services = effect.services();
			EXPECT_FALSE(services.parameters().setCurrent(kGain, Value(4.0)));
			EXPECT_FALSE(services.parameters().setCurrent(kCenter, Value(Point2D{8, 6})));
			EXPECT_FALSE(services.parameters().setCurrent(kFont, Value(std::string("Nowhere Sans"))));
			EXPECT_TRUE(services.parameters().setOptions(kLook, {}));
			EXPECT_FALSE(services.parameters().deleteAllKeyframes(kGain)) << "a parameter without any";
			EXPECT_EQ(services.parameters().deleteAllKeyframes(kTitle).code(), ErrorCode::Unsupported);
			EXPECT_FALSE(services.persistence().store("clicks", Bytes{1, 2, 3}));
			EXPECT_TRUE(std::filesystem::exists(services.identity().bundlePath)) << services.identity().bundlePath;
			EXPECT_FALSE(services.identity().instanceId.empty());
			EXPECT_FALSE(services.feedback().message(MessageKind::Message, "done", "It is done."));
			return Error::none();
		});
	};
	Bytes kept;
	std::vector<std::string> keys;
	script.snapshot = [&](Effect& effect, RenderSnapshotBuilder&) {
		keys = effect.services().persistence().keys();
		static_cast<void>(effect.services().persistence().load("clicks", kept));
		EXPECT_EQ(effect.services().persistence().store("late", {}).code(), ErrorCode::WrongPhase);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	EXPECT_EQ(effect.message, "It is done.");
	EXPECT_EQ(def(effect, kGain).u.fs_d.value, 4);
	EXPECT_EQ(def(effect, kCenter).u.td.x_value, 8 << 16);
	EXPECT_EQ(def(effect, kCenter).u.td.y_value, 24 << 16);
	AppliedEffect opened(*plugin, layer(), effect.project());
	ASSERT_EQ(opened.render().error, PF_Err_NONE);
	EXPECT_EQ(kept, (Bytes{1, 2, 3}));
	EXPECT_NE(std::find(keys.begin(), keys.end(), "clicks"), keys.end());
	EXPECT_EQ(seen.back().string(kFont), "Nowhere Sans") << "a family this machine lacks";
	EXPECT_EQ(seen.back().point(kCenter), (Point2D{8, 6}));
	// The user picks a family of the list again.
	ASSERT_EQ(opened.change(index(kFont), [](PF_ParamDef& value) { value.u.pd.value = 3; }), PF_Err_NONE);
	ASSERT_EQ(opened.render().error, PF_Err_NONE);
	EXPECT_EQ(seen.back().string(kFont), "Times");
}

TEST_F(FxGripEffect, ARerollDrawsInTheRange)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	std::set<double> drawn;
	for (int i = 0; i < 12; ++i) {
		ASSERT_EQ(effect.change(index(kReroll)), PF_Err_NONE) << effect.message;
		drawn.insert(def(effect, kSeed).u.fs_d.value);
	}
	EXPECT_GT(drawn.size(), 1u);
	EXPECT_GE(*drawn.begin(), 100);
	EXPECT_LE(*drawn.rbegin(), 200);
}

TEST_F(FxGripEffect, AFailureOfTheAuthorReachesTheUser)
{
	script.changed = [](Effect&, const ChangeEvent& change) { return change.parameter == kGo ? Error::make(ErrorCode::Failed, "The button is broken.") : Error::none(); };
	script.render = [](RenderContext& context) -> Error {
		if (context.snapshot.number(kGain) > 5) {
			throw std::runtime_error("too much gain");
		}
		return Error::make(ErrorCode::Failed, "No picture today.");
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	effect.change(index(kGo));
	EXPECT_NE(effect.message.find("The button is broken."), std::string::npos) << effect.message;
	EXPECT_NE(effect.render().error, PF_Err_NONE);
	def(effect, kGain).u.fs_d.value = 6;
	EXPECT_NE(effect.render().error, PF_Err_NONE);
}

TEST_F(FxGripEffect, ASnapshotExtraReachesTheRenderAndTheCacheKey)
{
	Bytes extra{1};
	Bytes read;
	script.snapshot = [&](Effect&, RenderSnapshotBuilder& builder) {
		builder.setExtra("table", extra).set(kGain, Value(2.0));
		return Error::none();
	};
	script.render = [&](RenderContext& context) {
		read = *context.snapshot.extra("table");
		return scale(context);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered first = effect.render();
	ASSERT_EQ(first.error, PF_Err_NONE) << first.message;
	EXPECT_EQ(read, extra);
	EXPECT_LT(worst(first.at(10, 10), scaled(10.5, 10.5, 2)), 1e-5f);
	EXPECT_EQ(effect.render().dependencies, first.dependencies);
	extra = {2};
	EXPECT_NE(effect.render().dependencies, first.dependencies);
}

TEST_F(FxGripEffect, AnIdentityCopiesTheClipExactly)
{
	script.identity = [](const RenderSnapshot& snapshot, std::string& clip, Time&, bool& identity) {
		identity = snapshot.number(kGain) == 1;
		clip = snapshot.boolean(kMacro) ? "picture" : "";
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const bool hasGpu = plugin->setUpGpu();
	AppliedEffect effect(*plugin, layer());
	effect.state.layers[index(kPicture)] = {20, 10, [](double, double, double) { return PixelF{0.25f, 0.5f, 0.75f, 0.5f}; }};
	for (const int bits : {8, 16, 32}) {
		RenderSettings settings;
		settings.bits = bits;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_EQ(frame.largest, (PixelRect{0, 0, 40, 30}));
		EXPECT_LT(worst(frame.at(9, 22), gradient(9.5, 22.5, 0)), 1.0f / (bits == 8 ? 255 : 32768));
	}
	EXPECT_TRUE(seen.empty()) << "nothing rendered";
	def(effect, kMacro).u.bd.value = 1;
	const Rendered other = effect.render();
	EXPECT_EQ(other.largest, (PixelRect{0, 0, 20, 10}));
	EXPECT_LT(worst(other.at(3, 3), {0.25f, 0.5f, 0.75f, 0.5f}), 1e-6f);
	def(effect, kGain).u.fs_d.value = 2;
	EXPECT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_EQ(seen.size(), 1u);
	EXPECT_FALSE(hasGpu) << "the manifest has no GPU render";
}

TEST_F(FxGripEffect, AGpuIdentityCopiesTheClip)
{
	script.manifest.capabilities.metalRender = true;
	script.identity = [](const RenderSnapshot&, std::string&, Time&, bool& identity) { identity = true; };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No GPU device";
	}
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.requested = PixelRect{5, 6, 25, 26};
	const Rendered cpu = effect.render(settings);
	settings.gpu = true;
	const Rendered gpu = effect.render(settings);
	ASSERT_EQ(gpu.error, PF_Err_NONE) << gpu.message;
	EXPECT_TRUE(gpu.gpu);
	EXPECT_EQ(gpu.result, cpu.result);
	EXPECT_LT(worst(gpu.at(7, 9), gradient(7.5, 9.5, 0)), 1e-6f);
	plugin->tearDownGpu();
}

TEST_F(FxGripEffect, ARegionGrowsTheOutputAndNamesWhatItReads)
{
	std::vector<RectI> windows;
	std::vector<RectI> bounds;
	std::optional<RectD> whole;
	std::optional<RectD> none;
	script.definition = [&](const RegionArgs& args, RectD& region, bool& handled) {
		whole = args.clipRegion("Source");
		none = args.clipRegion("picture");
		region = {args.project.x1 - 10, args.project.y1 - 4, args.project.x2 + 10, args.project.y2 + 4};
		handled = true;
	};
	script.interest = [](const RegionArgs& args, std::map<std::string, RectD>& regions, bool& handled) {
		regions["Source"] = {args.regionOfInterest.x1 - 2, args.regionOfInterest.y1, args.regionOfInterest.x2 + 2, args.regionOfInterest.y2};
		handled = true;
	};
	script.render = [&](RenderContext& context) {
		windows.push_back(context.renderWindow);
		bounds.push_back(context.source()->view().desc.bounds);
		EXPECT_EQ(context.source()->view().desc.regionOfDefinition, (RectI{0, 0, 40, 30}));
		EXPECT_FALSE(context.input("picture")->connected());
		EXPECT_EQ(context.input("nobody"), nullptr);
		return context.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					reinterpret_cast<float*>(context.output().pixel(x, y))[3] = 1;
				}
			}
		});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.requested = PixelRect{-30, 10, 20, 14};
	const Rendered frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(whole, (RectD{0, 0, 40, 30}));
	EXPECT_EQ(none, std::nullopt);
	EXPECT_EQ(frame.largest, (PixelRect{-10, -4, 50, 34}));
	EXPECT_EQ(frame.result, (PixelRect{-10, 10, 20, 14}));
	EXPECT_EQ(windows, std::vector<RectI>{(RectI{-10, 16, 20, 20})});
	EXPECT_EQ(bounds, std::vector<RectI>{(RectI{0, 16, 22, 20})});
	EXPECT_EQ(frame.at(-10, 10).a, 1);
}

TEST_F(FxGripEffect, OtherFramesOfTheSourceReachTheRender)
{
	script.manifest.capabilities.temporalClipAccess = true;
	script.frames = [](Time time, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) {
		frames["Source"] = {{time - 1, time + 1}};
		handled = true;
	};
	std::vector<Time> times;
	std::vector<float> blues;
	script.render = [&](RenderContext& context) {
		for (const InputImage& input : context.inputs) {
			if (input.clip == "Source") {
				times.push_back(input.time);
				const auto* pixel = reinterpret_cast<const float*>(input.view().pixel(5, 5));
				blues.push_back(pixel[2] / pixel[3]);
			}
		}
		EXPECT_NE(context.inputAt("Source", 11), nullptr);
		EXPECT_EQ(context.source()->time, 10);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_WIDE_TIME_INPUT));
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.time = 10010;
	const Rendered frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(times, (std::vector<Time>{9, 10, 11}));
	ASSERT_EQ(blues.size(), 3u);
	EXPECT_NEAR(blues[0], 9 * 1.001 / 24 / 10, 1e-5);
	EXPECT_NEAR(blues[2], 11 * 1.001 / 24 / 10, 1e-5);
	EXPECT_EQ(frame.at(3, 3).a, 0) << "the target starts transparent";
}

TEST_F(FxGripEffect, ARenameAndTheAuthorsHookMigrateAnOldProject)
{
	script.manifest = empty();
	ParameterSpec old = ParameterSpec::floatParam(20, "strength", "Strength", 1, 0, 10);
	ParameterSpec oldTint = ParameterSpec::rgbaParam(21, "color", "Color", {0, 0, 0, 1});
	script.manifest.parameters = {old, oldTint};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	Project project;
	{
		AppliedEffect effect(*plugin, layer());
		def(effect, 20).u.fs_d.value = 4;
		def(effect, 21 + 5000).u.fs_d.value = 40;
		ASSERT_EQ(effect.change(index(20)), PF_Err_NONE);
		project = effect.project();
	}
	script.manifest = everything();
	script.manifest.schemaVersion = 2;
	script.manifest.version = {2, 0, 0};
	old.withFlags(HostFlag::Hidden);
	oldTint.withFlags(HostFlag::Hidden);
	script.manifest.parameters.push_back(old);
	script.manifest.parameters.push_back(oldTint);
	script.manifest.migrations = {{1, {{"strength", "gain"}, {"color", "tint"}}}};
	script.migrate = [](Effect& effect, unsigned from, unsigned to, Version version) {
		EXPECT_EQ(from, 1u);
		EXPECT_EQ(to, 2u);
		EXPECT_EQ(version, (Version{1, 0, 0}));
		Value gain;
		EXPECT_FALSE(effect.services().parameters().getCurrent(kGain, gain));
		EXPECT_EQ(gain.toDouble(), 4);
		return effect.services().parameters().setCurrent(kGain, Value(gain.toDouble() * 2));
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer(), project);
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_EQ(seen.back().number(kGain), 8);
	EXPECT_NEAR(seen.back().rgba(kTint).a, 0.4, 1e-9);
	EXPECT_EQ(def(effect, kGain).u.fs_d.value, 1) << "a render writes nothing";
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	EXPECT_EQ(def(effect, kGain).u.fs_d.value, 8);
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_EQ(seen.back().number(kGain), 8) << "once";
}

TEST_F(FxGripEffect, ARenameBetweenKindsIsRefused)
{
	script.manifest.schemaVersion = 2;
	script.manifest.migrations = {{1, {{"gain", "amount"}}}};
	EXPECT_NE(load(), PF_Err_NONE) << "a percent shows a hundred times its value";
	EXPECT_NE(plugin->message.find("rename"), std::string::npos) << plugin->message;
}

TEST_F(FxGripEffect, AnUnlicensedRenderTellsTheAuthorAndIsMarked)
{
	const auto provider = std::make_shared<StaticLicensingProvider>();
	script.licensing = provider;
	script.manifest.licensing.provider = "static";
	script.render = [](RenderContext&) { return Error::none(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered licensed = effect.render();
	ASSERT_EQ(licensed.error, PF_Err_NONE) << licensed.message;
	EXPECT_EQ(seen.back().license(), LicenseStatus::Licensed);
	provider->setStatus(LicenseStatus::Unlicensed);
	const Rendered marked = effect.render();
	EXPECT_EQ(seen.back().license(), LicenseStatus::Unlicensed);
	EXPECT_NE(marked.dependencies, licensed.dependencies);
	EXPECT_FALSE(marked == licensed);
}

TEST_F(FxGripEffect, AManifestsPresetAppliesFromItsMenu)
{
	ParameterSpec menu;
	menu.id = 30;
	menu.key = "presets";
	menu.type = ParameterType::Presets;
	menu.label = "Presets";
	script.manifest.parameters.push_back(menu);
	ManifestPreset loud;
	loud.name = "Loud";
	loud.values = {{"gain", Value(9.0)}, {"title", Value(std::string("Loud"))}};
	script.manifest.presets = {loud};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const std::string rows = plugin->paramTexts.at(static_cast<std::size_t>(index(30)));
	ASSERT_NE(rows.find("Loud"), std::string::npos) << rows;
	const auto row = static_cast<int>(1 + std::count(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(rows.find("Loud")), '|'));
	ASSERT_EQ(effect.change(index(30), [row](PF_ParamDef& value) { value.u.pd.value = row; }), PF_Err_NONE) << effect.message;
	EXPECT_EQ(def(effect, kGain).u.fs_d.value, 9);
	EXPECT_EQ(text(effect, kTitle), "Loud");
}

TEST_F(FxGripEffect, AHostGetsItsOwnLabelsAndParameters)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
		EXPECT_EQ(std::string(effect.shown[index(kMacro)].PF_DEF_NAME), "Macro AE");
		EXPECT_TRUE(effect.hidden.count(index(kMacro)) == 0);
		EXPECT_TRUE(has(effect.shown[index(kProgress)].ui_flags, PF_PUI_DISABLED)) << "a progress bar takes no input";
	}
	ASSERT_EQ(load(premiere::options()), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	def(effect, kFont).u.pd.value = 3;
	const Rendered frame = premiere::render(*premiere::renderCopy(effect));
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(30, 4), scaled(30.5, 4.5, 1)), 1e-5f);
	EXPECT_EQ(seen.back().string(kFont), "Times") << "Premiere takes no write of the family, so the menu counts (Q-PPRO-001)";
}

TEST_F(FxGripEffect, AnObserverOfTheDescriptionLeavesAParameterOut)
{
	std::vector<ParameterId> added;
	std::vector<Subscription> subscriptions;
	script.factory = [&](EffectFactory& factory) {
		subscriptions.push_back(factory.describeBus().subscribe(EventId::ApiParameterAddPre, 0, [](Event& event) {
			if (static_cast<ApiEvent&>(event).parameter == kMacro) {
				event.error = Error::make(ErrorCode::Unsupported, "Not this one");
			}
		}));
		subscriptions.push_back(factory.describeBus().subscribe(EventId::ApiParameterAdd, 0, [&](Event& event) { added.push_back(static_cast<ApiEvent&>(event).parameter); }));
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(index(kMacro), -1);
	EXPECT_NE(index(kGain), -1);
	EXPECT_EQ(std::count(added.begin(), added.end(), kGain), 1);
	EXPECT_EQ(std::count(added.begin(), added.end(), kMacro), 0);
}

TEST_F(FxGripEffect, AManifestAdobeCannotTakeIsRefusedWithItsReason)
{
	script.manifest = empty();
	script.manifest.parameters = {ParameterSpec::pointParam(1, "at", "At", {100, 50})};
	EXPECT_NE(load(), PF_Err_NONE);
	EXPECT_NE(plugin->message.find("fraction"), std::string::npos) << plugin->message;
	script.manifest.parameters = {ParameterSpec::rgbaParam(1, "a", "A", {}), ParameterSpec::floatParam(5001, "b", "B", 0, 0, 1)};
	EXPECT_NE(load(), PF_Err_NONE);
	EXPECT_NE(plugin->message.find("5001"), std::string::npos) << plugin->message;
	script.manifest.parameters = {ParameterSpec::floatParam(1, "b", "B", 7, 100, 200)};
	EXPECT_NE(load(), PF_Err_NONE);
	EXPECT_NE(plugin->message.find("range"), std::string::npos) << plugin->message;
}

TEST_F(FxGripEffect, TheServicesAnswerWithinAdobesLimits)
{
	script.manifest.capabilities.temporalClipAccess = true;
	int checks = 0;
	script.changed = [&](Effect& effect, const ChangeEvent& change) {
		ParameterService& params = effect.services().parameters();
		if (change.parameter != kGo) {
			return Error::none();
		}
		++checks;
		Value value;
		EXPECT_FALSE(params.get(kGain, 24, value));
		EXPECT_NEAR(value.toDouble(), 24 * 1.001 / 24, 1e-9);
		EXPECT_FALSE(params.get(kGain, 12.5, value));
		EXPECT_NEAR(value.toDouble(), 12.5 * 1.001 / 24, 1e-4) << "between two frames";
		EXPECT_EQ(params.get(77, 0, value).code(), ErrorCode::NotFound);
		int count = 0;
		Time time = 0;
		EXPECT_FALSE(params.keyframeCount(kGain, count));
		EXPECT_EQ(count, 2);
		EXPECT_FALSE(params.keyframeTime(kGain, 1, time));
		EXPECT_NEAR(time, 2 * 24 / 1.001, 1e-6);
		EXPECT_EQ(params.keyframeTime(kGain, 2, time).code(), ErrorCode::BadIndex);
		EXPECT_FALSE(params.set(kGain, 5, Value(1.0))) << "a keyframed value at another time is a keyframe";
		EXPECT_FALSE(params.keyframeCount(kGain, count));
		EXPECT_EQ(count, 3);
		EXPECT_FALSE(params.set(kAmount, 5, Value(0.25))) << "a value without keyframes is one value";
		EXPECT_EQ(params.set(kAmount, 5, Value(std::string("much"))).code(), ErrorCode::Value);
		EXPECT_EQ(params.setCurrent(kLook, Value(std::string("nothing"))).code(), ErrorCode::Value);
		EXPECT_FALSE(params.setCurrent(kLook, Value(std::string("named"))));
		EXPECT_EQ(params.setCurrent(kCenter, Value(1.0)).code(), ErrorCode::Value);
		EXPECT_EQ(params.setCurrent(kTint, Value(1.0)).code(), ErrorCode::Value);
		EXPECT_EQ(params.setCurrent(kTitle, Value(1.0)).code(), ErrorCode::Value);
		EXPECT_FALSE(params.setCurrent(kMacro, Value(true)));
		EXPECT_EQ(params.setCurrent(kPicture, Value(1)).code(), ErrorCode::Unsupported);
		EXPECT_EQ(params.setHint(kGain, "").code(), ErrorCode::Unsupported);
		EXPECT_EQ(params.setRange(kGain, {}, {}).code(), ErrorCode::Unsupported);
		EXPECT_EQ(params.setDisplayRange(kGain, {}, {}).code(), ErrorCode::Unsupported);
		std::string label;
		EXPECT_FALSE(params.getLabel(kMacro, label));
		EXPECT_EQ(label, "Macro AE");
		EXPECT_FALSE(params.setLabel(kMacro, "Turbo"));
		EXPECT_FALSE(params.getLabel(kMacro, label));
		EXPECT_EQ(label, "Turbo");
		EXPECT_EQ(params.defaultValue(*params.spec(kCenter)), Value(Point2D{10, 22.5}));
		EXPECT_EQ(params.idForKey("tint"), static_cast<ParameterId>(kTint));
		EXPECT_FALSE(effect.services().persistence().store("a", {1}));
		EXPECT_FALSE(effect.services().persistence().remove("a"));
		Bytes bytes;
		EXPECT_EQ(effect.services().persistence().load("a", bytes).code(), ErrorCode::NotFound);
		EXPECT_EQ(effect.services().feedback().message(MessageKind::Question, "q", "Really?").code(), ErrorCode::Unsupported);
		EXPECT_FALSE(effect.services().feedback().message(MessageKind::Log, "l", "Noted."));
		EXPECT_EQ(effect.services().time().projectPixelAspect(), 1);
		EXPECT_EQ(effect.services().time().projectSize(), (Point2D{40, 30}));
		const aegrip::ClipTiming timing = effect.services().time().clipTiming(aegrip::fxgrip::kClipSource);
		EXPECT_TRUE(timing.connected);
		EXPECT_EQ(std::pair(timing.first, timing.last), effect.services().time().timeBounds());
		EXPECT_GT(timing.last, timing.first);
		EXPECT_FALSE(effect.services().time().clipTiming("Nowhere").connected);
		EXPECT_NE(effect.param(kGain), nullptr);
		EXPECT_EQ(effect["gain"], effect[kGain]);
		int flushes = 0;
		const Subscription flushed = effect.bus().subscribe(EventId::Flush, 0, [&](Event&) { ++flushes; });
		{
			EditScope scope(effect.services(), "edit");
			EXPECT_TRUE(scope.open());
		}
		EXPECT_EQ(flushes, 1);
		unsigned bands = 0;
		EXPECT_FALSE(effect.services().threading().parallelFor(3, [&](unsigned, unsigned) { ++bands; }));
		EXPECT_EQ(bands, 3u);
		return Error::none();
	};
	script.snapshot = [&](Effect& effect, RenderSnapshotBuilder&) {
		ParameterService& params = effect.services().parameters();
		Value value;
		int count = 0;
		EXPECT_FALSE(params.get(kGain, 48, value)) << "a render reads other times too";
		EXPECT_EQ(params.deleteAllKeyframes(kGain).code(), ErrorCode::WrongPhase);
		EXPECT_EQ(params.setLabel(kGain, "x").code(), ErrorCode::WrongPhase);
		EXPECT_EQ(params.setFlags(kGain, {}).code(), ErrorCode::WrongPhase);
		EXPECT_EQ(params.keyframeCount(kGain, count).code(), ErrorCode::WrongPhase);
		EXPECT_EQ(effect.services().persistence().remove("a").code(), ErrorCode::WrongPhase);
		EXPECT_FALSE(EditScope(effect.services(), "edit").open());
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	effect.state.animated[index(kGain)] = [](double seconds, PF_ParamDef& value) { value.u.fs_d.value = seconds; };
	effect.state.keys[index(kGain)] = {0, 2};
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	EXPECT_EQ(checks, 1);
	EXPECT_EQ(def(effect, kAmount).u.fs_d.value, 25);
	EXPECT_EQ(def(effect, kLook).u.pd.value, 3);
	EXPECT_EQ(def(effect, kMacro).u.bd.value, 1);
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_EQ(std::string(effect.shown[index(kMacro)].PF_DEF_NAME), "Turbo");
	EXPECT_EQ(effect.render().error, PF_Err_NONE);
}

TEST_F(FxGripEffect, APresetAnimationIsSpreadOverTheEffect)
{
	ErrorCode wrong[6]{};
	script.changed = [&](Effect& effect, const ChangeEvent& change) {
		if (change.parameter != kGo) {
			return Error::none();
		}
		wrong[0] = effect.setKeyframeValues("title", {1}).code();
		wrong[1] = effect.setKeyframeValues("gain", {}).code();
		wrong[2] = effect.setKeyframeValues("gain", {1, 2}, {0.5}).code();
		wrong[3] = effect.setKeyframeValues("gain", {1, 2}, {0.5, 0.5}).code();
		wrong[4] = effect.setKeyframeValues("gain", {1, std::numeric_limits<double>::quiet_NaN()}).code();
		wrong[5] = effect.setKeyframeValues("nothing", {1}).code();
		return effect.setKeyframeValues("gain", {0, 2, 0}, {0, 0.25, 1});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	effect.state.keys[index(kGain)] = {0.3, 0.6};
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	for (const ErrorCode code : wrong) {
		EXPECT_EQ(code, ErrorCode::InvalidParameter);
	}
	const std::vector<double>& keys = effect.state.keys[index(kGain)];
	ASSERT_EQ(keys.size(), 3u);
	EXPECT_EQ(keys[0], 0);
	EXPECT_NEAR(keys[1], keys[2] / 4, 1e-3);
	EXPECT_EQ(effect.undoGroups, 1);
	script.changed = [](Effect& effect, const ChangeEvent& change) {
		if (change.parameter != kGo) {
			return Error::none();
		}
		EXPECT_EQ(effect.removeKeyframes("nothing").code(), ErrorCode::NotFound);
		return effect.removeKeyframes("gain");
	};
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	EXPECT_TRUE(effect.state.keys[index(kGain)].empty());
}

TEST_F(FxGripEffect, AColorLosesTheKeyframesOfItsAlphaToo)
{
	script.changed = [](Effect& effect, const ChangeEvent& change) { return change.parameter == kGo ? effect.removeKeyframes("tint") : Error::none(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const int alpha = index(kTint) + 1;
	ASSERT_EQ(plugin->params.at(static_cast<std::size_t>(alpha)).param_type, PF_Param_FLOAT_SLIDER);
	effect.state.keys[index(kTint)] = {0, 1};
	effect.state.keys[alpha] = {0, 2};
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	EXPECT_TRUE(effect.state.keys[index(kTint)].empty());
	EXPECT_TRUE(effect.state.keys[alpha].empty());
}

TEST_F(FxGripEffect, AnEffectFindsItsSiblingsAndGoesToOne)
{
	std::vector<Time> starts;
	script.changed = [&](Effect& effect, const ChangeEvent& change) {
		if (change.parameter != kGo) {
			return Error::none();
		}
		const auto found = effect.effectStarts();
		EXPECT_TRUE(found.ok());
		starts = found.ok() ? found.value() : std::vector<Time>{};
		return starts.empty() ? Error::none() : effect.services().time().movePlayhead(starts.front());
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	minihost::CompositionLayer sibling{AEGP_ObjectType_AV, AEGP_LightType_NONE, {}};
	sibling.start = 1.001;
	sibling.effects = {minihost::CompositionLayer::kThisEffect};
	effect.state.composition.layerStart = 2.002;
	effect.state.composition.layers = {sibling};
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	ASSERT_EQ(starts.size(), 2u);
	EXPECT_NEAR(starts[0], -24, 1e-6);
	EXPECT_NEAR(starts[1], 0, 1e-6);
	ASSERT_TRUE(effect.state.composition.timeMarker);
	EXPECT_NEAR(*effect.state.composition.timeMarker, 1.001, 1e-4);
}

TEST_F(FxGripEffect, AnObserverVetoesAWriteAndAnswersARead)
{
	std::vector<Subscription> subscriptions;
	script.changed = [&](Effect& effect, const ChangeEvent& change) {
		if (change.parameter != kGo) {
			return Error::none();
		}
		subscriptions.push_back(effect.bus().subscribe(EventId::ApiSetValuePre, 0, [](Event& event) {
			auto& call = static_cast<ApiEvent&>(event);
			if (call.parameter == kGain) {
				call.error = Error::make(ErrorCode::Unsupported, "The gain is locked");
			} else if (call.parameter == kAmount) {
				call.result = Value(true);
			} else {
				call.value = Value(std::string("rewritten"));
			}
		}));
		subscriptions.push_back(effect.bus().subscribe(EventId::ApiGetValue, 0, [](Event& event) { static_cast<ApiEvent&>(event).value = Value(5.0); }));
		ParameterService& params = effect.services().parameters();
		EXPECT_EQ(params.setCurrent(kGain, Value(2.0)).code(), ErrorCode::Unsupported);
		EXPECT_FALSE(params.setCurrent(kAmount, Value(1.0))) << "the observer took the call";
		EXPECT_FALSE(params.setCurrent(kTitle, Value(std::string("written"))));
		Value value;
		EXPECT_FALSE(params.getCurrent(kGain, value));
		EXPECT_EQ(value.toDouble(), 5);
		subscriptions.clear();
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	EXPECT_EQ(def(effect, kGain).u.fs_d.value, 1);
	EXPECT_EQ(def(effect, kAmount).u.fs_d.value, 50);
	EXPECT_EQ(text(effect, kTitle), "rewritten");
}

TEST_F(FxGripEffect, TheRareParameterTypesHaveAFormToo)
{
	script.manifest = empty();
	const auto of = [](ParameterId id, std::string key, ParameterType type, Value start = {}) {
		ParameterSpec spec;
		spec.id = id;
		spec.label = spec.key = std::move(key);
		spec.type = type;
		spec.defaultValue = std::move(start);
		return spec;
	};
	ParameterSpec target = of(2, "target", ParameterType::Point3D, Value(aegrip::Point3D{0.5, 0.5, 0.25}));
	target.fractionalDefault = true;
	ParameterSpec banner = of(4, "banner", ParameterType::Banner);
	banner.meta["title"] = Value(std::string("Welcome"));
	ParameterSpec custom = of(6, "custom", ParameterType::Custom, Value(std::string("0")));
	custom.selector = "custom changed";
	ParameterSpec menu = ParameterSpec::menuParam(8, "menu", "A label that is longer than 31 bytes \xC3\xA9", {{"a|b", "a|b"}, {"line", "(-line"}}, 1);
	script.manifest.parameters = {ParameterSpec::angleParam(1, "turn", "Turn", 30), target, of(3, "status", ParameterType::Status, Value(std::string("Ready"))), banner,
	                              of(5, "blob", ParameterType::Blob, Value(Bytes{65, 66})), custom, ParameterSpec::menuParam(7, "none", "None", {}), menu};
	script.manifest.clips = {{"Source", "Source"}, {"Matte", "Matte", true, true}};
	script.manifest.properties["adobe.layerId.Matte"] = Value(40);
	ParameterId acted = 0;
	std::vector<std::string> names;
	script.created = [&](Effect& effect) {
		effect.setChangeAction("custom changed", [&](ParameterId id, Time) {
			acted = id;
			return Error::none();
		});
	};
	script.changed = [&](Effect&, const ChangeEvent& change) {
		names.push_back(change.name);
		return Error::none();
	};
	bool matte = false;
	script.render = [&](RenderContext& context) {
		matte = context.input("Matte")->connected();
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(index(7), -1) << "a menu needs an entry";
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(40))].param_type, PF_Param_LAYER);
	EXPECT_LE(std::string(plugin->params[static_cast<std::size_t>(index(8))].PF_DEF_NAME).size(), 31u);
	AppliedEffect effect(*plugin, layer());
	PF_Point3DDef& point = def(effect, 2).u.point3d_d;
	point.x_value = 20;
	point.y_value = 10;
	point.z_value = -8;
	effect.state.layers[index(40)] = layer();
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	const RenderSnapshot& snapshot = seen.back();
	EXPECT_EQ(snapshot.number(1), 30);
	EXPECT_EQ(snapshot.point3D(2), (aegrip::Point3D{20, 20, 8}));
	EXPECT_EQ(*snapshot.value(5), Value(Bytes{65, 66}));
	EXPECT_EQ(snapshot.integer(8), 1);
	EXPECT_TRUE(matte);
	EXPECT_EQ(text(effect, 4), "Welcome");
	ASSERT_EQ(effect.change(index(6)), PF_Err_NONE);
	EXPECT_EQ(acted, 6u);
	ASSERT_EQ(effect.change(index(40)), PF_Err_NONE);
	EXPECT_EQ(names, (std::vector<std::string>{"custom", "Matte"}));
	const Arbitrary value(*plugin, index(6));
	const PF_ArbitraryH a = value.scan("1");
	const PF_ArbitraryH b = value.scan("3");
	const PF_ArbitraryH between = value.interpolate(a, b, 0.5);
	EXPECT_EQ(value.print(between), aegrip::interpolateCustomText("1", "3", 0.5));
	EXPECT_EQ(value.compare(a, b), PF_ArbCompare_NOT_EQUAL);
	for (const PF_ArbitraryH each : {a, b, between}) {
		value.dispose(each);
	}
}

TEST_F(FxGripEffect, TheFrameworksFeaturesFollowTheManifestsProperties)
{
	for (const char* name : {"debugMenu", "trackInstances", "regression", "internationalize"}) {
		script.manifest.properties[name] = Value(true);
	}
	script.manifest.about.mainText = "Model 1.0";
	script.manifest.capabilities.colorManagement = true;
	ParameterSpec secret = ParameterSpec::floatParam(50, "secret", "Secret", 0, 0, 1);
	secret.withFlags(HostFlag::Hidden, AppFlag::NoDebug);
	ParameterSpec tool = ParameterSpec::floatParam(51, "tool", "Tool", 0, 0, 1);
	tool.withFlags(HostFlag::Hidden, AppFlag::InDebugMode);
	script.manifest.parameters.push_back(secret);
	script.manifest.parameters.push_back(tool);
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_NE(index(9993), -1) << "About";
	EXPECT_NE(index(9994), -1) << "Debug";
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.state.values.at(static_cast<std::size_t>(index(51))).ui_flags != 0 || effect.hidden.count(index(51)) != 0);
	EXPECT_EQ(effect.render().error, PF_Err_NONE);
}

TEST_F(FxGripEffect, EveryManifestAdobeCannotTakeSaysWhy)
{
	const auto refused = [&](EffectManifest manifest, const std::string& reason) {
		script.manifest = std::move(manifest);
		EXPECT_NE(load(), PF_Err_NONE);
		EXPECT_NE(plugin->message.find(reason), std::string::npos) << reason << ": " << plugin->message;
	};
	EffectManifest manifest = empty();
	manifest.identity.kind = aegrip::EffectKind::Transition;
	refused(manifest, "filters");
	manifest = empty();
	manifest.parameters = {ParameterSpec::floatParam(12000, "a", "A", 0, 0, 1)};
	refused(manifest, "9999");
	manifest.parameters = {ParameterSpec::rgbaParam(6000, "a", "A", {})};
	refused(manifest, "adobe.companionId");
	manifest.parameters[0].withMeta("adobe.companionId", Value(9995));
	refused(manifest, "second identifier");
	manifest = empty();
	manifest.clips = {{"Source", "Source"}, {"Matte", "Matte", true, true}};
	refused(manifest, "adobe.layerId.Matte");
	manifest.properties["adobe.layerId.Matte"] = Value(9995);
	refused(manifest, "not usable");
}

TEST_F(FxGripEffect, AnObjectWithoutAHostRefusesToServe)
{
	Author loose;
	EXPECT_THROW(loose.services(), aegrip::AEGripException);
	EXPECT_THROW(static_cast<void>(loose.manifest()), aegrip::AEGripException);
	EXPECT_THROW(loose.parameters(), aegrip::AEGripException);
	EXPECT_THROW(loose.presets(), aegrip::AEGripException);
	EXPECT_EQ(loose.param(1), nullptr);
	EXPECT_EQ(loose.param("gain"), nullptr);
	loose.setClickAction("a", [](ParameterId, Time) { return Error::none(); });
	EXPECT_NE(loose.clickAction("a"), nullptr);
	loose.setClickAction("a", {});
	EXPECT_EQ(loose.clickAction("a"), nullptr);
	loose.setChangeAction("b", [](ParameterId, Time) { return Error::none(); });
	loose.setChangeAction("b", {});
	EXPECT_EQ(loose.changeAction("b"), nullptr);
	const ManifestEffect early(std::make_unique<Factory>());
	EXPECT_THROW(static_cast<void>(early.declaredManifest()), aegrip::AEGripException);
	EXPECT_TRUE(early.omittedParameters().empty());
}

TEST_F(FxGripEffect, AnInstanceEndsEvenIfTheAuthorFails)
{
	bool fails = false;
	script.created = [&](Effect&) {
		if (fails) {
			throw std::runtime_error("the author fails");
		}
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	{
		AppliedEffect effect(*plugin, layer());
		fails = true;
		EXPECT_NE(effect.change(index(kGo)), PF_Err_NONE);
	}
	EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
}

TEST_F(FxGripEffect, ARenderThatReadsTooManyFramesFails)
{
	script.manifest.capabilities.temporalClipAccess = true;
	script.frames = [](Time, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) {
		frames["Source"] = {{0, 1e9}};
		handled = true;
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	EXPECT_NE(frame.preRenderError == PF_Err_NONE ? frame.error : frame.preRenderError, PF_Err_NONE);
}

TEST_F(FxGripEffect, AFrameNumberBeyondAdobesTimeFails)
{
	script.manifest.capabilities.temporalClipAccess = true;
	// Steps of one frame no longer change a number of this size.
	script.frames = [](Time, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) {
		frames["Source"] = {{1e17, 1e17 + 64}};
		handled = true;
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	EXPECT_NE(frame.preRenderError == PF_Err_NONE ? frame.error : frame.preRenderError, PF_Err_NONE);
}

TEST_F(FxGripEffect, ARemovedManifestTagStaysRemoved)
{
	script.manifest = empty();
	ParameterSpec gain = ParameterSpec::floatParam(kGain, "gain", "Gain", 1, 0, 10);
	gain.withTags({"locked"}).withMeta("unit", Value(std::string("dB")));
	script.manifest.parameters = {gain, ParameterSpec::buttonParam(kGo, "go", "Go", "go"), ParameterSpec::boolParam(kMacro, "macro", "Macro", false)};
	std::vector<std::string> before, after;
	bool unit = false;
	script.changed = [&](Effect& effect, const ChangeEvent& change) {
		if (change.parameter == kGo) {
			effect.meta()->setTags(kGain, {"free"});
			effect.meta()->removeMeta(kGain, "unit");
			before = effect.meta()->tags(kGain);
		} else {
			after = effect.meta()->tags(kGain);
			unit = effect.meta()->meta(kGain, "unit").has_value();
		}
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	EXPECT_EQ(before, std::vector<std::string>{"free"});
	ASSERT_EQ(effect.change(index(kMacro)), PF_Err_NONE) << effect.message;
	EXPECT_EQ(after, std::vector<std::string>{"free"}) << "the manifest's tag is back";
	EXPECT_FALSE(unit) << "the removed meta is back";
}

TEST_F(FxGripEffect, ASecondTargetPresetReplacesTheTagsOfTheFirst)
{
	script.manifest = empty();
	ParameterSpec gain = ParameterSpec::floatParam(kGain, "gain", "Gain", 1, 0, 10);
	gain.withTags({"start"});
	ParameterSpec look = ParameterSpec::menuParam(kLook, "look", "Look", {{"plain", "Plain"}, {"a", "A"}, {"b", "B"}}, 0);
	TargetPreset a, b;
	a.tags = {{"gain", {"tag-a"}}};
	b.tags = {{"gain", {"tag-b"}}};
	look.withTargetPreset("a", a).withTargetPreset("b", b);
	script.manifest.parameters = {gain, look, ParameterSpec::buttonParam(kGo, "go", "Go", "go")};
	std::vector<std::string> tags;
	script.changed = [&](Effect& effect, const ChangeEvent&) {
		tags = effect.meta()->tags(kGain);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(choose(effect, 2), PF_Err_NONE);
	ASSERT_EQ(choose(effect, 3), PF_Err_NONE);
	EXPECT_EQ(tags, std::vector<std::string>{"tag-b"});
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE);
	EXPECT_EQ(tags, std::vector<std::string>{"tag-b"}) << "in the next command";
}

TEST_F(FxGripEffect, TelemetrySendsTheEventsOfOneMomentOnce)
{
	const auto sink = std::make_shared<Counter>();
	TelemetrySinks::set(sink);
	script.manifest.properties[std::string(kTelemetryProperty)] = Value(std::string("G-TEST"));
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	{
		AppliedEffect effect(*plugin, layer());
		for (int i = 0; i < 10; ++i) {
			ASSERT_EQ(effect.render().error, PF_Err_NONE);
		}
		for (int i = 0; i < 10; ++i) {
			ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE);
		}
	}
	for (const auto& [event, count] : sink->counts) {
		EXPECT_LE(count, 1) << event;
	}
	TelemetrySinks::set(nullptr);
}

TEST_F(FxGripEffect, AnUndoOfATargetPresetBringsThePanelBack)
{
	script.manifest = empty();
	ParameterSpec look = ParameterSpec::menuParam(kLook, "look", "Look", {{"plain", "Plain"}, {"strong", "Strong"}}, 0);
	TargetPreset strong;
	strong.flags = {{"amount", {"+disabled"}}, {"plain", {"+hidden"}}};
	strong.labels = {{"gain", "Power"}};
	look.withTargetPreset("strong", strong);
	script.manifest.parameters = {ParameterSpec::floatParam(kGain, "gain", "Gain", 1, 0, 10), ParameterSpec::percentParam(kAmount, "amount", "Amount", 0.5), look, ParameterSpec::rgbParam(kPlain, "plain", "Plain", {})};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	const int state = index(9998);
	const Arbitrary keyed(*plugin, state);
	const PF_ArbitraryH before = keyed.copy(def(effect, 9998).u.arb_d.value);
	ASSERT_EQ(choose(effect, 2), PF_Err_NONE) << effect.message;
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(index(kPlain)) != 0);
	EXPECT_EQ(std::string(effect.shown[index(kGain)].PF_DEF_NAME), "Power");
	// The undo: every value of the step goes back.
	keyed.dispose(def(effect, 9998).u.arb_d.value);
	def(effect, 9998).u.arb_d.value = before;
	def(effect, kLook).u.pd.value = 1;
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(index(kPlain)) == 0) << "still hidden";
	EXPECT_FALSE(has(effect.shown[index(kAmount)].ui_flags, PF_PUI_DISABLED)) << "still disabled";
	EXPECT_EQ(std::string(effect.shown[index(kGain)].PF_DEF_NAME), "Gain");
}

TEST_F(FxGripEffect, APresetOfFxGripKeepsItsPlaceAndItsAngle)
{
	script.manifest = empty();
	ParameterSpec center = ParameterSpec::pointParam(kCenter, "center", "Center", {0.1, 0.1});
	center.fractionalDefault = true;
	script.manifest.parameters = {center, ParameterSpec::angleParam(kAmount, "turn", "Turn", 0), ParameterSpec::buttonParam(kGo, "go", "Go", "go")};
	const std::filesystem::path file = std::filesystem::temp_directory_path() / ("aegrip-fxgrip-units-" + aegrip::testing::currentTestTag() + ".fxpreset");
	{
		std::ofstream out(file);
		out << R"(<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>FxFactoryPresetParameterValues</key><dict>
<key>2</key><real>1.5707963267948966</real>
<key>3</key><dict><key>x</key><real>0.5</real><key>y</key><real>0.5</real></dict>
</dict>
<key>FxFactoryPresetPlugInUUID</key><string>A3B57C0E-6B0B-4A86-9E68-8B1B1B6C2F10</string>
<key>FxFactoryPresetPlugInVersion</key><string>1.0</string>
<key>FxGripPresetFramework</key><string>FxGrip</string>
</dict></plist>)";
	}
	script.changed = [&](Effect& effect, const ChangeEvent& change) {
		if (change.parameter != kGo) {
			return Error::none();
		}
		Preset preset;
		EXPECT_FALSE(Preset::load(file, preset));
		return effect.presets().apply(preset);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	std::filesystem::remove(file);
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_EQ(seen.back().point(kCenter), (Point2D{20, 15})) << "the middle of a layer of 40 by 30";
	EXPECT_NEAR(seen.back().number(kAmount), 90, 1e-3) << "degrees, counterclockwise";
}

TEST_F(FxGripEffect, AFontOfAnotherMachineKeepsItsName)
{
	const auto fonts = [](std::vector<std::string> names) {
		script.manifest = empty();
		ParameterSpec font = ParameterSpec::fontParam(kFont, "font", "Font", "Arial");
		for (const std::string& name : names) {
			font.options.push_back({name, name});
		}
		script.manifest.parameters = {ParameterSpec::floatParam(kGain, "gain", "Gain", 1, 0, 10), font};
	};
	fonts({"Arial", "Lato", "Times", "Zapfino"});
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	Project project;
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.change(index(kFont), [](PF_ParamDef& value) { value.u.pd.value = 4; }), PF_Err_NONE) << effect.message;
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		EXPECT_EQ(seen.back().string(kFont), "Zapfino");
		project = effect.project();
	}
	fonts({"Arial", "Times"});
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	seen.clear();
	AppliedEffect opened(*plugin, layer(), project);
	const Rendered frame = opened.render();
	EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.preRenderError, PF_Err_NONE) << frame.message;
	ASSERT_FALSE(seen.empty()) << "nothing rendered";
	EXPECT_EQ(seen.back().string(kFont), "Zapfino");
	EXPECT_EQ(opened.updateUI(), PF_Err_NONE) << opened.message;
	EXPECT_EQ(opened.change(index(kGain), [](PF_ParamDef& value) { value.u.fs_d.value = 2; }), PF_Err_NONE) << opened.message;
}

TEST_F(FxGripEffect, APresetMenuFindsItsPresetInAnotherList)
{
	const auto declare = [](std::vector<std::string> names) {
		script.manifest = empty();
		ParameterSpec menu;
		menu.id = 30;
		menu.key = "presets";
		menu.type = ParameterType::Presets;
		menu.label = "Presets";
		script.manifest.parameters = {ParameterSpec::floatParam(kGain, "gain", "Gain", 1, 0, 10), menu};
		for (const std::string& name : names) {
			ManifestPreset preset;
			preset.name = name;
			preset.values = {{"gain", Value(static_cast<double>(name.size()))}};
			script.manifest.presets.push_back(preset);
		}
	};
	declare({"A", "Bb", "Ccc"});
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	Project project;
	std::string rows;
	{
		AppliedEffect effect(*plugin, layer());
		rows = plugin->paramTexts.at(static_cast<std::size_t>(index(30)));
		const auto row = static_cast<int>(1 + std::count(rows.begin(), rows.begin() + static_cast<std::ptrdiff_t>(rows.find("Bb")), '|'));
		ASSERT_EQ(effect.change(index(30), [row](PF_ParamDef& value) { value.u.pd.value = row; }), PF_Err_NONE) << effect.message;
		EXPECT_EQ(def(effect, kGain).u.fs_d.value, 2);
		project = effect.project();
	}
	const auto rowOf = [this](const char* name) {
		const std::string& all = plugin->paramTexts.at(static_cast<std::size_t>(index(30)));
		return static_cast<int>(1 + std::count(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.find(name)), '|'));
	};
	// The preset is at another row, and then it is gone.
	for (const std::vector<std::string>& names : {std::vector<std::string>{"A", "Ddd", "Eee", "Bb"}, std::vector<std::string>{"A"}}) {
		declare(names);
		ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
		AppliedEffect opened(*plugin, layer(), project);
		const Rendered frame = opened.render();
		EXPECT_EQ(frame.preRenderError, PF_Err_NONE) << frame.message;
		EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_EQ(seen.back().number(kGain), 2);
		ASSERT_EQ(opened.change(index(kGain), [](PF_ParamDef& value) { value.u.fs_d.value = 3; }), PF_Err_NONE) << opened.message;
		EXPECT_EQ(def(opened, kGain).u.fs_d.value, 3);
		EXPECT_EQ(def(opened, 30).u.pd.value, names.size() == 1 ? 1 : rowOf("Bb"));
	}
}

TEST(Regression, AManifestIsCheckedForWhatLooksWrong)
{
	EffectManifest manifest = empty();
	const auto reports = [&manifest](std::string_view check) {
		const std::vector<RegressionReport> all = checkManifest(manifest);
		return std::count_if(all.begin(), all.end(), [&](const RegressionReport& each) { return each.check == check; });
	};
	EXPECT_EQ(reports("uuid"), 0);
	manifest.identity.uuid = "no uuid";
	manifest.identity.pluginId = "model";
	manifest.version = {0, 0, 0};
	manifest.parameters = {ParameterSpec::floatParam(1, "a", "", 0, 1, 1), ParameterSpec::menuParam(2, "b", "B", {{"one", "One"}})};
	EXPECT_EQ(reports("uuid"), 1);
	EXPECT_EQ(reports("identifier"), 1);
	EXPECT_EQ(reports("version"), 1);
	EXPECT_EQ(reports("label"), 1);
	EXPECT_EQ(reports("options"), 1);
	EXPECT_EQ(reports("range"), 1);
	EXPECT_GE(reports("hint"), 1);
	EXPECT_TRUE(looksLikeUuid("A3B57C0E-6B0B-4A86-9E68-8B1B1B6C2F10"));
	EXPECT_FALSE(looksLikeUuid("A3B57C0E-6B0B-4A86-9E68-8B1B1B6C2F1G"));
}
