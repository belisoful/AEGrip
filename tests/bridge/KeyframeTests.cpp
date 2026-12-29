// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// What an effect does beyond its own values: keyframes, the color picker, the time marker, the other layers with the
// effect, the entries of a menu, the name of the Options button, and the background color.
#include "Scripted.hpp"

#include "../minihost/Panels.hpp"
#include "../minihost/Premiere.hpp"

using namespace scripted;
using aegrip::ErrorCode;
using aegrip::ParamKeyEdit;
using aegrip::ParamValue;
using aegrip::Point2D;
using aegrip::RGB;
using aegrip::Value;

namespace {

class Keyframes : public Bridge {
protected:
	/*! Loads the effect, and runs `work` in a change of a parameter: a click on the button, which Premiere Pro
	    does not have, or another. */
	void click(const std::function<void(const Everything&, ParamChange&)>& work, Options options = {}, int parameter = kReset)
	{
		effect.reset();
		// A test can click again after this call, so the effect keeps what it runs.
		const auto runs = std::make_shared<int>(0);
		script.changed = [work, runs](const Everything& e, ParamChange& change) {
			++*runs;
			work(e, change);
			return Error::none();
		};
		ASSERT_EQ(load(std::move(options)), PF_Err_NONE) << plugin->message;
		effect = std::make_unique<AppliedEffect>(*plugin, layer());
		if (prepare) {
			prepare(*effect);
		}
		ASSERT_EQ(effect->change(parameter), PF_Err_NONE) << effect->message;
		EXPECT_EQ(*runs, 1);
	}
	double radiusAt(double seconds)
	{
		PF_ParamDef def{};
		EXPECT_EQ(effect->state.valueAt(kRadius, seconds, def), PF_Err_NONE);
		return def.u.fs_d.value;
	}
	void TearDown() override
	{
		effect.reset();
		Bridge::TearDown();
	}

	std::function<void(AppliedEffect&)> prepare;
	std::unique_ptr<AppliedEffect> effect;
};

}  // namespace

TEST_F(Keyframes, AnEffectReplacesTheKeyframesOfItsParameters)
{
	prepare = [](AppliedEffect& effect) { effect.state.keys[kRadius] = {0.25, 0.5, 3}; };
	click([](const Everything& e, ParamChange& change) {
		EXPECT_FALSE(change.setKeys(e.radius, {{HostTime(0, 24), 10.0}, {HostTime(48, 24), 30.0}}));
		EXPECT_FALSE(change.setKeys(e.tint, {{HostTime(1, 1), RGB{0.25, 0.5, 1}}}));
		EXPECT_FALSE(change.setKeys(e.center, {{HostTime(1, 1), Point2D{4, 6}}}));
		EXPECT_FALSE(change.setKeys(e.invert, {{HostTime(1, 1), true}}));
	});
	EXPECT_EQ(effect->state.keys[kRadius], (std::vector<double>{0, 2}));
	EXPECT_EQ(radiusAt(1), 20);
	EXPECT_EQ(effect->undoGroups, 4) << "one step of the Undo command for each parameter";
	const AEGP_StreamVal2& tint = effect->keyframes[kTint].at(1);
	EXPECT_EQ(tint.color.redF, 0.25);
	EXPECT_EQ(tint.color.blueF, 1);
	EXPECT_EQ(tint.color.alphaF, 1);
	EXPECT_EQ(effect->keyframes[kCenter].at(1).two_d.y, 6);
	EXPECT_EQ(effect->keyframes[kInvert].at(1).one_d, 1);
}

TEST_F(Keyframes, AnEditRemovesTheNamedKeyframesOnly)
{
	prepare = [](AppliedEffect& effect) { effect.state.keys[kRadius] = {0, 1, 2}; };
	click([](const Everything& e, ParamChange& change) {
		ParamKeyEdit edit;
		edit.removed = {HostTime(24, 24), HostTime(5, 1)};
		edit.written.push_back({HostTime(2, 1), ParamValue{Value(7.0), nullptr}});
		EXPECT_FALSE(change.editKeys(e.radius.id, std::move(edit)));
	});
	EXPECT_EQ(effect->state.keys[kRadius], (std::vector<double>{0, 2}));
	EXPECT_EQ(radiusAt(2), 7);
}

TEST_F(Keyframes, WithoutKeysAParameterIsStillAgain)
{
	prepare = [](AppliedEffect& effect) { effect.state.keys[kRadius] = {0, 1}; };
	click([](const Everything& e, ParamChange& change) { EXPECT_FALSE(change.setKeys(e.radius, {})); });
	EXPECT_TRUE(effect->state.keys[kRadius].empty());
	EXPECT_EQ(radiusAt(1), 10);
}

