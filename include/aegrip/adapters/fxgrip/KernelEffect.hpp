// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  KernelEffect.hpp
	@brief An effect whose render is one or more Slang kernels.

	Introduced in AEGrip 0.1.0. The kernels' metadata blocks declare the parameters, the image inputs, the
	placements, and the frames. A `KernelEffect` runs them on the CPU and on the GPU without code of its own.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Effect.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/KernelLayout.hpp>
#include <aegrip/gpu/KernelBuilds.hpp>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! One kernel, with its records as manifest parameters. */
struct CompiledKernel {
	explicit CompiledKernel(const EmbeddedKernel& kernel) : builds(kernel) {}
	KernelBuilds builds;
	KernelMetadata metadata;
	std::vector<ParameterSpec> parameters;
	const std::string& name() const noexcept { return builds.record().name; }
};

/*! The kernels of one effect, shared by every object of it. */
class KernelSet {
public:
	/*! Adds a kernel. The first one is the primary kernel. An error for a name that is taken, a metadata
	    block that does not read, and a kernel without a CPU build, which every Adobe host needs. */
	Error add(const EmbeddedKernel& kernel);
	const std::vector<std::unique_ptr<const CompiledKernel>>& kernels() const noexcept { return kernels_; }
	const CompiledKernel* find(std::string_view name) const noexcept;
	const CompiledKernel* primary() const noexcept { return kernels_.empty() ? nullptr : kernels_.front().get(); }
	/*! The parameters every kernel declares, in kernel order. Fails on a duplicate ID or key. */
	Error collectParameters(std::vector<ParameterSpec>& out) const;
	/*! Whether every kernel has a build for an API. */
	bool resolveOn(GpuApi api) const noexcept;

private:
	std::vector<std::unique_ptr<const CompiledKernel>> kernels_;
};

/*! The images an effect makes for a kernel, by the identifiers of their `imageref` values. */
using KernelImageMap = std::map<ParameterId, std::shared_ptr<ImageBuffer>>;
/*! Sets the image of an `imageref` value by its key. False when the metadata has no such value.
	@discussion The kernel gets a copy in 32-bit float RGBA with the numbers as they are. The render scale
	of the image's description gives its size where a placement shows it. Without an image the texture is
	unconnected. */
bool setKernelImage(KernelImageMap& images, const KernelMetadata& metadata, std::string_view key, const ImageBuffer& image);

/*! The effect. A subclass can override `render` to run several kernels through `dispatchKernel`, or
    `onPrepareDispatch` to adjust one dispatch. */
class KernelEffect : public Effect {
public:
	/*! Renders the primary kernel. */
	Error render(RenderContext& context) override;
	/*! Names the frames the kernels declare. An override that adds to them starts from this answer. */
	Error onFramesNeeded(Time time, const RenderSnapshot& snapshot, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled) override;
	/*! The sources, the images the kernels place, and their draw areas. */
	Error onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot, RectD& regionOfDefinition, bool& handled) override;
	/*! The part of each placed image the render shows. */
	Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled) override;
	/*! Runs one kernel over the render context. `values` replaces `kernelValues` when given. The
	    destination is the context's target. The sources are the context's inputs in clip order, with the
	    image parameters and the declared frames bound by key. */
	Error dispatchKernel(RenderContext& context, std::string_view kernel, const KernelValueMap* values = nullptr);
	/*! Sets what a kernel's `values` array declares, with `setKernelValue`, or changes the value of a
	    parameter. `values` starts with the snapshot's. The render, the regions, and the frames call it.
	    FxGrip's `shaderValuesAtTime:`. */
	virtual void onKernelValues(const CompiledKernel& kernel, const RenderSnapshot& snapshot, KernelValueMap& values);
	/*! Makes the images of a kernel's `imageref` values, with `setKernelImage`. The render calls it, and so
	    does the region of definition when a placement shows one. FxGrip's `keyedTextures:`. */
	virtual void onKernelImages(const CompiledKernel& kernel, const RenderSnapshot& snapshot, KernelImageMap& images);
	/*! The values a kernel runs with: the snapshot's, after `onKernelValues`. */
	KernelValueMap kernelValues(const CompiledKernel& kernel, const RenderSnapshot& snapshot);
	/*! Edits a dispatch before it runs. The default does nothing. */
	virtual void onPrepareDispatch(KernelDispatch& dispatch, const CompiledKernel& kernel);
	const KernelSet* kernels() const noexcept { return kernels_; }
	/*! The factory sets it on every new object. */
	void setKernels(const KernelSet* kernels) noexcept { kernels_ = kernels; }

private:
	const KernelSet* kernels_{nullptr};
};

/*! The factory: builds the manifest from a base and the kernels. */
class KernelEffectFactory : public EffectFactory {
public:
	/*! `base` carries the identity, the version, and the parameters the kernels do not declare. The
	    kernels' parameters come after them. A kernel that declares frames gives `Source` temporal access.
	    Throws where the kernels do not fit each other. */
	KernelEffectFactory(EffectManifest base, const std::vector<EmbeddedKernel>& kernels);
	const EffectManifest& manifest() const override { return manifest_; }
	const KernelSet& kernels() const noexcept { return kernels_; }

protected:
	/*! Gives a new object the kernels. A subclass calls it from `create`. */
	std::unique_ptr<Effect> finish(std::unique_ptr<KernelEffect> effect) const;

private:
	void declareFrames();
	EffectManifest manifest_;
	KernelSet kernels_;
};

/*! A factory that default-constructs a kernel effect class.

	@code
	AEGRIP_DECLARE_KERNEL(Glow);
	std::make_unique<KernelEffectFactoryFor<KernelEffect>>(glowManifest(), std::vector{AEGRIP_KERNEL(Glow)});
	@endcode */
template <typename E>
class KernelEffectFactoryFor final : public KernelEffectFactory {
public:
	using KernelEffectFactory::KernelEffectFactory;
	std::unique_ptr<Effect> create() const override { return finish(std::make_unique<E>()); }
};

AEGRIP_FXGRIP_NAMESPACE_END
