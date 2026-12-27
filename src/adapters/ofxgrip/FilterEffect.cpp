// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/FilterEffect.hpp>

#include <aegrip/adapters/ofxgrip/KernelBackends.hpp>
#include <aegrip/adapters/ofxgrip/RenderStage.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

void FilterEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	effect.contexts = {EffectKind::Filter, EffectKind::General};
	prepare(effect);
	configure(effect);
	conclude(effect);
}

void FilterEffect::describeInContext(ContextDescriptor& context)
{
	if (context.context() == EffectKind::General) {
		context.addClip(kClipSource);
	}
	prepareContext(context);
	declare(context);
}

Error FilterEffect::render(RenderFrame& frame)
{
	const InputImage* source = frame.input(kClipSource);
	return source != nullptr && source->connected ? filter(frame, *source) : clearOutput(frame);
}

AEGRIP_OFXGRIP_NAMESPACE_END
