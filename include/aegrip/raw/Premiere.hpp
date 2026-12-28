// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Premiere.hpp
	@brief Premiere Pro's headers, in the order they need.

	Introduced in AEGrip 0.1.0. The After Effects SDK holds the suites of Premiere Pro's software path.
	`AEGRIP_HAS_PPRO_SDK` states that the build also has the Premiere Pro C++ SDK, which the GPU filter
	and the shared sequence data need.
*/
#pragma once

#include <aegrip/raw/Adobe.hpp>

// PrSDKAESupport.h declares some types again unless this header comes first.
#if defined(AEGRIP_HAS_PPRO_SDK)
#include <PrSDKTypes.h>
#endif
#include <PrSDKAESupport.h>

#if defined(AEGRIP_HAS_PPRO_SDK)
#include <PrSDKGPUDeviceSuite.h>
#include <PrSDKGPUFilter.h>
#include <PrSDKMemoryManagerSuite.h>
#include <PrSDKOpaqueEffectDataSuite.h>
#include <PrSDKPPixSuite.h>
#include <PrSDKStringSuite.h>
#include <PrSDKTimeSuite.h>
#include <PrSDKVideoSegmentProperties.h>
#include <PrSDKVideoSegmentSuite.h>
#endif
