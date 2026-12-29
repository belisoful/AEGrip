// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect in FxGrip's model whose hooks a test writes, loaded into the mini host.
#pragma once

#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"
#include "../minihost/Premiere.hpp"

#include <aegrip/adapters/fxgrip/Effect.hpp>
#include <aegrip/adapters/fxgrip/Regression.hpp>
#include <aegrip/ae/bridge/EntryPoint.hpp>
#include <aegrip/core/CustomInterpolation.hpp>
#include <aegrip/core/LicensingProviders.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <mutex>
#include <stdexcept>

namespace fxmodel {

using namespace minihost;
using namespace aegrip::fxgrip;
using aegrip::Bytes;
using aegrip::Error;
using aegrip::ErrorCode;
using aegrip::FrameRange;
using aegrip::LicenseStatus;
using aegrip::MessageKind;
using aegrip::ParameterId;
using aegrip::ParameterType;
using aegrip::Point2D;
using aegrip::RectD;
using aegrip::RectI;
using aegrip::RGB;
using aegrip::RGBA;
using aegrip::StaticLicensingProvider;
using aegrip::Time;
using aegrip::Value;
using aegrip::Version;

/*! What a test wants the author's effect to do. */
struct Script {
	std::function<void(Effect&)> created;
	std::function<Error(Effect&, unsigned, unsigned, Version)> migrate;
	std::function<Error(Effect&, const ChangeEvent&)> changed;
	std::function<Error(Effect&, RenderSnapshotBuilder&)> snapshot;
	std::function<void(const RegionArgs&, RectD&, bool&)> definition;
	std::function<void(const RegionArgs&, std::map<std::string, RectD>&, bool&)> interest;
	std::function<void(Time, std::map<std::string, std::vector<FrameRange>>&, bool&)> frames;
	std::function<void(const RenderSnapshot&, std::string&, Time&, bool&)> identity;
	std::function<Error(RenderContext&)> render;
	std::function<std::unique_ptr<aegrip::OverlayControl>(aegrip::OverlayParameters&)> overlay;
	std::function<Error(const aegrip::ImageView&, Time, long, Bytes&, bool&)> analyze;
	std::function<CustomView(ParameterId, const CustomValue&)> customView;
	std::function<void(EffectFactory&)> factory;
	/*! Makes the objects. Empty makes the scripted ones. */
	std::function<std::unique_ptr<Effect>()> make;
	std::shared_ptr<aegrip::LicensingProvider> licensing;
	EffectManifest manifest;
};

inline Script script;
inline std::mutex seenMutex;
inline std::vector<RenderSnapshot> seen;

enum Id : ParameterId { kGain = 1, kAmount, kCenter, kLook, kTint, kTitle, kGo, kRamp, kGroup, kSeed, kReroll, kPicture, kFont, kPlain, kMacro, kProgress };

/*! Multiplies the source by the gain, unless the test renders itself. */
inline Error scale(RenderContext& context)
{
	const auto gain = static_cast<float>(context.snapshot.number(kGain, 1));
	const InputImage* source = context.source();
	return context.forEachBand([&](const RectI& band) {
		for (int y = band.y1; y < band.y2; ++y) {
			for (int x = band.x1; x < band.x2; ++x) {
				auto* out = reinterpret_cast<float*>(context.output().pixel(x, y));
				const auto* in = source == nullptr ? nullptr : reinterpret_cast<const float*>(source->view().pixel(x, y));
				for (int c = 0; in != nullptr && c < 4; ++c) {
					out[c] = in[c] * (c == 3 ? 1 : gain);
				}
			}
		}
	});
}

class Author final : public Effect {
public:
	Error onCreate() override
	{
		if (script.created) {
			script.created(*this);
		}
		return Error::none();
	}
	Error onMigrate(unsigned from, unsigned to, Version version) override { return script.migrate ? script.migrate(*this, from, to, version) : Error::none(); }
	Error onInstanceChanged(const ChangeEvent& change) override { return script.changed ? script.changed(*this, change) : Error::none(); }
	Error onBuildSnapshot(RenderSnapshotBuilder& builder, const RenderInfo&) override { return script.snapshot ? script.snapshot(*this, builder) : Error::none(); }
	Error onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot&, RectD& region, bool& handled) override
	{
		if (script.definition) {
			script.definition(args, region, handled);
		}
		return Error::none();
	}
	Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot&, std::map<std::string, RectD>& regions, bool& handled) override
	{
		if (script.interest) {
			script.interest(args, regions, handled);
		}
		return Error::none();
	}
	Error onFramesNeeded(Time time, const RenderSnapshot&, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) override
	{
		if (script.frames) {
			script.frames(time, frames, handled);
		}
		return Error::none();
	}
	Error onIsIdentity(const RegionArgs&, const RenderSnapshot& snapshot, std::string& clip, Time& time, bool& identity) override
	{
		if (script.identity) {
			script.identity(snapshot, clip, time, identity);
		}
		return Error::none();
	}
	std::unique_ptr<aegrip::OverlayControl> createOverlay(aegrip::OverlayParameters& parameters) override { return script.overlay ? script.overlay(parameters) : nullptr; }
	CustomView createCustomView(ParameterId id, const CustomValue& value) override { return script.customView ? script.customView(id, value) : CustomView{}; }
	Error onAnalyzeFrame(const aegrip::ImageView& frame, Time time, long index, Bytes& record, bool& store) override { return script.analyze ? script.analyze(frame, time, index, record, store) : Error::none(); }
	Error render(RenderContext& context) override
	{
		{
			const std::lock_guard lock(seenMutex);
			seen.push_back(context.snapshot);
		}
		return script.render ? script.render(context) : scale(context);
	}
};

