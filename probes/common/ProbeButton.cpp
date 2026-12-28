// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ProbeButton.hpp"

#include <map>
#include <utility>

namespace probe {

using aegrip::ButtonParam;
using aegrip::ParamBuilder;
using aegrip::ParamDeclarations;
using aegrip::ParameterId;

namespace {

struct Declared {
	std::string label;
	bool plain{false};
};

/*! The buttons of the probe by their IDs. The host keeps the label's address, so they stay for good. */
std::map<A_long, Declared>& declaredButtons()
{
	static std::map<A_long, Declared>& buttons = *new std::map<A_long, Declared>;
	return buttons;
}

ParamBuilder<ButtonParam> declare(ParamDeclarations& params, ParameterId id, std::string name, std::string label, bool plain)
{
	declaredButtons()[static_cast<A_long>(id)] = {label, plain};
	ParamBuilder<ButtonParam> builder = params.button(id, std::move(name));
	builder.label(std::move(label));
	return builder;
}

}  // namespace

ParamBuilder<ButtonParam> button(ParamDeclarations& params, ParameterId id, std::string name, std::string label)
{
	return declare(params, id, std::move(name), std::move(label), false);
}

ParamBuilder<ButtonParam> plainButton(ParamDeclarations& params, ParameterId id, std::string name, std::string label)
{
	return declare(params, id, std::move(name), std::move(label), true);
}

bool replacePlaceholder(PF_ParamDef& def)
{
	const auto found = declaredButtons().find(def.uu.id);
	if (def.param_type != PF_Param_NO_DATA || found == declaredButtons().end()) {
		return false;
	}
	def.ui_flags = PF_PUI_NONE;
	def.flags = PF_ParamFlag_SUPERVISE | PF_ParamFlag_CANNOT_TIME_VARY;
	if (found->second.plain) {
		def.param_type = PF_Param_BUTTON;
		def.u.button_d.u.PF_DEF_NAMESPTR = found->second.label.c_str();
	} else {
		def.param_type = PF_Param_CHECKBOX;
		def.u.bd.u.PF_DEF_NAMEPTR = found->second.label.c_str();
	}
	return true;
}

}  // namespace probe
