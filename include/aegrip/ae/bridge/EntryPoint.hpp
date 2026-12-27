// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EntryPoint.hpp
	@brief The functions an Adobe host calls in a plug-in, made from an `Effect`.

	Introduced in AEGrip 0.1.0. A plug-in states `AEGRIP_EFFECT(MyEffect)` once, at global scope. A binary
	holds one effect, because Premiere Pro does not support several.

	The functions pass Adobe's structures through as untyped pointers. This header therefore needs no
	SDK, and neither does an author's effect.
*/
#pragma once

#include <aegrip/ae/effect/Effect.hpp>

#include <cstdint>
#include <memory>

AEGRIP_NAMESPACE_BEGIN

/*! An effect as a host sees it. Every function is a catch boundary. */
class EffectModule {
public:
	using Make = std::unique_ptr<Effect> (*)();

	/*! The name of the exported entry point, which the resource states. */
	static constexpr const char* kEntryName = "EffectMain";

	/*! Keeps the maker. The effect is made on the host's first call. */
	explicit EffectModule(Make make);
	~EffectModule();
	EffectModule(const EffectModule&) = delete;
	EffectModule& operator=(const EffectModule&) = delete;

	/*! Answers a command. The arguments are those of Adobe's entry point, and so is the result. */
	std::int32_t handle(std::int32_t command, void* inData, void* outData, void** params, void* output, void* extra) noexcept;
	/*! Tells the host the effect's names. The arguments are those of Adobe's
	    `PluginDataEntryFunction2`. */
	std::int32_t registerWith(void* data, void* callback) noexcept;
	/*! Gives Premiere Pro the functions of its GPU filter. The arguments are those of Adobe's
	    `xGPUFilterEntry`. An effect without `rendersOnGpu`, and a build without the Premiere Pro SDK,
	    refuse, and the host renders in software. */
	std::int32_t gpuFilter(std::uint32_t hostVersion, std::int32_t* index, bool startup, void* suites, void* filter, void* info) noexcept;

private:
	struct State;
	std::unique_ptr<State> state_;
};

AEGRIP_NAMESPACE_END

#if defined(_WIN32)
#define AEGRIP_EXPORT __declspec(dllexport)
#else
#define AEGRIP_EXPORT __attribute__((visibility("default")))
#endif

/*! Makes the effect of this binary. `AEGRIP_EFFECT` defines it, and the tool that writes the resource
    calls it. */
std::unique_ptr<::aegrip::Effect> aegripMakeEffect();

/*! Exports a class derived from `Effect` as the plug-in's effect.

	The module is never destroyed: static destructors run while the system unloads the binary, and a GPU
	driver called there can wait forever. */
#define AEGRIP_EFFECT(EffectClass)                                                                                                          \
	std::unique_ptr<::aegrip::Effect> aegripMakeEffect() { return std::make_unique<EffectClass>(); }                                         \
	static ::aegrip::EffectModule& aegripModule()                                                                                            \
	{                                                                                                                                        \
		static ::aegrip::EffectModule& module = *new ::aegrip::EffectModule(&aegripMakeEffect);                                               \
		return module;                                                                                                                       \
	}                                                                                                                                        \
	extern "C" AEGRIP_EXPORT std::int32_t EffectMain(std::int32_t command, void* inData, void* outData, void** params, void* output, void* extra) \
	{                                                                                                                                        \
		return aegripModule().handle(command, inData, outData, params, output, extra);                                                       \
	}                                                                                                                                        \
	extern "C" AEGRIP_EXPORT std::int32_t PluginDataEntryFunction2(void* data, void* callback, void* suites, const char* host, const char* version) \
	{                                                                                                                                        \
		static_cast<void>(suites);                                                                                                           \
		static_cast<void>(host);                                                                                                             \
		static_cast<void>(version);                                                                                                          \
		return aegripModule().registerWith(data, callback);                                                                                  \
	}                                                                                                                                        \
	extern "C" AEGRIP_EXPORT std::int32_t xGPUFilterEntry(std::uint32_t hostVersion, std::int32_t* index, std::int32_t startup, void* suites, void* filter, void* info) \
	{                                                                                                                                        \
		return aegripModule().gpuFilter(hostVersion, index, startup != 0, suites, filter, info);                                             \
	}
