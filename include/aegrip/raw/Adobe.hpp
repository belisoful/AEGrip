// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Adobe.hpp
	@brief Adobe's After Effects SDK headers, in the order they need.

	Introduced in AEGrip 0.1.0. It needs the SDK, whose folder the build takes as `AEGRIP_AE_SDK`. AEGrip's
	other public headers do not include it.
*/
#pragma once

#include <AEConfig.h>

#include <AE_Effect.h>
#include <AE_EffectCB.h>
#include <AE_EffectCBSuites.h>
#include <AE_EffectGPUSuites.h>
#include <AE_EffectPixelFormat.h>
#include <AE_EffectSuites.h>
#include <AE_EffectUI.h>
#include <AE_GeneralPlug.h>
#include <AE_PluginData.h>
#include <SPBasic.h>
#include <adobesdk/DrawbotSuite.h>
