// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SoftwareRender.hpp
	@brief Premiere Pro's software path: one render command with whole frames.

	Premiere Pro has no pre-render. The effect's `preRender` and `render` therefore run one after the
	other in the same command, and the host's frame is always the requested part. The output has the
	size of the frame (Q-PPRO-015). The host keeps no key of a frame that an effect can add to, so
	`PreRender::dependsOn` changes nothing here.

	In a native pixel format the host renders an interlaced frame as two worlds of half the height. The
	effect then sees a layer of half the height and a `downsample` whose y is half as large.
*/
#pragma once

#include "RenderCall.hpp"

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! States the pixel formats an effect takes, the best one first. The host's own format for a plug-in
    that states none, 8-bit ARGB, stays possible. */
void registerPixelFormats(const PF_InData& in, const EffectDescriptor& effect);
/*! Renders a frame. `params` and `output` are the arguments of the command. */
Error softwareRender(const RenderCall& call, PF_ParamDef** params, PF_LayerDef* output);

}  // namespace bridge

AEGRIP_NAMESPACE_END
