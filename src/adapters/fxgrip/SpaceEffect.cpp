// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/SpaceEffect.hpp>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

std::shared_ptr<SpaceStage> SpaceEffect::stage()
{
	return kept().of<SpaceStage>([this] { return std::make_shared<SpaceStage>(engine_ ? engine_() : nullptr, physicsBake()); });
}

double SpaceEffect::renderSeconds(const RenderContext& context) noexcept
{
	return context.frame.info().time.seconds();
}

Error SpaceEffect::buildParticles(const RenderContext&, const SceneSnapshot&, std::vector<ParticleSprite>&)
{
	return Error::none();
}

std::string SpaceEffect::simulationSignature(const RenderSnapshot&) const
{
	return {};
}

Error SpaceEffect::onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot&, RectD& regionOfDefinition, bool& handled)
{
	regionOfDefinition = args.project;
	handled = true;
	return Error::none();
}

Error SpaceEffect::onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot&, std::map<std::string, RectD>& regions, bool& handled)
{
	for (const ClipSpec& clip : manifest().effectiveClips()) {
		if (const std::optional<RectD> whole = args.clipRegion(clip.name)) {
			regions[clip.name] = *whole;
		}
	}
	handled = true;
	return Error::none();
}

Error SpaceEffect::render(RenderContext& context)
{
	SpaceFrame frame;
	frame.scene = sceneFrom(context.snapshot).value_or(SceneSnapshot{});
	if (const InputImage* source = context.source()) {
		frame.source = source->image;
	}
	frame.target = context.target;
	frame.window = context.renderWindow;
	frame.drawsLayer = drawsLayer_;
	frame.seconds = renderSeconds(context);
	frame.simulation = simulationSignature(context.snapshot);
	frame.threading = &context.services.threading();
	frame.abort = [&context] { return context.abortRequested(); };
	return stage()->render(std::move(frame), [&](const SceneSnapshot& scene, std::vector<ParticleSprite>& out) { return buildParticles(context, scene, out); }, &context.services.log());
}

// ---- the factory --------------------------------------------------------------------------------------------

SpaceEffectFactory::SpaceEffectFactory(EffectManifest base, ParameterId firstSceneId, unsigned lightCount) : manifest_(std::move(base))
{
	addSceneParameters(manifest_, firstSceneId, lightCount);
	Capabilities& can = manifest_.capabilities;
	can.cpuRender = true;
	can.metalRender = hasSceneKernelBuild(GpuApi::Metal);
	can.cudaRender = hasSceneKernelBuild(GpuApi::Cuda);
	can.openCLRender = false;
}

void SpaceEffectFactory::setSceneEngineMaker(SceneEngineMaker maker)
{
	engine_ = std::move(maker);
}

void SpaceEffectFactory::onLoad(LogService& log)
{
	Capabilities& can = manifest_.capabilities;
	can.metalRender = can.metalRender && !engine_ && SpaceStage::runsOn(GpuApi::Metal, &log);
	can.cudaRender = can.cudaRender && !engine_ && SpaceStage::runsOn(GpuApi::Cuda, &log);
}

std::unique_ptr<Effect> SpaceEffectFactory::finish(std::unique_ptr<SpaceEffect> effect) const
{
	if (effect != nullptr) {
		effect->setSceneEngineMaker(engine_);
	}
	return effect;
}

AEGRIP_FXGRIP_NAMESPACE_END
