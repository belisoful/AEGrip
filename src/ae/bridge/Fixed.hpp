// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Fixed.hpp
	@brief Adobe's 16.16 numbers.
*/
#pragma once

#include <aegrip/raw/Adobe.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! A number in Adobe's 16.16 form, clamped to its range of about ±32768. */
inline PF_Fixed toFixed(double value) noexcept
{
	constexpr double kMost = static_cast<double>(std::numeric_limits<PF_Fixed>::max());
	return static_cast<PF_Fixed>(std::llround(std::clamp(value * 65536.0, -kMost, kMost)));
}

inline double fromFixed(PF_Fixed value) noexcept
{
	return static_cast<double>(value) / 65536.0;
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
