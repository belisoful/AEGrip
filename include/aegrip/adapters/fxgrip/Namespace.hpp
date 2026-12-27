// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Namespace.hpp
	@brief The namespace of the FxGrip adapter, `aegrip::fxgrip`.

	Introduced in AEGrip 0.1.0. The adapter declares and observes an effect the way FxGrip does. The
	names of the native layer and of the tools are visible in it.
*/
#pragma once

#include <aegrip/core/Types.hpp>

/*! Opens and closes `aegrip::fxgrip`. */
#define AEGRIP_FXGRIP_NAMESPACE_BEGIN AEGRIP_NAMESPACE_BEGIN namespace fxgrip {
#define AEGRIP_FXGRIP_NAMESPACE_END } AEGRIP_NAMESPACE_END
