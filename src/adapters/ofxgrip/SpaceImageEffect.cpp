// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/SpaceImageEffect.hpp>

#include <aegrip/adapters/ofxgrip/KernelProgram.hpp>
#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/adapters/ofxgrip/PhysicsBake.hpp>
#include <aegrip/adapters/ofxgrip/RenderStage.hpp>

#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

void SpaceImageEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	effect.contexts = {EffectKind::Filter, EffectKind::General};
	effect.metalRender = !hasEngine();
	effect.cudaRender = !hasEngine();
	configure(effect);
	effect.metalRender = effect.metalRender && SpaceStage::runsOn(GpuApi::Metal, effect.log);
	effect.cudaRender = effect.cudaRender && SpaceStage::runsOn(GpuApi::Cuda, effect.log);
	effect.cudaStream = effect.cudaStream && effect.cudaRender;
}

void SpaceImageEffect::describeInContext(ContextDescriptor& context)
{
	if (context.context() == EffectKind::General) {
		context.addClip(kClipSource).optional();
	}
	declare(context);
	context.add<SceneCapture>(lightCount_);
	if (context.purpose() != DescribePurpose::Instance) {
		return;
	}
	accelerator_ = openCpuAccelerator(cpuAccelerator(), nullptr);
	std::shared_ptr<SimulationBake> bake;
	for (const auto& component : context.components()) {
		if (const auto* found = dynamic_cast<const PhysicsBake*>(component.get())) {
			bake = found->bake();
		}
	}
	stage_ = std::make_unique<SpaceStage>(makeEngine(), std::move(bake));
}

Error SpaceImageEffect::particles(const RenderFrame&, const SceneSnapshot&, std::vector<ParticleSprite>&)
{
	return Error::none();
}

std::string SpaceImageEffect::simulationSignature(const RenderSnapshot&) const
{
	return {};
}

double SpaceImageEffect::seconds(const RenderSnapshot& snapshot) noexcept
{
	const RenderInfo& info = snapshot.info();
	return info.frameRate > 0 ? info.time / info.frameRate : info.time;
}

std::optional<RectD> SpaceImageEffect::regionOfDefinition(const RegionArgs&, const RenderSnapshot& snapshot)
{
	const Point2D& size = snapshot.info().projectSize;
	return RectD{0, 0, size.x, size.y};
}

std::optional<ClipRegions> SpaceImageEffect::regionsOfInterest(const RegionArgs& args, const RenderSnapshot&)
{
	const std::optional<RectD> source = clip(kClipSource).regionOfDefinition(args.time);
	return source ? std::optional<ClipRegions>(ClipRegions{{kClipSource, *source}}) : std::nullopt;
}

Error SpaceImageEffect::render(RenderFrame& frame)
{
	SpaceFrame space;
	space.scene = sceneFrom(frame.snapshot).value_or(SceneSnapshot{});
	space.source = stageImage(frame.source());
	space.target = stageOutput(frame);
	space.window = frame.args.renderWindow;
	space.seconds = seconds(frame.snapshot);
	space.simulation = simulationSignature(frame.snapshot);
	space.cpuAccelerator = accelerator_;
	space.threading = &frame.threading();
	space.abort = [&frame] { return frame.abortRequested(); };
	return stage_->render(std::move(space), [&](const SceneSnapshot& scene, std::vector<ParticleSprite>& out) { return particles(frame, scene, out); }, &host().log());
}

AEGRIP_OFXGRIP_NAMESPACE_END
