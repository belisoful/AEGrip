// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelBackends.hpp
	@brief Registers the GPU kernel backends of this build with the kernel engine.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/core/Types.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! The first call registers the backends this build links. It comes before the first render, from an
    effect's description or its load action. */
void registerKernelBackends();

AEGRIP_OFXGRIP_NAMESPACE_END
