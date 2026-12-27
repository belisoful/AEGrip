// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FrameKernel.hpp
	@brief A Slang kernel that renders a frame, on the CPU or on the GPU the host rendered it on.

	Introduced in AEGrip 0.1.0. An effect keeps a `FrameKernel` as a member and calls `run` in
	`Effect::render`. The same call serves every render path.
*/
#pragma once

#include <aegrip/ae/effect/RenderFrame.hpp>
#include <aegrip/core/Error.hpp>
#include <aegrip/core/KernelMetadata.hpp>
#include <aegrip/core/Value.hpp>
#include <aegrip/gpu/KernelBuilds.hpp>
#include <aegrip/gpu/KernelCpu.hpp>

#include <initializer_list>
#include <string_view>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

/*! A kernel with its builds. Constant after it is made, and safe on several threads at once. */
class FrameKernel {
public:
	/*! A value by the key of the kernel's metadata. */
	using Input = std::pair<std::string_view, Value>;

	/*! Takes a kernel that `aegrip_add_kernels` embedded: `FrameKernel(AEGRIP_KERNEL(Name))`. */
	explicit FrameKernel(const EmbeddedKernel& kernel);

	/*! Whether the kernel has a build for an API. `None` is the CPU. */
	bool runsOn(GpuApi api) const noexcept { return builds_.find(api) != nullptr; }

	/*! Computes the frame's area.

		@param inputs A value for each uniform and constant that the kernel binds to a key. A key in
		              `pixelUnits` takes a length at full resolution, or a point as the frame's
		              parameters give it. The kernel gets both in the frame's pixels, with y up.
		@param sources The layers for the kernel's textures, in order.

		A wrong or missing key is a mistake in the effect's code and throws. */
	Error run(const RenderFrame& frame, std::initializer_list<Input> inputs, std::initializer_list<LayerRequest> sources = {LayerRequest{1}}) const;

private:
	KernelBuilds builds_;
	KernelMetadata metadata_;
};

AEGRIP_NAMESPACE_END
