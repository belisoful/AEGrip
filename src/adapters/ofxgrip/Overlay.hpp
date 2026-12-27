// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Overlay.hpp
	@brief An effect object's overlay as the native layer's control.

	Introduced in AEGrip 0.1.0. The parts read and write declared values: canonical coordinates, y up, and
	degrees that turn counterclockwise.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>
#include <aegrip/ae/ui/EffectControl.hpp>

#include <functional>
#include <memory>
#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! Gives the object of an applied effect, in the call of the thread. */
using ObjectSource = std::function<std::shared_ptr<ImageEffect>(const std::string& id)>;

/*! The overlay, or null for an effect that draws none. Call it in an event. */
std::unique_ptr<EffectControl> makeOverlay(UiParameters& params, ObjectSource objects);

AEGRIP_OFXGRIP_NAMESPACE_END
