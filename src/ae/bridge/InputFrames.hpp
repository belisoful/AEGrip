// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InputFrames.hpp
	@brief The frames that a button's click reads, through After Effects' render suites.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/HostTime.hpp>
#include <aegrip/ae/effect/InputFrames.hpp>

#include <memory>
#include <string>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! Renders the layer up to the effect at a layer time, in full size and 32 bits, and lends the frame. A host
    without the suites gives `MissingHostFeature`. */
Error readInputFrame(const PF_InData& in, AEGP_PluginID plugin, HostTime time, const InputUse& use);

/*! After Effects' progress window. An object that shows nothing where the host has none. */
std::unique_ptr<ProgressDialog> newProgressDialog(const PF_InData& in, const std::string& title);

}  // namespace bridge

AEGRIP_NAMESPACE_END
