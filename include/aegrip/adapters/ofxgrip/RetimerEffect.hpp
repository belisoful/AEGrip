// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RetimerEffect.hpp
	@brief The base of an effect that shows its input at another time.

	Introduced in AEGrip 0.1.0. The effect finds the time of the source in `sourceTime`. A time on a frame
	shows that frame without a render. The default render between two frames blends them.
	@discussion This differs from OfxGrip: Adobe's hosts have no Retimer context, so no host states a time and
	the effect is a filter. Its layer keeps its length.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class RetimerEffect : public ImageEffect {
public:
	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;
	/*! The regions of the source's two frames together. */
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot& snapshot) override;
	std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) override;
	Error render(RenderFrame& frame) final;

protected:
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	virtual void declare(ContextDescriptor& context) { (void)context; }
	/*! The time of the source the frame shows. The default is the frame's own time. */
	virtual Time sourceTime(const RenderSnapshot& snapshot) const;
	/*! Renders a time between two frames. `amount` is above 0 and below 1, unless a host renders an
	    identity. Where the source has one of the two frames, it stands for both. A frame that has no pixels
	    in the area to render is an unconnected image, which counts as transparent. */
	virtual Error blend(RenderFrame& frame, const InputImage& before, const InputImage& after, double amount);
};

AEGRIP_OFXGRIP_NAMESPACE_END
