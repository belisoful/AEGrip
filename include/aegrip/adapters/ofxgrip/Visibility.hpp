// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Visibility.hpp
	@brief The feature that hides and disables parameters by rules over the values of others.

	Introduced in AEGrip 0.1.0. The rules use the language of `Rules.hpp`, and name parameters by
	their OpenFX names. A rule compares a choice with an option's value, or with its label when the
	option has none. Every rule runs on creation and on a sync. A change runs the rules that name the
	changed parameter.

	@code
	context.add<aegrip::ofxgrip::Visibility>(std::vector<aegrip::ofxgrip::VisibilityRule>{
		{"softness", "mode == 'Soft'", ""},
		{"amount", "", "!bypass"},
	});
	@endcode
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/core/Error.hpp>
#include <aegrip/core/Rules.hpp>
#include <aegrip/adapters/ofxgrip/Component.hpp>

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! When a parameter shows, and when it takes edits. An empty rule leaves that alone. */
struct VisibilityRule {
	std::string param;
	std::string visibleWhen;
	std::string enabledWhen;
};

class Visibility : public Component {
public:
	/*! After the features that load what they keep. */
	static constexpr int kPriority = -17;

	explicit Visibility(const std::vector<VisibilityRule>& rules);

	int priority() const noexcept override { return kPriority; }
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;

	/*! Runs every rule, and returns the first error. `WrongPhase` outside an instance's life. */
	Error applyAll();
	/*! Runs the rules that name a parameter. */
	Error applyDependents(std::string_view name);
	/*! The parameters with rules, in the order they were given. */
	const std::vector<std::string>& ruled() const noexcept { return ruled_; }
	/*! The rules that do not parse, by parameter. They are ignored. */
	const std::map<std::string, std::string>& parseFailures() const noexcept { return parseFailures_; }

private:
	struct Entry {
		Rule visible;
		Rule enabled;
	};
	Error apply(const std::string& name, const Entry& entry);

	std::vector<std::string> ruled_;
	std::map<std::string, Entry> entries_;
	std::map<std::string, std::set<std::string>, std::less<>> dependents_;
	std::map<std::string, std::string> parseFailures_;
	std::vector<std::string> warnings_;
	ImageEffect* effect_{nullptr};
};

AEGRIP_OFXGRIP_NAMESPACE_END
