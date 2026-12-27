// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderCall.hpp
	@brief What the render commands of both applications share.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/Effect.hpp>
#include <aegrip/ae/host/HostProfile.hpp>

#include <cstdint>
#include <cstdlib>
#include <numeric>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! What a render command works with. */
struct RenderCall {
	const EffectDeclaration& declaration;
	const HostProfile& profile;
	PF_InData& in;
	PF_OutData& out;
};

/*! A GPU the host renders on. */
struct GpuDevice {
	GpuApi api{GpuApi::None};
	void* device{nullptr};
	void* queue{nullptr};
};

inline double ratioOf(const PF_RationalScale& scale) noexcept
{
	return scale.num > 0 && scale.den > 0 ? static_cast<double>(scale.num) / static_cast<double>(scale.den) : 1.0;
}

/*! The frame rate from the step between frames. The step is negative in a reversed layer, and zero where
    the host has none. */
inline Rational frameRate(const PF_InData& in) noexcept
{
	const std::int64_t step = std::abs(static_cast<std::int64_t>(in.time_step != 0 ? in.time_step : in.local_time_step));
	if (step == 0 || in.time_scale == 0) {
		return RenderInfo{}.frameRate;
	}
	const auto scale = static_cast<std::int64_t>(in.time_scale);
	const std::int64_t common = std::gcd(scale, step);
	return {scale / common, step / common};
}

inline Field fieldOf(PF_Field field) noexcept
{
	return field == PF_Field_UPPER ? Field::Upper : field == PF_Field_LOWER ? Field::Lower : Field::None;
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
