// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SmartRender.hpp
	@brief After Effects' two render commands, and its GPU devices.
*/
#pragma once

#include "Host.hpp"
#include "RenderCall.hpp"

#include <aegrip/ae/effect/Effect.hpp>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

Error smartPreRender(const RenderCall& call, PF_PreRenderExtra& extra);
Error smartRender(const RenderCall& call, PF_SmartRenderExtra& extra);
/*! Accepts a device by its flag, and keeps a `GpuDevice` in the host's `gpu_data` until its setdown. A device AEGrip or the effect does not serve is left out, and the
    host renders its frames on the CPU. */
Error setUpGpuDevice(const RenderCall& call, PF_GPUDeviceSetupExtra& extra);
void tearDownGpuDevice(PF_GPUDeviceSetdownExtra& extra) noexcept;

}  // namespace bridge

AEGRIP_NAMESPACE_END
