// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Actions.hpp
	@brief The arguments of the hooks of an effect.

	Introduced in AEGrip 0.1.0. Times count frames. Regions are in canonical coordinates: full-size
	square pixels, y up, from the layer's lower left corner. Pixel windows count from the same corner at
	the render's scale.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/core/Image.hpp>
#include <aegrip/core/Types.hpp>

#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! The arguments of a render. */
struct RenderArgs {
	Time time{0};
	Point2D renderScale{1, 1};
	RectI renderWindow;
	Field field{Field::None};
	bool draft{false};
	/*! Adobe does not tell whether a user waits for the frame, so this is false. */
	bool interactive{false};
	/*! The device of the frame's images. `None` is the CPU. */
	GpuApi gpu{GpuApi::None};
	void* gpuQueue{nullptr};  /*!< `id<MTLCommandQueue>`. */
};

/*! The arguments of the identity question. */
struct IsIdentityArgs {
	Time time{0};
	Point2D renderScale{1, 1};
	RectI renderWindow;
	Field field{Field::None};
};

/*! What changed. */
struct InstanceChangedArgs {
	bool isClip{false};
	std::string name;
	/*! `UserEdited` for a change by the user. `TimeChanged` for a value that differs at the next refresh
	    of the panel: a keyframed one at another time, or one that an undo brought back. Parameters are
	    not writable then. */
	ChangeReason reason{ChangeReason::UserEdited};
	Time time{0};
	Point2D renderScale{1, 1};
};

/*! The arguments of the region questions. */
struct RegionArgs {
	Time time{0};
	Point2D renderScale{1, 1};
	RectD regionOfInterest;  /*!< Filled for regions of interest only. */
};

/*! The name of the double parameter OpenFX requires in a context, or null: `Transition` in a transition
    and `SourceTime` in a retimer. */
const char* requiredParameterName(EffectKind context) noexcept;

AEGRIP_OFXGRIP_NAMESPACE_END