TEST_F(Keyframes, NewKeyframesReplaceAPlainValueOfTheSameChange)
{
	std::vector<double> read;
	click([&](const Everything& e, ParamChange& change) {
		EXPECT_FALSE(change.set(e.radius, 5));
		EXPECT_FALSE(change.setKeys(e.radius, {{HostTime(0, 24), 20.0}, {HostTime(48, 24), 30.0}}));
		read.push_back(change.value(e.radius));
	});
	EXPECT_EQ(read, std::vector<double>{20}) << "the value at the current time follows the keyframes";
	EXPECT_EQ(effect->state.keys[kRadius], (std::vector<double>{0, 2}));
	EXPECT_EQ(radiusAt(0), 20);
	click([&](const Everything& e, ParamChange& change) {
		EXPECT_FALSE(change.setKeys(e.radius, {{HostTime(0, 24), 20.0}, {HostTime(48, 24), 30.0}}));
		EXPECT_FALSE(change.set(e.radius, 5));
		read.push_back(change.value(e.radius));
	});
	EXPECT_EQ(read.back(), 5);
	EXPECT_EQ(radiusAt(0), 5) << "a plain value after them counts";
}

TEST_F(Keyframes, AKeyframeElsewhereKeepsAPlainValueOfTheSameChange)
{
	prepare = [](AppliedEffect& effect) { effect.state.keys[kRadius] = {0, 1}; };
	click([](const Everything& e, ParamChange& change) {
		EXPECT_FALSE(change.set(e.radius, 5));
		ParamKeyEdit edit;
		edit.written.push_back({HostTime(2, 1), ParamValue{Value(7.0), nullptr}});
		EXPECT_FALSE(change.editKeys(e.radius.id, std::move(edit)));
		EXPECT_EQ(change.value(e.radius), 5);
	});
	EXPECT_EQ(effect->state.keys[kRadius], (std::vector<double>{0, 1, 2}));
	EXPECT_EQ(radiusAt(0), 5);
	EXPECT_EQ(radiusAt(2), 7);
}

TEST_F(Keyframes, ARoundedTimeNamesTheKeyframeItIsNear)
{
	const double between = 0.3;
	prepare = [&](AppliedEffect& effect) { effect.state.keys[kRadius] = {0, between, 1}; };
	const auto rounded = [](double seconds) { return HostTime(std::lround(seconds * 1e7) + 80, 10000000); };
	click([&](const Everything& e, ParamChange& change) {
		ParamKeyEdit edit;
		edit.written.push_back({rounded(between), ParamValue{Value(7.0), nullptr}});
		EXPECT_FALSE(change.editKeys(e.radius.id, std::move(edit)));
	});
	EXPECT_EQ(effect->state.keys[kRadius].size(), 3u) << "no second keyframe beside it";
	EXPECT_EQ(radiusAt(between), 7);
	click([&](const Everything& e, ParamChange& change) {
		ParamKeyEdit edit;
		edit.removed = {rounded(between)};
		EXPECT_FALSE(change.editKeys(e.radius.id, std::move(edit)));
	});
	EXPECT_EQ(effect->state.keys[kRadius], (std::vector<double>{0, 1}));
}

TEST_F(Keyframes, AValueThatDoesNotFitLeavesTheKeyframes)
{
	prepare = [](AppliedEffect& effect) { effect.state.keys[kRadius] = {0, 1}; };
	click([](const Everything& e, ParamChange& change) {
		ParamKeyEdit wrong{true, {}, {}};
		wrong.written.push_back({HostTime(), ParamValue{Value(std::string("much")), nullptr}});
		EXPECT_TRUE(change.editKeys(e.radius.id, wrong));
		EXPECT_EQ(change.editKeys(e.gradient.id, {}).code(), ErrorCode::Unsupported) << "an arbitrary value";
		EXPECT_EQ(change.editKeys(e.matte.id, {}).code(), ErrorCode::Unsupported) << "a layer";
		EXPECT_EQ(change.editKeys(e.reset.id, {}).code(), ErrorCode::Unsupported) << "a button";
	});
	EXPECT_EQ(effect->state.keys[kRadius], (std::vector<double>{0, 1}));
	EXPECT_EQ(effect->undoGroups, 0);
}

TEST_F(Keyframes, AHostWithoutTheSuiteRefusesThem)
{
	const auto refused = [](const Everything& e, ParamChange& change) {
		EXPECT_EQ(change.setKeys(e.radius, {{HostTime(), 1.0}}).code(), ErrorCode::Unsupported);
	};
	Options options;
	options.missingSuites = {kAEGPKeyframeSuite};
	click(refused, std::move(options));
	click(refused, premiere::options(), kMode);
}

