// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Controls.hpp
	@brief The rows of string and parametric parameters in the Effect Controls panel.

	Introduced in AEGrip 0.1.0. An OpenFX host draws these two itself, and Adobe has no parameter for either.
*/
#pragma once

#include "Lowering.hpp"

#include <aegrip/ae/ui/EffectControl.hpp>
#include <aegrip/core/NativeWindow.hpp>

#include <functional>
#include <memory>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! Runs the effect's hooks for the value a row stored. */
using RowEdited = std::function<Error(UiParameters& params, const LoweredParam& param)>;

/*! The size of a parameter's row, or an empty size for a parameter that needs none. */
WindowSize rowSize(const ParamDeclaration& declared) noexcept;
/*! The control of a parameter with a row size.
    @discussion The curve editor holds a curve's values from 0 to 1. An edit brings values outside that
    range to its ends. */
std::unique_ptr<EffectControl> makeRow(UiParameters& params, const LoweredParam& param, RowEdited edited);

AEGRIP_OFXGRIP_NAMESPACE_END
