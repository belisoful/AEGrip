// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Clip.hpp
	@brief Reads the clip an effect is on from Premiere Pro.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/ClipInfo.hpp>
#include <aegrip/ae/host/HostProfile.hpp>

#include <optional>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The clip. Nothing in a host without clips, in a build without the Premiere Pro SDK, and where the host
    lacks a function or refuses one. */
std::optional<ClipInfo> clipInfo(const PF_InData& in, const HostProfile& profile);

/*! Tells the host that the pictures depend on the clip's name. */
void dependOnClipName(const PF_InData& in);

}  // namespace bridge

AEGRIP_NAMESPACE_END
