// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect in OfxGrip's model whose hooks a test writes, loaded into the mini host.
#pragma once

#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"

#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>
#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/adapters/ofxgrip/Registration.hpp>
#include <aegrip/ae/bridge/EntryPoint.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

namespace ofxmodel {

using namespace minihost;
using namespace aegrip::ofxgrip;

/*! What a test wants the author's effect to do. */
struct Script {
	std::function<void(EffectDescriptor&)> describe;
	std::function<void(ContextDescriptor&)> context;
	std::function<Error(ImageEffect&)> created;
	std::function<Error(ImageEffect&, const InstanceChangedArgs&)> changed;
	std::function<std::optional<RectD>(ImageEffect&, const RegionArgs&)> definition;
	std::function<std::optional<ClipRegions>(ImageEffect&, const RegionArgs&)> interest;
	std::function<std::optional<ClipFrames>(Time)> frames;
	std::function<std::optional<Identical>(const RenderSnapshot&)> identity;
	std::function<Error(ImageEffect&, RenderFrame&)> render;
	std::function<std::unique_ptr<OverlayControl>(ImageEffect&, OverlayParameters&)> overlay;
	/*! Makes the objects. Empty makes the scripted ones. */
	EffectMaker make;
	EffectRegistration registration{.identifier = "org.belisoful.aegrip.ofxmodel"};
};

inline Script script;
/*! The effect of the plug-in that was set up last. */
inline ImageEffectPlugin* native{nullptr};
inline std::mutex seenMutex;
inline std::vector<RenderSnapshot> seen;
inline std::atomic<int> living{0};
inline std::atomic<int> creations{0};

/*! Copies the source, times a number. */
inline Error scale(RenderFrame& frame, float gain)
{
	const InputImage* source = frame.source();
	return frame.forEachBand([&](const RectI& band) {
		for (int y = band.y1; y < band.y2; ++y) {
			for (int x = band.x1; x < band.x2; ++x) {
				auto* out = reinterpret_cast<float*>(frame.output.pixel(x, y));
				const auto* in = source == nullptr || !source->connected ? nullptr : reinterpret_cast<const float*>(source->view.pixel(x, y));
				for (int c = 0; c < 4; ++c) {
					out[c] = in == nullptr ? 0 : in[c] * (c == 3 ? 1 : gain);
				}
			}
		}
	});
}

class Author final : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) override
	{
		effect.label = "Model";
		if (script.describe) {
			script.describe(effect);
		}
	}
	void describeInContext(ContextDescriptor& context) override { script.context(context); }
	Error created() override
	{
		++living;
		++creations;
		return script.created ? script.created(*this) : Error::none();
	}
	void destroyed() noexcept override { --living; }
	Error changed(const InstanceChangedArgs& change) override { return script.changed ? script.changed(*this, change) : Error::none(); }
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot&) override { return script.definition ? script.definition(*this, args) : std::nullopt; }
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot&) override { return script.interest ? script.interest(*this, args) : std::nullopt; }
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot&) override { return script.frames ? script.frames(time) : std::nullopt; }
	std::optional<Identical> identity(const IsIdentityArgs&, const RenderSnapshot& snapshot) override { return script.identity ? script.identity(snapshot) : std::nullopt; }
	std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) override { return script.overlay ? script.overlay(*this, parameters) : nullptr; }
	Error render(RenderFrame& frame) override
	{
		{
			const std::lock_guard lock(seenMutex);
			seen.push_back(frame.snapshot);
		}
		return script.render ? script.render(*this, frame) : scale(frame, static_cast<float>(frame.snapshot.number(1, 1)));
	}
};

inline PixelF gradient(double x, double y, double seconds)
{
	return {static_cast<float>(x / 40), static_cast<float>(y / 30), static_cast<float>(seconds / 10), static_cast<float>(0.5 + x / 80)};
}

inline Picture layer()
{
	return {40, 30, &gradient};
}

inline float worst(const PixelF& a, const PixelF& b)
{
	return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
}

class OfxModel : public ::testing::Test {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		script = {};
		script.context = [](ContextDescriptor& context) {
			context.params().addDouble("gain").id(1).defaultValue(1).range(0, 10);
		};
		seen.clear();
		creations = 0;
	}
	void TearDown() override
	{
		plugin.reset();
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
		EXPECT_EQ(living, 0) << "an object lives on";
		script = {};
	}
	PF_Err load(Options options = {})
	{
		plugin.reset();
		module_ = std::make_unique<aegrip::EffectModule>([]() -> std::unique_ptr<aegrip::Effect> {
			auto made = std::make_unique<ImageEffectPlugin>(script.registration, script.make ? script.make : makerOf<Author>());
			native = made.get();
			return made;
		});
		plugin = std::make_unique<Plugin>(
			[module = module_.get()](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) { return module->handle(command, in, out, params, world, extra); },
			std::move(options));
		return plugin->setUp();
	}
	/*! The host's index of a disk ID, or -1. */
	int index(A_long id) const
	{
		for (std::size_t i = 1; i < plugin->params.size(); ++i) {
			if (plugin->params[i].uu.id == id) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}
	/*! The host's index of a label, or -1. */
	int named(const std::string& label) const
	{
		for (std::size_t i = 1; i < plugin->params.size(); ++i) {
			if (label == plugin->params[i].PF_DEF_NAME) {
				return static_cast<int>(i);
			}
		}
		return -1;
	}
	const PF_ParamDef& declared(A_long id) const { return plugin->params.at(static_cast<std::size_t>(index(id))); }
	PF_ParamDef& def(AppliedEffect& effect, const std::string& label)
	{
		const int found = named(label);
		if (found < 0) {
			std::string all;
			for (const PF_ParamDef& each : plugin->params) {
				all += std::string(all.empty() ? "" : ", ") + each.PF_DEF_NAME;
			}
			throw std::runtime_error("no parameter " + label + " in " + all);
		}
		return effect.state.values.at(static_cast<std::size_t>(found));
	}
	PF_ParamDef& def(AppliedEffect& effect, A_long id) { return effect.state.values.at(static_cast<std::size_t>(index(id))); }

	std::unique_ptr<Plugin> plugin;

private:
	std::unique_ptr<aegrip::EffectModule> module_;
	std::size_t handles_{0};
};

}  // namespace ofxmodel
