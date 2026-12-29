// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/KernelEffect.hpp>

#include <aegrip/adapters/fxgrip/KernelManifest.hpp>
#include <aegrip/core/Curve.hpp>
#include <aegrip/core/Gradient.hpp>
#include <aegrip/core/KernelGeometry.hpp>

#include <algorithm>
#include <set>
#include <span>
#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kSource = "Source";

/*! The image a kernel samples for a gradient or a curve set. A text it cannot read gives a clear
    gradient, or neutral curves. */
KernelImage lookupImage(const KernelMetadata& metadata, const KernelBinding& binding, const KernelValueMap& values)
{
	const auto found = values.find(binding.id);
	const KernelParameter* record = metadata.parameter(binding.id);
	const std::string text = found != values.end() && found->second.is<std::string>() ? found->second.as<std::string>() : std::string();
	std::shared_ptr<ImageBuffer> pixels;
	if (binding.type == ParameterType::Gradient) {
		GradientData gradient;
		static_cast<void>(GradientData::fromText(text, gradient));
		pixels = std::make_shared<ImageBuffer>(gradientImage(gradient, record != nullptr ? record->gradientSamples : kGradientTextureWidth));
	} else {
		CurveSet curves;
		static_cast<void>(CurveSet::fromText(text, curves));
		pixels = std::make_shared<ImageBuffer>(curveSetImage(curves, record != nullptr ? std::span<const CurveChannel>(record->curves) : std::span<const CurveChannel>()));
	}
	KernelImage image;
	image.connected = true;
	// A curve's row is its number, and row 0 of Adobe's textures is the top one.
	image.cpu = mirroredRows(pixels->view());
	image.owner = pixels;
	image.colorManaged = false;
	return image;
}

/*! From destination pixels to the pixels of a placed image. */
Transform2D placedPixels(const Transform2D& placement, const ImageDesc& image, Point2D imageScale, Point2D renderScale)
{
	const std::optional<Transform2D> back = placement.inverse();
	if (!back) {
		// Every pixel reads one point outside the image.
		const RectI& b = image.bounds;
		return Transform2D{{0, 0, static_cast<double>(b.x1 - b.width()), 0, 0, static_cast<double>(b.y1 - b.height()), 0, 0, 1}};
	}
	return Transform2D::scaling(imageScale) * *back * Transform2D::scaling({1.0 / renderScale.x, 1.0 / renderScale.y});
}

/*! The region of an image in full-size pixels. */
RectD imageRegion(const ImageDesc& image, Point2D scale)
{
	const RectI& r = image.regionOfDefinition.empty() ? image.bounds : image.regionOfDefinition;
	return {r.x1 / scale.x, r.y1 / scale.y, r.x2 / scale.x, r.y2 / scale.y};
}

bool isPlaced(const KernelMetadata& metadata) noexcept
{
	return !metadata.placements.empty();
}

}  // namespace

// ---- KernelSet ------------------------------------------------------------------------------------------

Error KernelSet::add(const EmbeddedKernel& kernel)
{
	auto compiled = std::make_unique<CompiledKernel>(kernel);
	if (find(compiled->name()) != nullptr) {
		return Error::make(ErrorCode::InvalidManifest, "Two kernels have one name").with("kernel", compiled->name());
	}
	if (Error error = KernelMetadata::scan(compiled->builds.record().slangSource, compiled->metadata)) {
		return error.with("kernel", compiled->name());
	}
	if (Error error = kernelParameterSpecs(compiled->metadata.parameters, compiled->parameters)) {
		return error.with("kernel", compiled->name());
	}
	if (compiled->builds.find(GpuApi::None) == nullptr) {
		return Error::make(ErrorCode::InvalidManifest, "The kernel has no CPU build that fits its metadata").with("kernel", compiled->name());
	}
	kernels_.push_back(std::move(compiled));
	return Error::none();
}

const CompiledKernel* KernelSet::find(std::string_view name) const noexcept
{
	const auto found = std::find_if(kernels_.begin(), kernels_.end(), [&](const auto& kernel) { return kernel->name() == name; });
	return found == kernels_.end() ? nullptr : found->get();
}

bool KernelSet::resolveOn(GpuApi api) const noexcept
{
	return !kernels_.empty() && std::all_of(kernels_.begin(), kernels_.end(), [api](const auto& kernel) { return kernel->builds.find(api) != nullptr; });
}

