// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/RetimerEffect.hpp>

#include <aegrip/adapters/ofxgrip/KernelBackends.hpp>
#include <aegrip/adapters/ofxgrip/RenderStage.hpp>

#include <cmath>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! A source time as a frame and the fraction after it. A time a rounding error off a frame is on it. */
struct Between {
	explicit Between(Time time) : frame(std::floor(time)), amount(time - frame)
	{
		constexpr double kOnFrame = 1e-6;
		if (amount > 1 - kOnFrame) {
			frame += 1;
			amount = 0;
		} else if (amount < kOnFrame) {
			amount = 0;
		}
	}
	Time frame;
	double amount;
};

/*! The region of a frame of the source. The host states an empty one past the source's ends. */
std::optional<RectD> regionAt(const ClipInstance& source, Time time)
{
	const std::optional<RectD> region = source.regionOfDefinition(time);
	return region && !region->empty() ? region : std::nullopt;
}

}  // namespace

void RetimerEffect::describe(EffectDescriptor& effect)
{
	registerKernelBackends();
	// Adobe's hosts have no Retimer context.
	effect.contexts = {EffectKind::Filter};
	effect.temporalAccess = true;
	configure(effect);
}

void RetimerEffect::describeInContext(ContextDescriptor& context)
{
	if (context.context() == EffectKind::General) {
		context.addClip(kClipSource);
	}
	context.clip(kClipSource).temporalAccess();
	declare(context);
}

Time RetimerEffect::sourceTime(const RenderSnapshot& snapshot) const
{
	return snapshot.info().sourceTime.value_or(snapshot.info().time);
}

std::optional<RectD> RetimerEffect::regionOfDefinition(const RegionArgs&, const RenderSnapshot& snapshot)
{
	const Between at(sourceTime(snapshot));
	const ClipInstance source = clip(kClipSource);
	const std::optional<RectD> before = regionAt(source, at.frame);
	const std::optional<RectD> after = at.amount > 0 ? regionAt(source, at.frame + 1) : before;
	return before && after ? std::optional<RectD>(before->unite(*after)) : before ? before : after;
}

std::optional<ClipFrames> RetimerEffect::framesNeeded(Time, const RenderSnapshot& snapshot)
{
	const Between at(sourceTime(snapshot));
	return ClipFrames{{kClipSource, {{at.frame, at.amount > 0 ? at.frame + 1 : at.frame}}}};
}

std::optional<Identical> RetimerEffect::identity(const IsIdentityArgs&, const RenderSnapshot& snapshot)
{
	const Between at(sourceTime(snapshot));
	return at.amount == 0 ? std::optional<Identical>(Identical{kClipSource, at.frame}) : std::nullopt;
}

Error RetimerEffect::render(RenderFrame& frame)
{
	const Between at(sourceTime(frame.snapshot));
	const ClipInstance source = clip(kClipSource);
	const InputImage transparent;
	// A frame of the source can have no pixels in this area. It still counts, unlike one the source does not have.
	const auto frameAt = [&](Time time) -> const InputImage* {
		const InputImage* image = frame.inputAt(kClipSource, time);
		if (image != nullptr && image->connected) {
			return image;
		}
		return regionAt(source, time) ? &transparent : nullptr;
	};
	const InputImage* before = frameAt(at.frame);
	const InputImage* after = at.amount > 0 ? frameAt(at.frame + 1) : before;
	before = before != nullptr ? before : after;
	after = after != nullptr ? after : before;
	if (before == nullptr || (!before->connected && !after->connected)) {
		return clearOutput(frame);
	}
	return blend(frame, *before, *after, at.amount);
}

Error RetimerEffect::blend(RenderFrame& frame, const InputImage& before, const InputImage& after, double amount)
{
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	// A stage works on the output where it has no image, so a transparent frame goes to the other side.
	const bool swaps = !after.connected;
	stage.original = stageImage(swaps ? &after : &before);
	stage.image = stageImage(swaps ? &before : &after);
	stage.mix = static_cast<float>(swaps ? 1 - amount : amount);
	stage.destination = stageOutput(frame);
	stage.window = frame.args.renderWindow;
	return runRenderStage(frame, std::move(stage));
}

AEGRIP_OFXGRIP_NAMESPACE_END
