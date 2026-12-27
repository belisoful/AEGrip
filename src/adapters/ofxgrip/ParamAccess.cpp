// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ParamAccess.hpp"

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

bool ParamAccess::has(std::string_view name) const
{
	return params_.exists(params_.handle(name));
}

Error ParamAccess::read(std::string_view name, std::optional<Time> time, Value& out) const
{
	return params_.read(params_.handle(name).id, time, out);
}

std::optional<int> ParamAccess::optionIndex(std::string_view name, std::string_view option) const
{
	const ParamDeclaration* declaration = params_.declaration(name);
	if (declaration == nullptr || declaration->type != ParamType::Choice) {
		return std::nullopt;
	}
	for (std::size_t i = 0; i < declaration->options.size(); ++i) {
		const ChoiceEntry& entry = declaration->options[i];
		if ((entry.value.empty() ? entry.label : entry.value) == option) {
			return static_cast<int>(i);
		}
	}
	return std::nullopt;
}

Error ParamAccess::control(std::string_view name, Control& out) const
{
	return params_.flags(params_.handle(name), out.secret, out.enabled);
}

Error ParamAccess::setControl(std::string_view name, const Control& control)
{
	return params_.setFlags(params_.handle(name), control.secret, control.enabled);
}

AEGRIP_OFXGRIP_NAMESPACE_END
