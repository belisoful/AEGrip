// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InputImage.hpp
	@brief The image a clip supplies to a render.

	Introduced in AEGrip 0.1.0. The adapter hands out premultiplied 32-bit float RGBA, as OpenFX's hosts
	mostly do. Adobe's frames are not premultiplied.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/core/Image.hpp>

#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! An input clip's image for one render. `connected` is false for a layer parameter set to None. */
struct InputImage {
	std::string clip;
	Time time{0};
	bool connected{false};
	ImageView view;
	GpuImage gpu;
	bool isGpu() const noexcept { return gpu.api != GpuApi::None; }
};

AEGRIP_OFXGRIP_NAMESPACE_END
