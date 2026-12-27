// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  GpuFilter.hpp
	@brief Premiere Pro's GPU path: a filter with an entry point and functions of its own.

	The host makes an instance of the filter for each set of parameters, asks it which other frames it
	reads, and has it render frames that live on the GPU. No effect command is involved, so
	`Effect::command` sees none of this. Each request reads the parameters at its own time (D-002).

	A refusal is always safe, because the host then renders in software. The filter refuses a device
	that is not Metal, a parameter whose value has a form it does not know, and an effect whose sequence
	data it cannot reach.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/Effect.hpp>

#include <cstdint>
#include <functional>
#include <memory>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The arguments of the filter's entry point. */
struct GpuFilterEntry {
	std::uint32_t hostVersion;
	std::int32_t* index;
	bool startup;
	void* suites;
	void* filter;
	void* info;
};

/*! Answers the entry point. `declared` gives the effect, and it can throw. */
std::int32_t answerGpuFilterEntry(const GpuFilterEntry& entry, const std::function<std::shared_ptr<const EffectDeclaration>()>& declared) noexcept;

}  // namespace bridge

AEGRIP_NAMESPACE_END