class Factory final : public EffectFactory {
public:
	Factory()
	{
		if (script.factory) {
			script.factory(*this);
		}
	}
	const EffectManifest& manifest() const override { return manifest_; }
	std::unique_ptr<Effect> create() const override { return script.make ? script.make() : std::make_unique<Author>(); }
	std::shared_ptr<aegrip::LicensingProvider> licensingProvider() override { return script.licensing; }

private:
	EffectManifest manifest_{script.manifest};
};

inline PixelF gradient(double x, double y, double seconds)
{
	return {static_cast<float>(x / 40), static_cast<float>(y / 30), static_cast<float>(seconds / 10), static_cast<float>(0.5 + x / 80)};
}

inline Picture layer()
{
	return {40, 30, &gradient};
}

inline EffectManifest empty()
{
	EffectManifest manifest;
	manifest.identity.pluginId = "org.belisoful.aegrip.model";
	manifest.identity.name = "Model";
	manifest.identity.uuid = "A3B57C0E-6B0B-4A86-9E68-8B1B1B6C2F10";
	return manifest;
}

inline EffectManifest everything()
{
	EffectManifest manifest = empty();
	ParameterSpec center = ParameterSpec::pointParam(kCenter, "center", "Center", {0.25, 0.75});
	center.fractionalDefault = true;
	ParameterSpec look = ParameterSpec::menuParam(kLook, "look", "Look", {{"plain", "Plain"}, {"strong", "Strong"}, {"named", "Named"}}, 0);
	TargetPreset strong;
	strong.values = {{"gain", Value(3.0)}, {"tint", Value(RGBA{1, 0.5, 0, 0.25})}, {"title", Value(std::string("Strong"))}};
	strong.flags = {{"amount", {"+disabled"}}, {"plain", {"+hidden"}}};
	strong.labels = {{"gain", "Power"}};
	strong.tags = {{"gain", {"loud"}}};
	strong.meta = {{"gain", {{"unit", Value(std::string("dB"))}}}};
	TargetPreset plain;
	plain.flags = {{"amount", {"-disabled"}}, {"plain", {"-hidden"}}};
	look.withTargetPreset("strong", strong).withTargetPreset("plain", plain);
	ParameterSpec seed = ParameterSpec::randomParam(kSeed, "seed", "Seed", 107, 100, 200);
	ParameterSpec picture;
	picture.id = kPicture;
	picture.key = "picture";
	picture.type = ParameterType::ImageRef;
	picture.label = "Picture";
	ParameterSpec font = ParameterSpec::fontParam(kFont, "font", "Font", "Lato");
	font.options = {{"Arial", "Arial"}, {"Lato", "Lato"}, {"Times", "Times"}};
	ParameterSpec plainColor = ParameterSpec::rgbParam(kPlain, "plain", "Plain Color", {0.5, 0.5, 0.5});
	plainColor.alphaParameter = kAmount;
	ParameterSpec macro = ParameterSpec::boolParam(kMacro, "macro", "Macro", false);
	macro.withHost("premiere", {true, std::nullopt}).withHost("aftereffects", {false, "Macro AE"});
	ParameterSpec progress;
	progress.id = kProgress;
	progress.key = "progress";
	progress.type = ParameterType::Progress;
	progress.label = "Progress";
	manifest.parameters = {ParameterSpec::floatParam(kGain, "gain", "Gain", 1, 0, 10),
	                       ParameterSpec::percentParam(kAmount, "amount", "Amount", 0.5),
	                       center,
	                       look,
	                       ParameterSpec::rgbaParam(kTint, "tint", "Tint", {0.25, 0.5, 0.75, 0.5}),
	                       ParameterSpec::stringParam(kTitle, "title", "Title", "Hello"),
	                       ParameterSpec::buttonParam(kGo, "go", "Go", "go"),
	                       ParameterSpec::gradientParam(kRamp, "ramp", "Ramp"),
	                       ParameterSpec::groupParam(kGroup, "group", "Group", {seed, ParameterSpec::rerollButton(kReroll, seed)}),
	                       picture,
	                       font,
	                       plainColor,
	                       macro,
	                       progress};
	return manifest;
}

