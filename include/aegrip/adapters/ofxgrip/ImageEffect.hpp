// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ImageEffect.hpp
	@brief The base class of an effect in OfxGrip's model.

	Introduced in AEGrip 0.1.0. A subclass describes itself, renders, and overrides the hooks of
	the actions it answers. Each hook is one OpenFX action, and its default is OpenFX's default.

	@discussion The adapter makes an object for each applied effect, and short-lived ones to describe the
	effect. Adobe has no such object, so its life differs from an OpenFX instance's:
	- It is made at the first command that can read parameters, not when the effect is applied.
	- A duplicated effect shares it with its source until the user changes one of them.
	- Several commands use it at once: renders on their threads, and the panel on the main one.
	- An idle object can end early, and the next command makes another one. What has to last goes into
	  `host().state()` or a parameter.

	@code
	class Gain final : public aegrip::ofxgrip::ImageEffect {
	public:
		void describe(aegrip::ofxgrip::EffectDescriptor& effect) override { effect.label = "Gain"; effect.grouping = "Examples"; }
		void describeInContext(aegrip::ofxgrip::ContextDescriptor& context) override
		{
			gain_ = context.params().addDouble("gain").label("Gain").defaultValue(1).range(0, 8);
		}
		aegrip::ofxgrip::Error render(aegrip::ofxgrip::RenderFrame& frame) override;

	private:
		aegrip::ofxgrip::DoubleParam gain_;
	};
	@endcode
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/core/Error.hpp>
#include <aegrip/core/Overlay.hpp>
#include <aegrip/adapters/ofxgrip/RenderSnapshot.hpp>
#include <aegrip/adapters/ofxgrip/Actions.hpp>
#include <aegrip/adapters/ofxgrip/Answers.hpp>
#include <aegrip/adapters/ofxgrip/ClipInstance.hpp>
#include <aegrip/adapters/ofxgrip/CoreNames.hpp>
#include <aegrip/adapters/ofxgrip/EffectDescriptor.hpp>
#include <aegrip/adapters/ofxgrip/HostInstance.hpp>
#include <aegrip/adapters/ofxgrip/ParamSet.hpp>
#include <aegrip/adapters/ofxgrip/RenderFrame.hpp>

#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class ImageEffect {
public:
	ImageEffect();
	virtual ~ImageEffect();
	ImageEffect(const ImageEffect&) = delete;
	ImageEffect& operator=(const ImageEffect&) = delete;

	virtual void describe(EffectDescriptor& effect) = 0;
	/*! Declares the parameters, the clips, and the components of one context.
	    @discussion It also runs on each new instance, before `created`, to fill the handles the
	    subclass keeps. The instance fails to create when the two declarations differ, so the hook
	    depends on nothing but `context`. */
	virtual void describeInContext(ContextDescriptor& context) = 0;

	/*! Renders `frame.output` over `frame.args.renderWindow`. Several threads may run it at once
	    on one instance, so it reads the frame and changes no member.
	    @discussion An effect that changes members in `render` declares it in
	    `EffectDescriptor::threadSafety`. `InstanceSafe` gives each instance one render at a time, and
	    `Unsafe` gives the plug-in one render at a time. The framework holds a lock for the whole
	    render, so this is true on every host. The hooks of other actions may run during the render,
	    and `lockMembers` keeps them apart. */
	virtual Error render(RenderFrame& frame) = 0;

	/*! Runs once the object has its parameters and clips. Parameters are readable. Adobe accepts no write
	    here, so a write gives `WrongPhase`. */
	virtual Error created() { return Error::none(); }
	/*! What the log is told about a creation that succeeded. The object stays whatever it says. */
	virtual Error creationStatus() const { return Error::none(); }
	/*! Runs before the instance ends. Parameter writes are not allowed. */
	virtual void destroyed() noexcept {}
	virtual Error changesBegan() { return Error::none(); }
	/*! A parameter or a clip changed. A parameter name is one the effect declared. */
	virtual Error changed(const InstanceChangedArgs& change) { (void)change; return Error::none(); }
	virtual Error changesEnded() { return Error::none(); }

	/*! Puts the parameters into a snapshot. The default puts in every value and curve. */
	virtual void readParameters(RenderSnapshotBuilder& builder, Time time) { params().readInto(builder, time); }
	/*! Adds to the snapshot a render reads. Runs on render threads. */
	virtual void buildSnapshot(RenderSnapshotBuilder& builder) { (void)builder; }
	virtual std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) { (void)args; (void)snapshot; return std::nullopt; }
	virtual std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) { (void)args; (void)snapshot; return std::nullopt; }
	/*! A host asks only an effect or a clip with temporal access. A retimer without an answer
	    needs the frames on both sides of its source time. */
	virtual std::optional<ClipFrames> framesNeeded(Time time, const RenderSnapshot& snapshot) { (void)time; (void)snapshot; return std::nullopt; }
	virtual std::optional<Identical> identity(const IsIdentityArgs& args, const RenderSnapshot& snapshot) { (void)args; (void)snapshot; return std::nullopt; }
	/*! The text of a custom parameter between two keyframes, at `amount` from 0 to 1. The default
	    blends numbers, colors, and dictionaries (`interpolateCustomText`). Runs on any thread. */
	virtual std::string interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time);
	/*! The overlay of an effect that declares one. */
	virtual std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters) { (void)parameters; return nullptr; }

	/*! The instance. Each call throws `WrongPhase` in an object that only describes, and so does
	    a call in a constructor. */
	HostInstance& host() const;
	ParamSet& params() const;
	EffectKind context() const;
	/*! An input clip, or the output under `kClipOutput`. */
	ClipInstance clip(std::string_view name) const;
	ClipInstance clip(const ClipHandle& handle) const { return clip(handle.name); }
	/*! The input clips of the context, in the order they were declared. */
	const std::deque<ClipDeclaration>& clips() const;
	/*! The bundle's path, for its resources. */
	const std::string& bundlePath() const;
	/*! Waits for a render that changes members to end, and keeps the next one waiting while the
	    result lives.
	    @discussion A hook that reads or changes the same members as `render` takes the lock first. The
	    region, identity, frames-needed, sequence, and change hooks may run during a render. In a
	    `FullySafe` effect `render` does not hold the lock, and may take it itself around a member.
	    Take it for a short time, and make no host call with it that can wait for a render. Not on the
	    bands of `forEachBand`: the thread that called `forEachBand` holds it.

	    @code
	    aegrip::ofxgrip::Error changed(const aegrip::ofxgrip::InstanceChangedArgs& change) override
	    {
	        const auto lock = lockMembers();
	        table_.clear();
	        return aegrip::ofxgrip::Error::none();
	    }
	    @endcode */
	[[nodiscard]] EffectLock::Hold lockMembers() const { return host().effectLock().hold(); }
	/*! What a render at `time` reads. */
	RenderSnapshot snapshotAt(const RenderMoment& moment);
	/*! The same for a frame the caller describes. */
	RenderSnapshot snapshotFor(RenderInfo info);
	/*! Whether a component changes the image `render` makes. */
	bool componentsChangeRender(const RenderSnapshot& snapshot);
	/*! Has the components write what they keep, and saves the state. The framework does it after a
	    creation, a change, and an overlay gesture. */
	Error flush();

private:
	friend class InstanceActions;
	struct Instance;
	Instance& instance() const;
	std::unique_ptr<Instance> instance_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
