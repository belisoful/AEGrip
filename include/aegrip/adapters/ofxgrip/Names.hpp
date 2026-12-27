// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Names.hpp
	@brief The names of clips and parameters that OpenFX and the adapter fix.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/core/Types.hpp>

#include <string_view>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! The prefix of every parameter name the framework declares. An effect's own names do not use it. */
inline constexpr std::string_view kReservedNamePrefix = "aegrip_";

/*! The clips OpenFX names. Every context has `Output`. */
inline constexpr const char* kClipOutput = "Output";
/*! The input of a filter: the layer the effect is on. */
inline constexpr const char* kClipSource = "Source";
/*! The two inputs of a transition: the layer the effect is on, and a layer the user picks. */
inline constexpr const char* kClipSourceFrom = "SourceFrom";
inline constexpr const char* kClipSourceTo = "SourceTo";
inline constexpr const char* kClipBrush = "Brush";
/*! How far a transition has run, 0 to 1. In Adobe's hosts the user animates it. */
inline constexpr const char* kParamTransition = "Transition";
inline constexpr const char* kParamSourceTime = "SourceTime";

AEGRIP_OFXGRIP_NAMESPACE_END
