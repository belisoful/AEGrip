// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Composition.hpp
	@brief Reads the composition's camera and lights through the AEGP suites.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/Composition.hpp>
#include <aegrip/ae/effect/HostTime.hpp>

#include <optional>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The camera layer that shows the composition at the layer's time, or nothing for a composition without
    one. Valid in a render's commands. */
std::optional<CompositionCamera> readCamera(const PF_InData& in, HostTime time);
/*! The light layers that are on at the layer's time, in the order of the timeline. */
std::vector<CompositionLight> readLights(const PF_InData& in, HostTime time);
/*! The background color of the composition. */
std::optional<RGB> readBackground(const PF_InData& in);
/*! Moves the composition's time marker to the layer's time. Valid in a user's change. */
void moveTimeMarker(const PF_InData& in, HostTime time);
/*! The starts of the composition's layers with this effect, in the time of this layer. Valid in a user's
    change. */
std::vector<HostTime> startsOfEffect(const PF_InData& in, AEGP_PluginID plugin);

}  // namespace bridge

AEGRIP_NAMESPACE_END