TEST_F(Keyframes, TheUserPicksAColorOrCancels)
{
	Options options;
	options.suites = &panelSuites();
	std::optional<RGB> color;
	prepare = [](AppliedEffect& effect) { effect.picked = PF_PixelFloat{1, 0.5f, 0.25f, 2}; };
	const auto pick = [&](const Everything&, ParamChange& change) {
		const auto answer = change.pickColor("Tint", RGB{1, 0, 0.5});
		ASSERT_TRUE(answer.ok());
		color = answer.value();
	};
	click(pick, options);
	ASSERT_TRUE(effect->pickerStart);
	EXPECT_EQ(effect->pickerStart->red, 1);
	EXPECT_EQ(effect->pickerStart->blue, 0.5f);
	ASSERT_TRUE(color);
	EXPECT_EQ(*color, (RGB{0.5, 0.25, 2})) << "a color brighter than white stays one";
	effect->picked.reset();
	ASSERT_EQ(effect->change(kReset), PF_Err_NONE);
	EXPECT_FALSE(color) << "a cancel";
}

TEST_F(Keyframes, PremiereProHasNoneOfThem)
{
	click([](const Everything&, ParamChange& change) {
		EXPECT_EQ(change.pickColor("Tint", RGB{}).error().code(), ErrorCode::Unsupported);
		EXPECT_EQ(change.movePlayhead(HostTime()).code(), ErrorCode::Unsupported);
		EXPECT_EQ(change.effectStarts().error().code(), ErrorCode::Unsupported);
	}, premiere::options(), kMode);
}

TEST_F(Keyframes, TheTimeMarkerGoesToATimeOfTheLayer)
{
	prepare = [](AppliedEffect& effect) { effect.state.composition.layerStart = 4; };
	click([](const Everything&, ParamChange& change) { EXPECT_FALSE(change.movePlayhead(HostTime(3, 2))); });
	ASSERT_TRUE(effect->state.composition.timeMarker);
	EXPECT_NEAR(*effect->state.composition.timeMarker, 5.5, 1e-6);
}

TEST_F(Keyframes, TheLayersWithTheEffectAreFound)
{
	prepare = [](AppliedEffect& effect) {
		CompositionLayer first{AEGP_ObjectType_AV, AEGP_LightType_NONE, {}};
		first.start = 1;
		first.effects = {9, CompositionLayer::kThisEffect};
		CompositionLayer other = first;
		other.effects = {9};
		CompositionLayer twice = first;
		twice.start = 6;
		twice.effects = {CompositionLayer::kThisEffect, CompositionLayer::kThisEffect};
		effect.state.composition.layerStart = 4;
		effect.state.composition.layers = {first, other, twice};
	};
	std::vector<double> starts;
	click([&](const Everything&, ParamChange& change) {
		const auto found = change.effectStarts();
		ASSERT_TRUE(found.ok());
		for (const HostTime& time : found.value()) {
			starts.push_back(time.seconds());
		}
	});
	ASSERT_EQ(starts.size(), 4u);
	EXPECT_NEAR(starts[0], -3, 1e-6);
	EXPECT_NEAR(starts[1], 2, 1e-6);
	EXPECT_NEAR(starts[2], 2, 1e-6) << "the effect is on this layer twice";
	EXPECT_NEAR(starts[3], 0, 1e-6) << "the effect's own layer";
}

