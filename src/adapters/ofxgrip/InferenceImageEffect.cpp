// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/InferenceImageEffect.hpp>

#include <cmath>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

Error requireCpu(const RenderFrame& frame)
{
	return frame.outputIsGpu() || !frame.output.valid() ? Error::make(ErrorCode::Unsupported, "An inference effect renders CPU frames") : Error::none();
}

/*! Puts into a snapshot whether the model is ready. The host keeps frames by their snapshot, so one it drew
    while the model loaded is drawn again. */
class ModelReadiness final : public Component {
public:
	explicit ModelReadiness(const InferencePass& pass) : pass_(pass) {}
	void buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder) override
	{
		builder.setExtra(std::string(InferencePass::kReadyKey), Bytes{static_cast<std::uint8_t>(pass_.backend()->isReady() ? 1 : 0)});
	}

private:
	const InferencePass& pass_;
};

/*! Ties a clip to the keyed data of its effect. */
class SavedClip final : public Component {
public:
	explicit SavedClip(InferenceClip& clip) : clip_(clip) {}
	Error created(ImageEffect& effect) override { return follow(effect); }
	Error changesBegan(ImageEffect& effect) override { return follow(effect); }
	Error flush(ImageEffect& effect) override { return effect.host().canWrite() ? clip_.save(effect.host().state()) : Error::none(); }
	void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) override
	{
		const std::filesystem::path file = clip_.pathOver(InferenceClip::storedIn(effect.host().state()));
		if (!file.empty()) {
			builder.setExtra(std::string(InferenceClip::kStateKey), InferenceClip::encoded(file));
		}
	}

private:
	Error follow(ImageEffect& effect)
	{
		clip_.follow(InferenceClip::storedIn(effect.host().state()));
		return Error::none();
	}
	InferenceClip& clip_;
};

}  // namespace

// ---- the pass ------------------------------------------------------------------------------------------------

std::string InferencePass::signature(const RenderSnapshot& snapshot, const InferenceBackend& backend, const std::map<std::string, Value>& parameters)
{
	const RenderInfo& info = snapshot.info();
	std::string out = aegrip::InferencePass::signature(backend, info.renderScale, parameters);
	if (info.transition) {
		out += "|transition=" + exactText(Value(*info.transition));
	}
	if (info.sourceTime) {
		out += "|sourceTime=" + exactText(Value(*info.sourceTime));
	}
	return out;
}

bool InferencePass::readable(const InputImage* image) noexcept
{
	return image != nullptr && image->connected && !image->isGpu() && image->view.valid();
}

InferencePass::Target InferencePass::target(RenderFrame& frame)
{
	const RectI window = frame.args.renderWindow.empty() ? frame.output.desc.bounds : frame.args.renderWindow.intersect(frame.output.desc.bounds);
	return {frame.args.time, frame.output, frame.output.desc.regionOfDefinition, window, [&frame] { return frame.abortRequested(); }};
}

// ---- a frame at a time -----------------------------------------------------------------------------------------

void InferenceImageEffect::prepare(EffectDescriptor& effect)
{
	effect.tiles = false;
}

void InferenceImageEffect::prepareContext(ContextDescriptor& context)
{
	context.add<ModelReadiness>(pass());
}

Error InferenceImageEffect::filter(RenderFrame& frame, const InputImage& source)
{
	if (Error error = requireCpu(frame)) {
		return error;
	}
	if (!InferencePass::readable(&source)) {
		return InferencePass::clear(frame);
	}
	const std::shared_ptr<InferenceBackend> backend = pass().backend();
	if (!backend->isReady()) {
		return InferencePass::write(source.view, frame);
	}
	InferencePass::Run run{backend, signature(frame.snapshot, *backend), source.view, modelParameters(frame.snapshot), outputName(), InferencePass::copying(source.view, inputName())};
	return pass().render(frame, std::move(run), host().log(), host().paths());
}

void InferenceImageGenerator::prepare(EffectDescriptor& effect)
{
	effect.tiles = false;
}

void InferenceImageGenerator::prepareContext(ContextDescriptor& context)
{
	context.add<ModelReadiness>(pass());
}

Error InferenceImageGenerator::render(RenderFrame& frame)
{
	if (Error error = requireCpu(frame)) {
		return error;
	}
	const std::shared_ptr<InferenceBackend> backend = pass().backend();
	if (!backend->isReady()) {
		return placeholder(frame);
	}
	std::map<std::string, InferenceItem> inputs = modelInputs(frame.snapshot);
	const std::string key = signature(frame.snapshot, *backend) + InferencePass::inputsSignature(inputs);
	const auto build = [&inputs](InferenceRequest& request) {
		request.inputs = std::move(inputs);
		return Error::none();
	};
	Error error = pass().render(frame, {backend, key, {}, modelParameters(frame.snapshot), outputName(), build}, host().log(), host().paths());
	if (error.ok() || error.code() == ErrorCode::Cancelled) {
		return error;
	}
	host().log().warning("The generator draws its placeholder: " + error.describe());
	return placeholder(frame);
}

// ---- a whole clip --------------------------------------------------------------------------------------------

InferenceSequenceEffect::InferenceSequenceEffect()
: clip_([this](InferenceClipState state) {
	if (state == InferenceClipState::Failed) {
		host().log().warning("The clip was not made: " + clip_.error().describe());
	}
	clipChanged(state);
})
{
}

void InferenceSequenceEffect::prepare(EffectDescriptor& effect)
{
	effect.tiles = false;
}

void InferenceSequenceEffect::prepareContext(ContextDescriptor& context)
{
	context.add<SavedClip>(clip_);
}

void InferenceSequenceEffect::begin(Time time)
{
	const auto request = [this, time] {
		InferenceRequest asked;
		asked.inputs = clipInputs(time);
		asked.parameters = clipParameters(time);
		return asked;
	};
	clip_.begin(backend_, request, outputName());
}

Error InferenceSequenceEffect::filter(RenderFrame& frame, const InputImage& source)
{
	if (Error error = requireCpu(frame)) {
		return error;
	}
	if (const Bytes* stored = frame.snapshot.extra(InferenceClip::kStateKey)) {
		Error error = renderClip(frame, InferenceClip::decoded(*stored));
		if (error.ok() || error.code() == ErrorCode::Cancelled) {
			return error;
		}
		host().log().warning("The clip frame falls back: " + error.describe());
	}
	return InferencePass::readable(&source) ? InferencePass::write(source.view, frame) : InferencePass::clear(frame);
}

AEGRIP_OFXGRIP_NAMESPACE_END