Error KernelSet::collectParameters(std::vector<ParameterSpec>& out) const
{
	std::set<ParameterId> ids;
	std::set<std::string> keys;
	for (const auto& kernel : kernels_) {
		for (const ParameterSpec& spec : kernel->parameters) {
			std::vector<const ParameterSpec*> all{&spec};
			// The list grows while it is read, so a group in a group is seen too.
			for (std::size_t i = 0; i < all.size(); ++i) {
				if (!ids.insert(all[i]->id).second) {
					return Error::make(ErrorCode::InvalidManifest, "Two kernels declare one parameter identifier").with("parameter", std::to_string(all[i]->id)).with("kernel", kernel->name());
				}
				if (!keys.insert(all[i]->key).second) {
					return Error::make(ErrorCode::InvalidManifest, "Two kernels declare one parameter key").with("key", all[i]->key).with("kernel", kernel->name());
				}
				for (const ParameterSpec& child : all[i]->children) {
					all.push_back(&child);
				}
			}
			out.push_back(spec);
		}
	}
	return Error::none();
}

bool setKernelImage(KernelImageMap& images, const KernelMetadata& metadata, std::string_view key, const ImageBuffer& image)
{
	const KernelBinding* binding = metadata.bindingForKey(key);
	if (binding == nullptr || !binding->computed || binding->type != ParameterType::ImageRef) {
		return false;
	}
	const ImageView from = image.view();
	ImageDesc desc = image.desc();
	desc.components = Components::RGBA;
	desc.depth = BitDepth::Float;
	desc.channelOrder = ChannelOrder::RGBA;
	auto pixels = std::make_shared<ImageBuffer>(desc);
	const ImageView to = pixels->view();
	const std::size_t components = componentCount(image.desc().components);
	const bool alphaOnly = image.desc().components == Components::Alpha;
	for (int y = desc.bounds.y1; y < desc.bounds.y2; ++y) {
		for (int x = desc.bounds.x1; x < desc.bounds.x2; ++x) {
			const std::uint8_t* pixel = from.pixel(x, y);
			for (std::size_t c = 0; c < 4; ++c) {
				float value = 1.0f;
				if (alphaOnly) {
					value = c == 3 ? readComponent(pixel, image.desc().depth, 0) : 0.0f;
				} else if (c < components) {
					value = readComponent(pixel, image.desc().depth, channelIndex(image.desc().channelOrder, c));
				}
				writeComponent(to.pixel(x, y), BitDepth::Float, c, value);
			}
		}
	}
	images[binding->id] = std::move(pixels);
	return true;
}

// ---- KernelEffect ---------------------------------------------------------------------------------------

void KernelEffect::onPrepareDispatch(KernelDispatch&, const CompiledKernel&) {}

void KernelEffect::onKernelValues(const CompiledKernel&, const RenderSnapshot&, KernelValueMap&) {}

void KernelEffect::onKernelImages(const CompiledKernel&, const RenderSnapshot&, KernelImageMap&) {}

KernelValueMap KernelEffect::kernelValues(const CompiledKernel& kernel, const RenderSnapshot& snapshot)
{
	KernelValueMap values = snapshot.values();
	onKernelValues(kernel, snapshot, values);
	return values;
}

Error KernelEffect::render(RenderContext& context)
{
	if (kernels_ == nullptr || kernels_->primary() == nullptr) {
		return Error::make(ErrorCode::InvalidManifest, "The effect has no kernel");
	}
	return dispatchKernel(context, kernels_->primary()->name());
}

Error KernelEffect::onFramesNeeded(Time time, const RenderSnapshot& snapshot, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled)
{
	if (kernels_ == nullptr) {
		return Error::none();
	}
	std::vector<FrameRange> ranges;
	for (const auto& kernel : kernels_->kernels()) {
		if (kernel->metadata.frames.empty()) {
			continue;
		}
		if (ranges.empty()) {
			ranges.push_back({time, time});
		}
		const KernelValueMap values = kernelValues(*kernel, snapshot);
		for (const KernelFrame& frame : kernel->metadata.frames) {
			const Time at = time + kernelFrameOffset(frame, values);
			if (std::find(ranges.begin(), ranges.end(), FrameRange{at, at}) == ranges.end()) {
				ranges.push_back({at, at});
			}
		}
	}
	if (!ranges.empty()) {
		frames[std::string(kSource)] = std::move(ranges);
		handled = true;
	}
	return Error::none();
}

