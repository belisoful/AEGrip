// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect of a test's own features, and a panel that shows it.
#pragma once

#include "../ae/Sample.hpp"

#include <gtest/gtest.h>

namespace sample {

struct Plain : Effect {
	std::function<void(EffectDescriptor&)> describe;
	std::function<void(ParamDeclarations&)> declareAll;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Plain";
		descriptor.matchName = "com.example.plain";
		descriptor.category = "Samples";
		describe(descriptor);
	}
	void declareParams(ParamDeclarations& params) override
	{
		if (declareAll) {
			declareAll(params);
		}
	}
};

inline std::shared_ptr<const EffectDeclaration> plain(std::function<void(EffectDescriptor&)> describe, std::function<void(ParamDeclarations&)> declareAll = {})
{
	auto effect = std::make_unique<Plain>();
	effect->describe = std::move(describe);
	effect->declareAll = std::move(declareAll);
	std::vector<Error> problems;
	auto declaration = EffectDeclaration::make(std::move(effect), problems);
	for (const Error& error : problems) {
		ADD_FAILURE() << error.describe();
	}
	return declaration;
}

/*! A host that also remembers what is hidden, disabled, and written. */
class PanelHost final : public TableHost {
public:
	using TableHost::TableHost;
	Error setHidden(const ParamSpec& spec, int, bool hidden) override
	{
		hiddenStates[spec.id] = hidden;
		return Error::none();
	}
	Error setEnabled(const ParamSpec& spec, int, bool enabled) override
	{
		enabledStates[spec.id] = enabled;
		return Error::none();
	}
	std::map<ParameterId, bool> hiddenStates;
	std::map<ParameterId, bool> enabledStates;
};

inline Error change(const EffectDeclaration& effect, ParamHost& host, ParameterId id, Instance& instance)
{
	ParamChange edit(id, instance, effect.params(), host);
	return effect.paramChanged(edit);
}

inline Error change(const EffectDeclaration& effect, ParamHost& host, ParameterId id)
{
	Instance instance = Instance::create(nullptr);
	return change(effect, host, id, instance);
}

/*! Picks a row of a menu by its key. */
inline Error pick(const EffectDeclaration& effect, TableHost& host, ParameterId menu, const char* key, Instance& instance)
{
	host.values[menu] = {Value(effect.params().find(menu)->entryIndex(key)), nullptr};
	return change(effect, host, menu, instance);
}

inline void refresh(const EffectDeclaration& effect, ParamHost& host, const Instance& instance)
{
	ParamAppearance appearance(effect.params(), host);
	ASSERT_FALSE(effect.updateParamsUI(appearance, instance));
}

}  // namespace sample
