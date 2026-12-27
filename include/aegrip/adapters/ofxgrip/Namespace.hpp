// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Namespace.hpp
	@brief The namespace of the OfxGrip adapter, `aegrip::ofxgrip`.

	Introduced in AEGrip 0.1.0. The adapter describes and renders an effect the way OfxGrip does.
	`CoreNames.hpp` brings the names of the tools into it.
*/
#pragma once

#include <aegrip/core/Types.hpp>

/*! Opens and closes `aegrip::ofxgrip`. */
#define AEGRIP_OFXGRIP_NAMESPACE_BEGIN AEGRIP_NAMESPACE_BEGIN namespace ofxgrip {
#define AEGRIP_OFXGRIP_NAMESPACE_END } AEGRIP_NAMESPACE_END
