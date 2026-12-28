// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneParameters.hpp
	@brief The manifest records of the camera and the lights of a 3D effect, and the scene they make.

	Introduced in AEGrip 0.1.0. FxGrip reads the camera and the lights of Motion and Final Cut Pro. After
	Effects gives its composition's, and Premiere Pro has none, so the effect has them as parameters too
	(`ae/features/SceneReading.hpp`). Every render snapshot of a manifest with the property `scene` holds the
	scene.

	@discussion These points differ from OfxGrip's manifest-based effects:

	- A place is three parameters, as in `cameraPositionX`. After Effects' own 3D point is a place on the
	  layer in pixels.
	- One checkbox, `sceneComposition`, has the composition's camera and lights take the parameters' place.
*/
#pragma once

#include <aegrip/adapters/fxgrip/HostServices.hpp>
#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/adapters/fxgrip/RenderSnapshot.hpp>
#include <aegrip/ae/features/SceneReading.hpp>

#include <optional>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

using aegrip::captureScene;
using aegrip::SceneSnapshot;

/*! The number of parameter IDs `addSceneParameters` uses. */
constexpr ParameterId sceneParameterCount(unsigned lightCount) noexcept
{
	return 12 + 12 * static_cast<ParameterId>(lightCount);
}

/*! Appends the checkbox, the camera group, and the light groups, at most `kMaximumSceneLightParameters`,
    with consecutive IDs from `firstId`, and sets the property `scene`. Returns the first ID after them. */
ParameterId addSceneParameters(EffectManifest& manifest, ParameterId firstId, unsigned lightCount);

/*! Reads the scene at a time from the parameters alone. */
Error captureScene(ParameterService& parameters, Time time, double frameRate, SceneSnapshot& out);

/*! The scene in a render snapshot, or nothing when it holds none that reads. */
std::optional<SceneSnapshot> sceneFrom(const RenderSnapshot& snapshot);

AEGRIP_FXGRIP_NAMESPACE_END
