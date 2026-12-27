// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/effect/Effect.hpp>

#include <algorithm>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

Error Effect::preRender(PreRender& pre) const
{
	pre.request(kInput, pre.requested());
	pre.resultFrom(kInput);
	return Error::none();
}

Error Effect::render(const RenderFrame& frame) const
{
	return frame.copy(kInput);
}

std::shared_ptr<const EffectDeclaration> EffectDeclaration::make(std::unique_ptr<Effect> effect, std::vector<Error>& problems)
{
	std::shared_ptr<EffectDeclaration> declaration(new EffectDeclaration);
	declaration->effect_ = std::move(effect);
	declaration->effect_->setup(declaration->descriptor_);
	ParamDeclarations params;
	declaration->effect_->declareParams(params);

	problems = checkDescriptor(declaration->descriptor_);
	declaration->params_ = ParamTable::build(std::move(params), problems);
	return problems.empty() ? declaration : nullptr;
}

EffectFlags EffectDeclaration::flags() const noexcept
{
	EffectFacts facts;
	facts.hasCollapsedTopic = std::any_of(params_.specs().begin(), params_.specs().end(), [](const ParamSpec& spec) { return spec.collapsed; });
	facts.hasCustomControl = std::any_of(params_.specs().begin(), params_.specs().end(), [](const ParamSpec& spec) { return spec.hasControl(); });
	return deriveFlags(descriptor_, facts);
}

AEGRIP_NAMESPACE_END
