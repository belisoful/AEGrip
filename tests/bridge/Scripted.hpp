// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect whose hooks a test writes, loaded into the mini host.
#pragma once

#include "../ae/Sample.hpp"
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"

#include <aegrip/ae/bridge/EntryPoint.hpp>
#include <aegrip/raw/EntryArguments.hpp>

#include <gtest/gtest.h>

#include <mutex>

namespace scripted {

using namespace minihost;
using aegrip::Command;
using aegrip::CommandCall;
using aegrip::DynamicFlags;
using aegrip::Error;
using aegrip::ErrorCode;
using aegrip::HostTime;
using aegrip::Instance;
using aegrip::ParamAppearance;
using aegrip::ParamChange;
using aegrip::ParamReader;
using aegrip::PreRender;
using aegrip::RenderFrame;
using aegrip::RenderInfo;
using sample::Everything;
using sample::Gradient;
using sample::Note;

/*! What a test wants an effect to do. */
struct Script {
	std::function<void(aegrip::EffectDescriptor&)> describe;
	std::function<Error(const Everything&, PreRender&)> pre;
	std::function<Error(const Everything&, const RenderFrame&)> render;
	std::function<Error(const Everything&, ParamChange&)> changed;
	std::function<Error(const Everything&, ParamAppearance&, const Instance&)> appearance;
	std::function<Error(const Everything&, const ParamReader&, DynamicFlags&)> dynamic;
	std::function<Error(Instance&)> created;
	std::function<Error(Instance&, std::string&)> options;
	std::function<Error(Instance&, void*)> message;
	std::function<std::string(bool)> dependencies;
	std::function<std::unique_ptr<aegrip::EffectControl>(const Everything&, aegrip::ParameterId, aegrip::UiParameters&)> control;
};

inline Script script;
inline std::mutex seenMutex;
inline std::vector<Command> seen;
inline std::vector<std::string> lives;

class Scripted final : public Everything {
public:
	Scripted()
	{
		describe = [](aegrip::EffectDescriptor& descriptor) {
			if (script.describe) {
				script.describe(descriptor);
			}
		};
		pre = script.pre;
		control = script.control;
	}
	void teardown() override { lives.emplace_back("teardown"); }
	void command(const CommandCall& call) const override
	{
		EXPECT_EQ(static_cast<int>(aegrip::raw::entryArguments(call).command), call.selector);
		const std::lock_guard lock(seenMutex);
		seen.push_back(call.command);
	}
	Error sequenceCreated(Instance& instance) const override
	{
		lives.emplace_back("created");
		return script.created ? script.created(instance) : Error::none();
	}
	Error sequenceRestored(Instance& instance) const override
	{
		lives.push_back("restored " + instance.data<Note>().text);
		return Error::none();
	}
	void sequenceDestroyed(const Instance& instance) const override { lives.push_back("destroyed " + instance.data<Note>().text); }
	Error paramChanged(ParamChange& change) const override { return script.changed ? script.changed(*this, change) : Error::none(); }
	Error updateParamsUI(ParamAppearance& appearance, const Instance& instance) const override { return script.appearance ? script.appearance(*this, appearance, instance) : Error::none(); }
	Error dynamicFlags(const ParamReader& params, DynamicFlags& flags) const override { return script.dynamic ? script.dynamic(*this, params, flags) : Error::none(); }
	Error options(Instance& instance, std::string& message) const override { return script.options(instance, message); }
	Error messageReceived(Instance& instance, void* message) const override { return script.message(instance, message); }
	std::string externalDependencies(const Instance&, bool missingOnly) const override { return script.dependencies(missingOnly); }
	Error render(const RenderFrame& frame) const override { return script.render ? script.render(*this, frame) : frame.copy(kInput); }
};

// The host's indices. A topic takes one for its start and one for its end.
enum Index { kRadius = 1, kCount, kLook, kMode, kTint, kInvert, kLookEnd, kAngle, kCenter, kTarget, kMatte, kPath, kGradient, kReset };

inline PixelF ramp(double x, double y, double)
{
	return {static_cast<float>(x / 40), static_cast<float>(y / 30), 0.5f, 1.0f};
}

inline Picture layer()
{
	return {40, 30, &ramp};
}

class Bridge : public ::testing::Test {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		script = {};
		seen.clear();
		lives.clear();
	}
	void TearDown() override
	{
		plugin.reset();
		EXPECT_EQ(takeBrokenRules(), expectedRules);
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
		script = {};
	}
	/*! Loads the scripted effect into a host. */
	PF_Err load(Options options = {})
	{
		plugin.reset();
		module_ = std::make_unique<aegrip::EffectModule>([]() -> std::unique_ptr<aegrip::Effect> { return std::make_unique<Scripted>(); });
		plugin = std::make_unique<Plugin>(
			[module = module_.get()](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) { return module->handle(command, in, out, params, world, extra); },
			std::move(options));
		return plugin->setUp();
	}

	std::unique_ptr<Plugin> plugin;
	std::vector<std::string> expectedRules;

private:
	std::unique_ptr<aegrip::EffectModule> module_;
	std::size_t handles_{0};
};

}  // namespace scripted