/*! The premultiplied color of the picture, times the gain. */
inline PixelF scaled(double x, double y, float gain, double seconds = 0)
{
	const PixelF c = gradient(x, y, seconds);
	return {c.r * gain, c.g * gain, c.b * gain, c.a};
}

inline float worst(const PixelF& a, const PixelF& b)
{
	return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
}

class FxGripEffect : public ::testing::Test {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		script = {};
		script.manifest = everything();
		seen.clear();
	}
	void TearDown() override
	{
		plugin.reset();
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
		script = {};
	}
	PF_Err load(Options options = {})
	{
		plugin.reset();
		module_ = std::make_unique<aegrip::EffectModule>([]() -> std::unique_ptr<aegrip::Effect> { return std::make_unique<ManifestEffect>(std::make_unique<Factory>()); });
		plugin = std::make_unique<Plugin>(
			[module = module_.get()](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) { return module->handle(command, in, out, params, world, extra); },
			std::move(options));
		return plugin->setUp();
	}
	int index(A_long id) const
	{
		for (std::size_t i = 1; i < plugin->params.size(); ++i) {
			if (plugin->params[i].uu.id == id) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}
	PF_ParamDef& def(AppliedEffect& effect, A_long id) { return effect.state.values.at(static_cast<std::size_t>(index(id))); }
	std::string text(AppliedEffect& effect, A_long id) { return Arbitrary(*plugin, index(id)).print(def(effect, id).u.arb_d.value); }
	PF_Err choose(AppliedEffect& effect, int row)
	{
		return effect.change(index(kLook), [row](PF_ParamDef& value) { value.u.pd.value = row; });
	}

	std::unique_ptr<Plugin> plugin;

private:
	std::unique_ptr<aegrip::EffectModule> module_;
	std::size_t handles_{0};
};

}  // namespace fxmodel