Error KernelEffect::onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot, RectD& regionOfDefinition, bool& handled)
{
	RectD region;
	bool declared = false;
	if (kernels_ == nullptr) {
		return Error::none();
	}
	for (const auto& kernel : kernels_->kernels()) {
		const KernelMetadata& metadata = kernel->metadata;
		if (!isPlaced(metadata) && metadata.drawAreas.empty()) {
			continue;
		}
		declared = true;
		const KernelValueMap values = kernelValues(*kernel, snapshot);
		KernelImageMap images;
		onKernelImages(*kernel, snapshot, images);
		region = region.unite(kernelDrawBounds(metadata, values));
		for (const KernelPlacement& placement : metadata.placements) {
			const KernelBinding& binding = *metadata.bindingForId(placement.image);
			std::optional<RectD> image;
			if (!binding.computed) {
				image = args.clipRegion(binding.key);
			} else if (const auto made = images.find(binding.id); made != images.end()) {
				image = imageRegion(made->second->desc(), made->second->desc().renderScale);
			}
			if (image) {
				region = region.unite(kernelPlacementTransform(placement, values, *image).bounds(*image).value_or(RectD{}));
			}
		}
	}
	if (!declared) {
		return Error::none();
	}
	bool hasSource = false;
	for (const ClipSpec& clip : manifest().effectiveClips()) {
		const bool keyed = clip.isMask || std::any_of(kernels_->kernels().begin(), kernels_->kernels().end(), [&](const auto& kernel) {
			const KernelBinding* binding = kernel->metadata.bindingForKey(clip.name);
			return binding != nullptr && binding->type == ParameterType::ImageRef;
		});
		if (!keyed) {
			hasSource = true;
			region = region.unite(args.clipRegion(clip.name).value_or(RectD{}));
		}
	}
	region = hasSource ? region : region.unite(args.project);
	handled = !region.empty();
	regionOfDefinition = region;
	return Error::none();
}

Error KernelEffect::onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled)
{
	if (kernels_ == nullptr) {
		return Error::none();
	}
	// A pixel around the part, for the filter.
	const double x = 1.0 / args.renderScale.x;
	const double y = 1.0 / args.renderScale.y;
	for (const auto& kernel : kernels_->kernels()) {
		const KernelMetadata& metadata = kernel->metadata;
		if (!isPlaced(metadata)) {
			continue;
		}
		const KernelValueMap values = kernelValues(*kernel, snapshot);
		for (const KernelPlacement& placement : metadata.placements) {
			const KernelBinding& binding = *metadata.bindingForId(placement.image);
			if (binding.computed) {
				continue;
			}
			// An image that is not shown gets an empty region, and the host then loads none of it.
			RectD& region = regions[binding.key];
			handled = true;
			const std::optional<RectD> image = args.clipRegion(binding.key);
			const std::optional<Transform2D> back = image ? kernelPlacementTransform(placement, values, *image).inverse() : std::nullopt;
			const std::optional<RectD> shown = back ? back->bounds(args.regionOfInterest) : std::nullopt;
			if (!shown) {
				continue;
			}
			const RectD needed = RectD{shown->x1 - x, shown->y1 - y, shown->x2 + x, shown->y2 + y}.intersect(*image);
			if (!needed.empty()) {
				region = region.unite(needed);
			}
		}
	}
	return Error::none();
}

