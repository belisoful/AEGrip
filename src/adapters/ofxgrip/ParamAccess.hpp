// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamAccess.hpp
	@brief The parameters by name, for the components.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/ParamSet.hpp>

#include <optional>
#include <string_view>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class ParamAccess {
public:
	struct Control {
		bool secret{false};
		bool enabled{true};
		bool operator==(const Control&) const = default;
	};

	explicit ParamAccess(ParamSet& params) : params_(params) {}

	bool has(std::string_view name) const;
	Error read(std::string_view name, std::optional<Time> time, Value& out) const;
	/*! The index of a choice's option, or nothing for another parameter or an unknown option. An option is
	    named by its value, or by its label when it has none. */
	std::optional<int> optionIndex(std::string_view name, std::string_view option) const;
	Error control(std::string_view name, Control& out) const;
	Error setControl(std::string_view name, const Control& control);

private:
	ParamSet& params_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
