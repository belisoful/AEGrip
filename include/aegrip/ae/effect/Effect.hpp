// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Effect.hpp
	@brief The class an author derives an effect from.

	Introduced in AEGrip 0.1.0. One `Effect` exists for the whole process. The two functions that declare
	it may write its members, and they run before anything else. Every other function is `const`, so an
	effect cannot keep one instance's state where several renders would share it. The data of an applied
	effect arrives as an `Instance`.
*/
#pragma once

#include <aegrip/ae/effect/EffectDescriptor.hpp>
#include <aegrip/ae/effect/Instance.hpp>
#include <aegrip/ae/effect/ParamEdit.hpp>
#include <aegrip/ae/effect/Parameters.hpp>
#include <aegrip/ae/effect/PreRender.hpp>
#include <aegrip/ae/effect/RenderFrame.hpp>
#include <aegrip/ae/effect/RenderSnapshot.hpp>
#include <aegrip/core/Error.hpp>

#include <memory>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

/*! An effect. */
class Effect {
public:
	/*! The layer the default `preRender` requests: the one the effect is on. */
	static constexpr LayerRequest kInput{1};

	Effect() = default;
	virtual ~Effect() = default;
	Effect(const Effect&) = delete;
	Effect& operator=(const Effect&) = delete;

	/*! States what the effect is. Main thread, once. */
	virtual void setup(EffectDescriptor& descriptor) = 0;
	/*! Declares the parameters and keeps their handles. Main thread, once. */
	virtual void declareParams(ParamDeclarations& params) { (void)params; }

	/*! The effect was applied to a layer. Any thread. */
	virtual Error sequenceCreated(Instance& instance) const
	{
		(void)instance;
		return Error::none();
	}
	/*! The effect came back from a project, a copy, or a render thread's bytes. Any thread. */
	virtual Error sequenceRestored(Instance& instance) const
	{
		(void)instance;
		return Error::none();
	}
	/*! The user changed a parameter that notifies, or clicked a button. Main thread. */
	virtual Error paramChanged(ParamChange& change) const
	{
		(void)change;
		return Error::none();
	}
	/*! The host is about to show the parameters. The descriptor states `updatesParameterUI`. Main
	    thread. */
	virtual Error updateParamsUI(ParamAppearance& params, const Instance& instance) const
	{
		(void)params;
		(void)instance;
		return Error::none();
	}
	/*! Names the layers and the output of a render. Any thread, beside other renders. The default
	    requests the requested part of the input as `kInput`. */
	virtual Error preRender(PreRender& pre) const;
	/*! Writes the output. Any thread, beside other renders. The default copies `kInput`. */
	virtual Error render(const RenderFrame& frame) const;
};

/*! A checked effect: the object, its descriptor, and its parameters. Constant after it is made. */
class EffectDeclaration {
public:
	/*! Runs the two declaring functions and checks what they state. Null when `problems` is not empty
	    at the end. */
	static std::shared_ptr<const EffectDeclaration> make(std::unique_ptr<Effect> effect, std::vector<Error>& problems);

	const Effect& effect() const noexcept { return *effect_; }
	const EffectDescriptor& descriptor() const noexcept { return descriptor_; }
	const ParamTable& params() const noexcept { return params_; }

private:
	EffectDeclaration() = default;
	std::unique_ptr<Effect> effect_;
	EffectDescriptor descriptor_;
	ParamTable params_;
};

AEGRIP_NAMESPACE_END
