// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  FilterEffect.hpp
	@brief The base of an effect with one input.

	Introduced in AEGrip 0.1.0. The effect runs in the Filter and the General context, with `Source`
	in both. A frame without a source image is transparent, and `filter` does not run for it.

	@code
	class Invert final : public aegrip::ofxgrip::FilterEffect {
	protected:
		void configure(aegrip::ofxgrip::EffectDescriptor& effect) override { effect.label = "Invert"; }
		void declare(aegrip::ofxgrip::ContextDescriptor& context) override { context.add<aegrip::ofxgrip::MaskMix>(); }
		aegrip::ofxgrip::Error filter(aegrip::ofxgrip::RenderFrame& frame, const aegrip::ofxgrip::InputImage& source) override;
	};
	@endcode
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class FilterEffect : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;
	Error render(RenderFrame& frame) final;

protected:
	/*! For a base class between this one and an effect. Each runs before the effect's own hook. */
	virtual void prepare(EffectDescriptor& effect) { (void)effect; }
	virtual void prepareContext(ContextDescriptor& context) { (void)context; }
	/*! Runs last, and narrows what the effect declared to what the machine can do. */
	virtual void conclude(EffectDescriptor& effect) { (void)effect; }
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	/*! Declares the parameters, the blocks, and further clips. */
	virtual void declare(ContextDescriptor& context) = 0;
	/*! Renders the output from a source that has an image. */
	virtual Error filter(RenderFrame& frame, const InputImage& source) = 0;
};

AEGRIP_OFXGRIP_NAMESPACE_END
