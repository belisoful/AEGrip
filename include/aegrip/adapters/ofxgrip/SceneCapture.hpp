// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SceneCapture.hpp
	@brief The component that gives an effect a camera and lights as parameters, and puts them into
	       every render snapshot.

	Introduced in AEGrip 0.1.0. The parameters have OfxGrip's names (`ae/features/SceneReading.hpp`), and
	every one animates. A light shows the controls its kind uses. A snapshot holds the scene at the render
	time, with the camera one frame before and after. `sceneFrom` reads it.

	@discussion This differs from OfxGrip: one checkbox, `sceneComposition`, has the camera and the lights of
	After Effects' composition take the parameters' place, and it is on at first.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/adapters/ofxgrip/RenderSnapshot.hpp>
#include <aegrip/adapters/ofxgrip/Visibility.hpp>
#include <aegrip/ae/features/SceneReading.hpp>
#include <aegrip/core/Scene.hpp>

#include <optional>
#include <string_view>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using aegrip::kMaximumSceneLightParameters;
using aegrip::sceneParameterKey;
using aegrip::SceneSnapshot;

/*! The scene in a render snapshot, or nothing when it holds none that reads. */
std::optional<SceneSnapshot> sceneFrom(const RenderSnapshot& snapshot);

/*! The component. */
class SceneCapture : public Component {
public:
	/*! The key of the encoded scene among the snapshot's extras. */
	static constexpr std::string_view kSnapshotKey = kSceneSnapshotKey;

	/*! Declares the camera and the lights, at most `kMaximumSceneLightParameters`. */
	explicit SceneCapture(unsigned lightCount);

	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override { return visibility_.created(effect); }
	void destroyed(ImageEffect& effect) noexcept override { visibility_.destroyed(effect); }
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override { return visibility_.changed(effect, change); }
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override;

private:
	unsigned lightCount_;
	Visibility visibility_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
