// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Controls.hpp
	@brief The rows and the overlay of a manifest's effect as the native layer's controls.

	Introduced in AEGrip 0.1.0. Adobe reports no change for a value that a control writes. The author's
	change hooks therefore run from here, once for each gesture, when it ends.
*/
#pragma once

#include "Lowering.hpp"

#include <aegrip/adapters/fxgrip/Effect.hpp>
#include <aegrip/ae/ui/EffectControl.hpp>
#include <aegrip/core/NativeWindow.hpp>

#include <functional>
#include <memory>
#include <set>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! Runs the author's hooks for the parameters a gesture changed. */
using GestureEnd = std::function<Error(UiParameters& params, const std::set<ParameterId>& changed)>;
/*! Makes the author's overlay over the parameters of a panel, or null for an effect without one. */
using OverlayMaker = std::function<std::unique_ptr<OverlayControl>(OverlayParameters& values)>;

/*! Makes the author's view of a Custom parameter, or one without a content. */
using CustomViewMaker = std::function<CustomView(ParameterId id, const CustomValue& value)>;

/*! The size of a parameter's row, or an empty size for a parameter that the host shows itself. */
WindowSize rowSize(const ParameterSpec& spec) noexcept;
/*! The control of a parameter with a row size. */
std::unique_ptr<EffectControl> makeRow(UiParameters& params, const ParameterSpec& spec, const CustomViewMaker& custom, GestureEnd ended);
/*! The overlay, or null. Call it in an event. */
std::unique_ptr<EffectControl> makeOverlay(UiParameters& params, const LoweredManifest& lowered, const OverlayMaker& maker, GestureEnd ended);

AEGRIP_FXGRIP_NAMESPACE_END
