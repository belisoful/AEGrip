// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PremierePanel.hpp
	@brief Controls and overlays in Premiere Pro, where AEGrip draws none (Q-PPRO-005, Q-PPRO-006).

	The probe asks for them with Adobe's functions alone, so a live run shows whether Premiere Pro draws one.
*/
#pragma once

#include <aegrip/raw/Adobe.hpp>

namespace probe {

/*! Makes the effect draw the control of an arbitrary parameter and of a color. Returns whether it does. */
bool giveControl(PF_ParamDef& def) noexcept;
/*! Asks for the events of the Effect Controls panel and of the monitors. */
void registerPremierePanel(const PF_InData& in) noexcept;
/*! Draws four squares, red, green, blue, and white from the left, at a draw event. */
void drawPremierePanel(const PF_InData& in, PF_EventExtra& extra) noexcept;

}  // namespace probe
