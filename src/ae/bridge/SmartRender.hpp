// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SmartRender.hpp
	@brief After Effects' two render commands, and its GPU devices.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/Effect.hpp>
#include <aegrip/ae/host/HostProfile.hpp>

#include <atomic>
#include <functional>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! What a render command works with. */
struct RenderCall {
	const EffectDeclaration& declaration;
	const HostProfile& profile;
	PF_InData& in;
	PF_OutData& out;
};

/*! A GPU the host renders on, kept in the host's `gpu_data` from its setup to its setdown. */
struct GpuDevice {
	GpuApi api{GpuApi::None};
	void* device{nullptr};
	void* queue{nullptr};
};

Error smartPreRender(const RenderCall& call, PF_PreRenderExtra& extra);
Error smartRender(const RenderCall& call, PF_SmartRenderExtra& extra);
/*! Accepts a device by its flag. A device AEGrip or the effect does not serve is left out, and the
    host renders its frames on the CPU. */
Error setUpGpuDevice(const RenderCall& call, PF_GPUDeviceSetupExtra& extra);
void tearDownGpuDevice(PF_GPUDeviceSetdownExtra& extra) noexcept;

/*! The host's threads and its abort check, for one render.

	Adobe allows the abort call on one thread at a time: the render's own, and while the host's threads
	run, the one with index 0. The other threads read the last answer. */
class HostThreads final : public ThreadingService {
public:
	explicit HostThreads(const PF_InData& in) noexcept;
	~HostThreads() override;
	HostThreads(const HostThreads&) = delete;
	HostThreads& operator=(const HostThreads&) = delete;

	unsigned cpuCount() override;
	Error parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work) override;
	bool isSpawnedThread() override;
	bool aborted();

private:
	const PF_InData& in_;
	Suite<PF_Iterate8Suite2> iterate_;
	std::atomic<bool> aborted_{false};
	/*! What this thread was allowed to ask before, for a render inside a render. */
	const HostThreads* outer_;
};

}  // namespace bridge

AEGRIP_NAMESPACE_END
