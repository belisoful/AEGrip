// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpaceImageEffect.hpp
	@brief The base of a 3D effect: a camera and lights as parameters, the source as a plane, and
	       particles.

	Introduced in AEGrip 0.1.0. A frame without a source still has its particles. The scene kernel draws the
	frame on the CPU and on its GPU. An effect with an engine of its own, such as the one `makeSceneKitEngine`
	makes, draws CPU frames. An emitter's particles follow from its setup and the frame alone, so frames render
	in any order and on any thread.

	@discussion This differs from OfxGrip: the output is the layer's own rectangle, which the camera's picture
	fills. A layer that an earlier effect made larger shows what fits.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>
#include <aegrip/adapters/ofxgrip/SceneCapture.hpp>
#include <aegrip/ae/features/SpaceStage.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using aegrip::ParticleEmitter;
using aegrip::ParticleSprite;
using aegrip::SceneEngine;
using aegrip::SpaceStage;

/*! The effect. */
class SpaceImageEffect : public ImageEffect {
public:
	/*! Each light has a group of parameters. There are at most `kMaximumSceneLightParameters`. */
	explicit SpaceImageEffect(unsigned lightCount = 1) : lightCount_(lightCount) {}

	void describe(EffectDescriptor& effect) final;
	void describeInContext(ContextDescriptor& context) final;
	Error render(RenderFrame& frame) override;
	std::optional<RectD> regionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot) override;
	/*! All of the source: a camera can show any part of it in any part of the output. */
	std::optional<ClipRegions> regionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot) override;

	/*! The frame's time in seconds. */
	static double seconds(const RenderSnapshot& snapshot) noexcept;

protected:
	/*! Fills in the rest of the effect descriptor. It may change what the base set. */
	virtual void configure(EffectDescriptor& effect) = 0;
	/*! Declares the effect's own parameters. The camera and the lights follow them. */
	virtual void declare(ContextDescriptor& context) { (void)context; }
	/*! Appends the particles of the frame, in world space. Runs on render threads. */
	virtual Error particles(const RenderFrame& frame, const SceneSnapshot& scene, std::vector<ParticleSprite>& out);
	/*! Names the simulation of a frame: what its steps follow from beyond the time, such as a gravity slider.
	    Another name drops the steps the effect keeps. The default puts every frame in one simulation. */
	virtual std::string simulationSignature(const RenderSnapshot& snapshot) const;
	/*! Makes the applied effect's engine. Null keeps the scene kernel. */
	virtual std::unique_ptr<SceneEngine> makeEngine() const { return nullptr; }
	/*! Whether `makeEngine` makes one. The effect then declares CPU frames only. */
	virtual bool hasEngine() const { return false; }
	/*! The backend for CPU frames (`openCpuAccelerator`). */
	virtual GpuApi cpuAccelerator() const { return GpuApi::None; }
	/*! The emitters and the engine. Valid in an object with an applied effect. */
	SpaceStage& stage() noexcept { return *stage_; }

private:
	unsigned lightCount_;
	GpuApi accelerator_{GpuApi::None};
	std::unique_ptr<SpaceStage> stage_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
