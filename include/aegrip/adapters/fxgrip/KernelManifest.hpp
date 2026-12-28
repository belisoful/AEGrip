// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelManifest.hpp
	@brief The lowering of a kernel to an effect manifest: its metadata records as parameters, and
	       its catalog's paths as capabilities.

	The kernel tools (`KernelMetadata.hpp`, `KernelCatalog.hpp`) know no manifest. Introduced in
	AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Namespace.hpp>
#include <aegrip/core/Error.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/KernelMetadata.hpp>
#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/core/Types.hpp>

#include <string_view>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The meta names the manifest reader stores a record's binding keys under on a `ParameterSpec`. */
inline constexpr std::string_view kKernelMetaConstant = "kernelConstant";
inline constexpr std::string_view kKernelMetaPixelUnits = "kernelPixelUnits";
inline constexpr std::string_view kKernelMetaContinuousConstant = "kernelContinuousConstant";
/*! Set on a record whose key the scanner derived from its label, so it binds no global. */
inline constexpr std::string_view kKernelMetaDerivedKey = "kernelDerivedKey";

/*! Lowers the records of a metadata block to manifest parameters, groups nested. A record that
    breaks the manifest's vocabulary → `ErrorCode::InvalidManifest`. */
Error kernelParameterSpecs(const std::vector<KernelParameter>& records, std::vector<ParameterSpec>& out);

/*! The capabilities an effect declares: `base` with each GPU flag kept only where the kernels
    resolve, and `cpuRender` kept only where they have a CPU build. `apis` is
    `KernelCatalog::resolvedApis`. */
Capabilities kernelCapabilities(const Capabilities& base, const std::vector<GpuApi>& apis);

AEGRIP_FXGRIP_NAMESPACE_END
