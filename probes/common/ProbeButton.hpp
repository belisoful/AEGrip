// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeButton.hpp
	@brief Buttons that a person can click in Premiere Pro too.

	AEGrip gives Premiere Pro a hidden placeholder for a button (Q-PPRO-013). A probe needs the click there, so
	a checkbox takes the place. Each change of it counts as a click.
*/
#pragma once

#include <aegrip/ae/effect/Parameters.hpp>
#include <aegrip/raw/EntryArguments.hpp>

#include <string>

namespace probe {

aegrip::ParamBuilder<aegrip::ButtonParam> button(aegrip::ParamDeclarations& params, aegrip::ParameterId id, std::string name, std::string label);

/*! A button that Premiere Pro is asked to take as it is. Declare it last, so a refusal moves no other parameter. */
aegrip::ParamBuilder<aegrip::ButtonParam> plainButton(aegrip::ParamDeclarations& params, aegrip::ParameterId id, std::string name, std::string label);

/*! Turns the placeholder of a button into its checkbox or plain button. Returns whether it did. */
bool replacePlaceholder(PF_ParamDef& def);

}  // namespace probe