TEST_F(Keyframes, OnlyTheRevealedAlphaNarrowsAtRunTime)
{
	script.describe = [](auto& d) { d.dynamicFlags = d.readsTransparentPixels = true; };
	script.dynamic = [](const Everything& e, const ParamReader& params, DynamicFlags& flags) {
		flags.readsTransparentPixels = params.value(e.invert);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_TRUE(has(plugin->flags2, PF_OutFlag2_REVEALS_ZERO_ALPHA));
	effect = std::make_unique<AppliedEffect>(*plugin, layer());
	ASSERT_EQ(effect->send(PF_Cmd_QUERY_DYNAMIC_FLAGS), PF_Err_NONE) << effect->message;
	EXPECT_FALSE(has(effect->lastFlags2, PF_OutFlag2_REVEALS_ZERO_ALPHA));
	effect->state.values[kInvert].u.bd.value = 1;
	ASSERT_EQ(effect->send(PF_Cmd_QUERY_DYNAMIC_FLAGS), PF_Err_NONE);
	EXPECT_EQ(effect->lastFlags2, plugin->flags2);
}

TEST_F(Keyframes, AMenuShowsTheEntriesThatFit)
{
	std::vector<aegrip::PopupEntry> entries{{"a", "First"}, aegrip::PopupEntry::separator(), {"b", "Second"}};
	std::vector<ErrorCode> refused;
	script.describe = [](auto& d) { d.updatesParameterUI = true; };
	script.appearance = [&](const Everything& e, ParamAppearance& appearance, const Instance&) {
		refused = {appearance.setEntries(e.mode, {}).code(), appearance.setEntries(e.mode, std::vector<aegrip::PopupEntry>(4, {"x", "X"})).code(),
		           appearance.setEntries(e.mode, {{"a", "Fewer than the chosen row"}}).code(), appearance.setEntries(e.mode, {{"a", "A|B"}, {"b", "C"}, {"c", "D"}}).code()};
		return appearance.setEntries(e.mode, entries);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	effect = std::make_unique<AppliedEffect>(*plugin, layer());
	ASSERT_EQ(effect->updateUI(), PF_Err_NONE) << effect->message;
	EXPECT_EQ(refused, std::vector<ErrorCode>(4, ErrorCode::InvalidParameter));
	EXPECT_EQ(effect->entries[kMode], "First|(-|Second");
	effect->state.values[kMode].u.pd.value = 1;
	entries = {{"a", "Only"}};
	ASSERT_EQ(effect->updateUI(), PF_Err_NONE) << effect->message;
	EXPECT_EQ(effect->entries[kMode], "Only");
	EXPECT_EQ(effect->shown[kMode].u.pd.num_choices, 1);
}

TEST_F(Keyframes, PremiereProKeepsTheDeclaredEntries)
{
	ErrorCode code = ErrorCode::None;
	script.describe = [](auto& d) { d.updatesParameterUI = true; };
	script.appearance = [&](const Everything& e, ParamAppearance& appearance, const Instance&) {
		code = appearance.setEntries(e.mode, {{"a", "A"}, {"b", "B"}, {"c", "C"}}).code();
		return Error::none();
	};
	ASSERT_EQ(load(premiere::options()), PF_Err_NONE) << plugin->message;
	effect = std::make_unique<AppliedEffect>(*plugin, layer());
	ASSERT_EQ(effect->updateUI(), PF_Err_NONE) << effect->message;
	EXPECT_NE(code, ErrorCode::None) << "it ignores new labels (Q-PPRO-003)";
}

TEST_F(Keyframes, TheOptionsButtonHasTheEffectsOwnName)
{
	Options options;
	options.suites = &panelSuites();
	script.describe = [](auto& d) {
		d.optionsDialog = true;
		d.optionsName = "More...";
	};
	ASSERT_EQ(load(options), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(plugin->optionsName, "More...");
	options.missingSuites = {kPFEffectUISuite};
	ASSERT_EQ(load(options), PF_Err_NONE) << "a host without the suite shows its own word";
	EXPECT_EQ(plugin->optionsName, "");
	Options inPremiere = premiere::options();
	SuiteTable suites = *inPremiere.suites;
	suites.insert(panelSuites().begin(), panelSuites().end());
	inPremiere.suites = &suites;
	ASSERT_EQ(load(inPremiere), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(plugin->optionsName, "") << "Premiere Pro takes no name (Q-PPRO-019)";
	script.describe = [](auto& d) { d.optionsName = "More..."; };
	EXPECT_NE(load(), PF_Err_NONE) << "a name without a button";
}

TEST_F(Keyframes, TheBackgroundColorIsReadAndChangesTheFramesKey)
{
	std::optional<RGB> color;
	script.describe = [](auto& d) { d.mixesDependencies = true; };
	script.pre = [&](const Everything& e, PreRender& pre) {
		color = pre.background();
		return e.aegrip::Effect::preRender(pre);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	effect = std::make_unique<AppliedEffect>(*plugin, layer());
	const Rendered black = effect->render();
	ASSERT_EQ(black.error, PF_Err_NONE) << effect->message;
	EXPECT_EQ(color, (RGB{0, 0, 0}));
	effect->state.composition.background = {1, 0.25, 0.5, 1};
	const Rendered other = effect->render();
	EXPECT_EQ(color, (RGB{0.25, 0.5, 1}));
	EXPECT_NE(other.dependencies, black.dependencies);
	effect.reset();
	Options refusing;
	refusing.missingSuites = {kAEGPCompSuite};
	ASSERT_EQ(load(refusing), PF_Err_NONE) << plugin->message;
	effect = std::make_unique<AppliedEffect>(*plugin, layer());
	EXPECT_EQ(effect->render().error, PF_Err_NONE) << "a host that refuses it still gets its frame";
	EXPECT_FALSE(color);
	effect.reset();
	ASSERT_EQ(load(premiere::options()), PF_Err_NONE) << plugin->message;
	effect = std::make_unique<AppliedEffect>(*plugin, layer());
	ASSERT_EQ(premiere::render(*premiere::renderCopy(*effect)).error, PF_Err_NONE);
	EXPECT_FALSE(color) << "Premiere Pro has no composition";
}
