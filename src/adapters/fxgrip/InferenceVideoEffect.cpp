// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/InferenceVideoEffect.hpp>

#include <aegrip/ae/effect/Priority.hpp>
#include <aegrip/core/PathText.hpp>

#include <mutex>
#include <utility>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! What outlives the author's objects: the run, and its moves that no object heard of yet. */
struct InferenceVideoEffect::Generation {
	std::mutex mutex;
	std::vector<InferenceClipState> moves;
	// Last, so its run ends before the moves go.
	InferenceClip clip{[this](InferenceClipState state) {
		const std::lock_guard lock(mutex);
		moves.push_back(state);
	}};

	std::vector<InferenceClipState> takeMoves()
	{
		const std::lock_guard lock(mutex);
		return std::exchange(moves, {});
	}
};

InferenceVideoEffect::InferenceVideoEffect()
: atSnapshot_(bus().subscribe(EventId::BuildSnapshot, kPriorityLast, [this](Event& event) {
	const std::filesystem::path clip = generatedClip();
	if (!clip.empty()) {
		static_cast<SnapshotEvent&>(event).builder.setExtra(std::string(InferenceClip::kStateKey), InferenceClip::encoded(clip));
	}
	tellMoves();
})),
  atFlush_(bus().subscribe(EventId::Flush, kPriorityFirst, [this](Event&) {
	  tellMoves();
	  if (const Error error = generation()->clip.save(services().persistence())) {
		  services().log().warning("The clip is not saved with the effect: " + error.describe());
	  }
  }))
{
	setCacheEnabled(false);
}

std::shared_ptr<InferenceVideoEffect::Generation> InferenceVideoEffect::generation()
{
	std::shared_ptr<Generation> own = kept().of<Generation>([] { return std::make_shared<Generation>(); });
	// A render thread can hold an older copy of the project.
	const Phase phase = services().phase();
	if (phase == Phase::InstanceChanged || phase == Phase::UpdateInterface || phase == Phase::Interact) {
		own->clip.follow(InferenceClip::storedIn(services().persistence()));
	}
	return own;
}

void InferenceVideoEffect::tellMoves()
{
	for (const InferenceVideoState move : generation()->takeMoves()) {
		onGenerationStateChanged(move);
	}
}

InferenceVideoState InferenceVideoEffect::generationState()
{
	return generation()->clip.state();
}

double InferenceVideoEffect::generationProgress()
{
	return generation()->clip.progress();
}

std::filesystem::path InferenceVideoEffect::generatedClip()
{
	return generation()->clip.pathOver(InferenceClip::storedIn(services().persistence()));
}

Error InferenceVideoEffect::generationError()
{
	return generation()->clip.error();
}

std::map<std::string, InferenceItem> InferenceVideoEffect::generationInputs(Time)
{
	return {};
}

std::map<std::string, Value> InferenceVideoEffect::generationParameters(Time)
{
	return {};
}

void InferenceVideoEffect::beginGeneration(Time time)
{
	const auto request = [this, time] {
		InferenceRequest asked;
		asked.inputs = generationInputs(time);
		asked.parameters = generationParameters(time);
		return asked;
	};
	generation()->clip.begin(inferenceBackend(), request, videoOutputName());
	tellMoves();
}

void InferenceVideoEffect::cancelGeneration()
{
	generation()->clip.cancel();
	tellMoves();
}

void InferenceVideoEffect::resetGeneration()
{
	generation()->clip.reset();
	tellMoves();
}

void InferenceVideoEffect::onGenerationStateChanged(InferenceVideoState) {}

Error InferenceVideoEffect::renderFromClip(RenderContext&, const std::filesystem::path& clip)
{
	return Error::make(ErrorCode::Unsupported, "The effect reads no frame from its generated clip").with("clip", pathText(clip));
}

Error InferenceVideoEffect::renderWithoutClip(RenderContext& context)
{
	return showSource(context);
}

Error InferenceVideoEffect::render(RenderContext& context)
{
	if (Error error = requireCpu(context)) {
		return error;
	}
	const Bytes* stored = context.snapshot.extra(InferenceClip::kStateKey);
	if (stored == nullptr) {
		return renderWithoutClip(context);
	}
	Error error = renderFromClip(context, InferenceClip::decoded(*stored));
	if (error.ok() || error.code() == ErrorCode::Cancelled) {
		return error;
	}
	context.services.log().warning("The clip frame falls back: " + error.describe());
	return renderWithoutClip(context);
}

Error InferenceVideoGenerator::writePlaceholder(RenderContext&)
{
	return Error::none();
}

AEGRIP_FXGRIP_NAMESPACE_END
