// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpaceEffect.hpp
	@brief The base of a 3D effect: the scene's parameters, the source as a plane, and particles.

	Introduced in AEGrip 0.1.0. These are FxGrip's `FxGripSpaceEffect` and, with an engine,
	`FxGripSceneKitEffect`. A render reads the scene from the snapshot, asks the subclass for the particles
	of the frame, and draws the source and the particles with the scene kernel, on the CPU or on the frame's
	GPU.

	@discussion The object works for one command. The emitters and the engine belong to the applied effect
	(`kept`). An emitter's particles follow from its setup and the frame alone, so frames render in any order.
	With the property `physicsBake` the engine's simulation keeps its steps there.

	The camera shows the source in the layer's own rectangle, so the output never grows beyond it.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Effect.hpp>
#include <aegrip/adapters/fxgrip/SceneParameters.hpp>
#include <aegrip/ae/features/SpaceStage.hpp>

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

using aegrip::ParticleEmitter;
using aegrip::ParticleSprite;
using aegrip::SceneEngine;
using aegrip::SceneEngineMaker;

/*! The effect. */
class SpaceEffect : public Effect {
public:
	Error render(RenderContext& context) override;
	/*! The layer's rectangle. */
	Error onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot, RectD& regionOfDefinition, bool& handled) override;
	/*! All of every clip: a camera can show any part of the source in any part of the output. */
	Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled) override;
	/*! Appends the particles of the frame, in world space. The default draws none. */
	virtual Error buildParticles(const RenderContext& context, const SceneSnapshot& scene, std::vector<ParticleSprite>& out);

	/*! Names the simulation of a frame: what its steps follow from beyond the time, such as a gravity slider.
	    Another name drops the steps the effect keeps. The default puts every frame in one simulation. */
	virtual std::string simulationSignature(const RenderSnapshot& snapshot) const;

	/*! Whether the source is drawn as a plane. FxGrip's `rendersSourceLayerPlane`. */
	bool rendersSourceLayerPlane() const noexcept { return drawsLayer_; }
	void setRendersSourceLayerPlane(bool draws) noexcept { drawsLayer_ = draws; }
	/*! The applied effect's emitter at an index, made on first use. */
	ParticleEmitter& emitter(std::size_t index = 0) { return stage()->emitter(index); }
	/*! The engine that draws in place of the scene kernel, or null. */
	SceneEngine* sceneEngine() { return stage()->engine(); }
	/*! The factory sets it on every new object. */
	void setSceneEngineMaker(SceneEngineMaker maker) { engine_ = std::move(maker); }
	/*! The frame's time in seconds. */
	static double renderSeconds(const RenderContext& context) noexcept;

private:
	std::shared_ptr<SpaceStage> stage();
	bool drawsLayer_{true};
	SceneEngineMaker engine_;
};

/*! The factory. */
class SpaceEffectFactory : public EffectFactory {
public:
	/*! `base` carries the identity, the version, and the effect's own parameters. The scene's take
	    `sceneParameterCount(lightCount)` IDs from `firstSceneId`. */
	SpaceEffectFactory(EffectManifest base, ParameterId firstSceneId, unsigned lightCount);
	const EffectManifest& manifest() const override { return manifest_; }
	/*! Gives every applied effect an engine from `maker`, which draws CPU frames alone. Call it before the
	    effect is set up. */
	void setSceneEngineMaker(SceneEngineMaker maker);
	void onLoad(LogService& log) override;

protected:
	/*! Gives a new object the engine. A subclass calls it from `create`. */
	std::unique_ptr<Effect> finish(std::unique_ptr<SpaceEffect> effect) const;

private:
	EffectManifest manifest_;
	SceneEngineMaker engine_;
};

/*! A factory that default-constructs a Space effect class. */
template <typename E>
class SpaceEffectFactoryFor final : public SpaceEffectFactory {
public:
	using SpaceEffectFactory::SpaceEffectFactory;
	std::unique_ptr<Effect> create() const override { return finish(std::make_unique<E>()); }
};

AEGRIP_FXGRIP_NAMESPACE_END
