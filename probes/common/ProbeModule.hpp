// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeModule.hpp
	@brief An effect's entry points with a log around them.

	A probe states `AEGRIP_PROBE(Class, {.name = "…"})` in place of `AEGRIP_EFFECT(Class)`. AEGrip answers
	every call as in any effect. The module writes what the host passed, what AEGrip answered, and what the
	host's own functions gave to AEGrip in between.
*/
#pragma once

#include "ProbeLog.hpp"

#include <aegrip/ae/bridge/EntryPoint.hpp>
#include <aegrip/raw/EntryArguments.hpp>
#include <aegrip/raw/Premiere.hpp>

namespace probe {

/*! What a probe does in another way than an effect of AEGrip. */
struct Options {
	const char* name{""};
	/*! The name for the menu that the registration call states. Without one it is the resource's. */
	const char* registeredName{nullptr};
	/*! What the registration function returns after it registered the effect. */
	std::int32_t registrationResult{0};
	/*! Flags that global setup states beyond the resource's. */
	A_long undeclaredFlags{0};
	/*! `PF_Cmd_GET_FLATTENED_SEQUENCE_DATA` leaves the host's place as it was. */
	bool leavesFlatPlace{false};
	/*! Asks Premiere Pro for controls and overlays, which AEGrip does not do. */
	bool drawsInPremiere{false};
};

/*! The arguments of the command that runs on this thread, for a hook that needs Adobe's functions. Null
    outside a command. */
const aegrip::raw::EntryArguments* currentCall() noexcept;

/*! A suite, or null. The caller gives it back with `releaseSuite`. */
const void* acquireSuite(SPBasicSuite* basic, const char* name, int version) noexcept;
void releaseSuite(SPBasicSuite* basic, const char* name, int version) noexcept;

/*! Runs work with a suite of the current command. Writes a line when the host lacks it. */
template <typename T, typename Work>
void withSuite(const char* name, int version, const Work& work)
{
	const aegrip::raw::EntryArguments* call = currentCall();
	SPBasicSuite* basic = call == nullptr ? nullptr : call->in->pica_basicP;
	const auto* suite = static_cast<const T*>(acquireSuite(basic, name, version));
	if (suite == nullptr) {
		write("no_suite", Fields().add("suite", name).add("version", version));
		return;
	}
	work(*suite, *call->in);
	releaseSuite(basic, name, version);
}

/*! The identifier After Effects gave the probe for its general functions, or 0. */
AEGP_PluginID pluginId() noexcept;

/*! The entry points of a probe. */
class Module {
public:
	Module(aegrip::EffectModule::Make make, Options options);

	std::int32_t handle(std::int32_t command, void* inData, void* outData, void** params, void* output, void* extra) noexcept;
	std::int32_t registerWith(void* data, void* callback, const char* host, const char* version) noexcept;
	std::int32_t gpuFilter(std::uint32_t hostVersion, std::int32_t* index, bool startup, void* suites, void* filter, void* info) noexcept;

private:
	std::int32_t answer(const aegrip::raw::EntryArguments& call) noexcept;

	aegrip::EffectModule effect_;
	Options options_;
};

/*! Puts a log around the functions of a GPU filter that was filled in. */
void watchGpuFilter(void* filter) noexcept;

}  // namespace probe

/*! Exports a class derived from `Effect` as a probe. The options follow as a list in braces. */
#define AEGRIP_PROBE(EffectClass, ...)                                                                                                         \
	std::unique_ptr<::aegrip::Effect> aegripMakeEffect() { return std::make_unique<EffectClass>(); }                                            \
	static ::probe::Module& probeModule()                                                                                                       \
	{                                                                                                                                           \
		static ::probe::Module& module = *new ::probe::Module(&aegripMakeEffect, ::probe::Options __VA_ARGS__);                                  \
		return module;                                                                                                                          \
	}                                                                                                                                           \
	extern "C" AEGRIP_EXPORT std::int32_t EffectMain(std::int32_t command, void* inData, void* outData, void** params, void* output, void* extra) \
	{                                                                                                                                           \
		return probeModule().handle(command, inData, outData, params, output, extra);                                                            \
	}                                                                                                                                           \
	extern "C" AEGRIP_EXPORT std::int32_t PluginDataEntryFunction2(void* data, void* callback, void* suites, const char* host, const char* version) \
	{                                                                                                                                           \
		static_cast<void>(suites);                                                                                                              \
		return probeModule().registerWith(data, callback, host, version);                                                                        \
	}                                                                                                                                           \
	extern "C" AEGRIP_EXPORT std::int32_t xGPUFilterEntry(std::uint32_t hostVersion, std::int32_t* index, std::int32_t startup, void* suites, void* filter, void* info) \
	{                                                                                                                                           \
		return probeModule().gpuFilter(hostVersion, index, startup != 0, suites, filter, info);                                                  \
	}
