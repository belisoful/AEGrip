// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeRegistration.cpp
	@brief Effects that load in another way than AEGrip's do, one for each build of this file.

	Each one copies its layer. `PROBE_VARIANT` is the number of the build.
*/
#include "../common/ProbeModule.hpp"

#if PROBE_VARIANT == 1
#define PROBE_NAME "Names"
#define PROBE_OPTIONS .registeredName = "AEGrip Probe Registered"
#elif PROBE_VARIANT == 2
#define PROBE_NAME "Refusal"
#define PROBE_OPTIONS .registrationResult = PF_Err_INTERNAL_STRUCT_DAMAGED
#elif PROBE_VARIANT == 3
#define PROBE_NAME "Flags"
#define PROBE_OPTIONS .undeclaredFlags = PF_OutFlag_NON_PARAM_VARY
#elif PROBE_VARIANT == 4
#define PROBE_NAME "FlatPlace"
#define PROBE_OPTIONS .leavesFlatPlace = true
#endif

using namespace aegrip;

namespace {

class ProbeRegistration final : public Effect {
	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe " PROBE_NAME;
		effect.matchName = "BELI AEGrip Probe " PROBE_NAME;
		effect.category = "AEGrip Probes";
		effect.version = {0, 1, 0};
		effect.about = "Loads in another way than an effect of AEGrip does.";
		effect.optionsDialog = true;
	}
};

}  // namespace

AEGRIP_PROBE(ProbeRegistration, {.name = PROBE_NAME, PROBE_OPTIONS})
