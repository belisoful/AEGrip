// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/KernelBackends.hpp>

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalKernelBackend.hpp>
#endif

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

void registerKernelBackends()
{
#if defined(AEGRIP_HAS_METAL)
	MetalKernelBackend::registerWithEngine();
#endif
}

AEGRIP_OFXGRIP_NAMESPACE_END