Error KernelEffect::dispatchKernel(RenderContext& context, std::string_view name, const KernelValueMap* given)
{
	const CompiledKernel* kernel = kernels_ == nullptr ? nullptr : kernels_->find(name);
	if (kernel == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect has no such kernel").with("kernel", std::string(name));
	}
	const GpuApi api = context.outputIsGpu() ? context.outputGpu().api : GpuApi::None;
	const KernelBuild* build = kernel->builds.find(api);
	if (build == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The kernel has no build for this device").with("kernel", kernel->name()).with("api", std::string(toString(api)));
	}
	const KernelMetadata& metadata = kernel->metadata;
	const KernelValueMap values = given != nullptr ? *given : kernelValues(*kernel, context.snapshot);
	const Point2D scale = context.renderScale();

	KernelDispatch dispatch;
	dispatch.layout = &build->layout;
	dispatch.implementation = build->implementation;
	dispatch.plan = &build->plan;
	dispatch.cacheKey = manifest().identity.pluginId + "." + kernel->name();
	dispatch.uniforms = packKernelUniforms(build->layout, build->plan, values, scale.x, scale);
	dispatch.constants = packKernelConstants(build->plan, values, scale.x);
	dispatch.window = context.renderWindow;
	dispatch.pixelScale = scale;
	dispatch.rowsAscend = false;
	dispatch.destination = context.target;
	const auto place = [&](ParameterId id, const KernelImage& image, Point2D imageScale) {
		if (const KernelPlacement* placement = metadata.placementOf(id); placement != nullptr && image.connected) {
			dispatch.placements[id] = placedPixels(kernelPlacementTransform(*placement, values, imageRegion(image.desc(), imageScale)), image.desc(), imageScale, scale);
		}
	};
	for (const InputImage& input : context.inputs) {
		if (context.input(input.clip) != &input) {
			// A frame of another time, which the kernel declares, or the first one where none is current.
			continue;
		}
		const KernelBinding* binding = metadata.bindingForKey(input.clip);
		if (binding != nullptr && binding->type == ParameterType::ImageRef) {
			dispatch.keyedImages[binding->id] = input.image;
			place(binding->id, input.image, scale);
		} else {
			dispatch.sources.push_back(input.image);
		}
	}
	for (const KernelFrame& declared : metadata.frames) {
		const InputImage* image = context.inputAt(kSource, context.time() + kernelFrameOffset(declared, values));
		dispatch.frames.push_back(image != nullptr ? image->image : KernelImage{});
	}
	for (const KernelBinding& binding : metadata.bindings) {
		if (binding.type == ParameterType::Gradient || binding.type == ParameterType::Curves) {
			dispatch.keyedImages[binding.id] = lookupImage(metadata, binding, values);
		}
	}
	KernelImageMap images;
	onKernelImages(*kernel, context.snapshot, images);
	for (const auto& [id, pixels] : images) {
		KernelImage& image = dispatch.keyedImages[id];
		image.connected = true;
		image.cpu = pixels->view();
		image.owner = pixels;
		image.colorManaged = false;
		place(id, image, pixels->desc().renderScale);
	}
	dispatch.threading = &context.services.threading();
	dispatch.abort = [&context] { return context.abortRequested(); };
	onPrepareDispatch(dispatch, *kernel);
	return KernelEngine::shared().run(dispatch);
}

// ---- KernelEffectFactory --------------------------------------------------------------------------------

KernelEffectFactory::KernelEffectFactory(EffectManifest base, const std::vector<EmbeddedKernel>& kernels) : manifest_(std::move(base))
{
	const auto check = [](const Error& error) {
		if (error) {
			throw AEGripException(error);
		}
	};
	for (const EmbeddedKernel& kernel : kernels) {
		check(kernels_.add(kernel));
	}
	std::vector<ParameterSpec> parameters;
	check(kernels_.collectParameters(parameters));
	for (ParameterSpec& spec : parameters) {
		manifest_.parameters.push_back(std::move(spec));
	}
	declareFrames();
	// The kernels run where every one of them has a build.
	Capabilities& can = manifest_.capabilities;
	can.cpuRender = true;
	can.metalRender = kernels_.resolveOn(GpuApi::Metal);
	can.cudaRender = kernels_.resolveOn(GpuApi::Cuda);
	can.openCLRender = kernels_.resolveOn(GpuApi::OpenCL);
	can.openGLRender = false;
}

void KernelEffectFactory::declareFrames()
{
	const auto& all = kernels_.kernels();
	if (std::all_of(all.begin(), all.end(), [](const auto& kernel) { return kernel->metadata.frames.empty(); })) {
		return;
	}
	manifest_.capabilities.temporalClipAccess = true;
	const std::vector<ClipSpec> clips = manifest_.effectiveClips();
	if (std::none_of(clips.begin(), clips.end(), [](const ClipSpec& clip) { return clip.name == kSource; })) {
		throw AEGripException(Error::make(ErrorCode::InvalidManifest, "A kernel declares frames, and the effect has no source"));
	}
}

std::unique_ptr<Effect> KernelEffectFactory::finish(std::unique_ptr<KernelEffect> effect) const
{
	if (effect) {
		effect->setKernels(&kernels_);
	}
	return effect;
}

AEGRIP_FXGRIP_NAMESPACE_END
