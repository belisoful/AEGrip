// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/InferenceEffect.hpp>

#include <aegrip/ae/effect/Priority.hpp>

#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! The pixels a model reads, or an empty view. */
ImageView sourcePixels(const RenderContext& context)
{
	const InputImage* source = context.source();
	return source != nullptr && source->image.connected && !source->image.isGpu() && source->image.cpu.valid() ? source->image.cpu : ImageView{};
}

}  // namespace

InferenceEffect::InferenceEffect()
: atSnapshot_(bus().subscribe(EventId::BuildSnapshot, kPriorityLast, [this](Event& event) {
	// The host keeps frames by their snapshot, so one it drew while the model loaded is drawn again.
	static_cast<SnapshotEvent&>(event).builder.setExtra(std::string(InferencePass::kReadyKey), Bytes{static_cast<std::uint8_t>(inferenceBackend()->isReady() ? 1 : 0)});
}))
{
}

std::shared_ptr<InferenceBackend> InferenceEffect::inferenceBackend() const
{
	return backend_ ? backend_ : std::make_shared<PassthroughInferenceBackend>(inputImageName(), outputImageName());
}

std::shared_ptr<InferencePass> InferenceEffect::pass()
{
	std::shared_ptr<InferencePass> pass = kept().of<InferencePass>([] { return std::make_shared<InferencePass>(); });
	pass->setCacheEnabled(cacheEnabled_);
	if (disk_) {
		pass->setDiskCache(disk_);
	} else {
		pass->setDiskCacheLimit(diskLimit_);
	}
	return pass;
}

std::map<std::string, Value> InferenceEffect::inferenceParameters(const RenderSnapshot&) const
{
	return {};
}

std::string InferenceEffect::cacheSignature(const RenderSnapshot& snapshot, const InferenceBackend& backend) const
{
	return InferencePass::signature(backend, snapshot.info().renderScale, inferenceParameters(snapshot));
}

Error InferenceEffect::onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot&, std::map<std::string, RectD>& regions, bool& handled)
{
	for (const ClipSpec& clip : manifest().effectiveClips()) {
		if (const std::optional<RectD> whole = args.clipRegion(clip.name)) {
			regions[clip.name] = *whole;
		}
	}
	handled = true;
	return Error::none();
}

InferencePass::Target InferenceEffect::target(const RenderContext& context)
{
	return {context.time(), context.target.cpu, context.target.cpu.desc.regionOfDefinition, context.renderWindow, [&context] { return context.abortRequested(); }};
}

Error InferenceEffect::requireCpu(const RenderContext& context)
{
	return context.target.isGpu() ? Error::make(ErrorCode::Unsupported, "An inference effect renders CPU frames") : Error::none();
}

Error InferenceEffect::showSource(RenderContext& context)
{
	const ImageView source = sourcePixels(context);
	return source.valid() ? context.target.cpu.copyFrom(source) : Error::none();
}

Error InferenceEffect::render(RenderContext& context)
{
	if (Error error = requireCpu(context)) {
		return error;
	}
	const ImageView source = sourcePixels(context);
	const std::shared_ptr<InferenceBackend> backend = inferenceBackend();
	if (!source.valid() || !backend->isReady()) {
		return showSource(context);
	}
	return renderFrame(context, backend, cacheSignature(context.snapshot, *backend), source, InferencePass::copying(source, inputImageName()));
}

Error InferenceEffect::renderFrame(RenderContext& context, const std::shared_ptr<InferenceBackend>& backend, const std::string& signature, const ImageView& source, const RequestBuilder& build)
{
	InferencePass::Run run{backend, signature, source, inferenceParameters(context.snapshot), outputImageName(), build};
	return pass()->render(target(context), std::move(run), context.services.log(), context.services.paths());
}

// ---- the generator -------------------------------------------------------------------------------------------

std::map<std::string, InferenceItem> InferenceGenerator::generatorInputs(const RenderSnapshot&) const
{
	return {};
}

Error InferenceGenerator::writePlaceholder(RenderContext&)
{
	return Error::none();
}

Error InferenceGenerator::render(RenderContext& context)
{
	if (Error error = requireCpu(context)) {
		return error;
	}
	const std::shared_ptr<InferenceBackend> backend = inferenceBackend();
	if (!backend->isReady()) {
		return writePlaceholder(context);
	}
	std::map<std::string, InferenceItem> inputs = generatorInputs(context.snapshot);
	const std::string signature = cacheSignature(context.snapshot, *backend) + InferencePass::inputsSignature(inputs);
	Error error = renderFrame(context, backend, signature, {}, [&inputs](InferenceRequest& request) {
		request.inputs = std::move(inputs);
		return Error::none();
	});
	if (error.ok() || error.code() == ErrorCode::Cancelled) {
		return error;
	}
	context.services.log().warning("The generator draws its placeholder: " + error.describe());
	return writePlaceholder(context);
}

AEGRIP_FXGRIP_NAMESPACE_END
