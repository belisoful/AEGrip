// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferenceEffect.hpp
	@brief The effect base that renders its source image through an inference backend, and its generator.

	Introduced in AEGrip 0.1.0. These are FxGrip's `FxGripMLImageEffect` and `FxGripMLImageGenerator`. A
	render reads the output the applied effect keeps for the frame and its source pixels, or runs the backend
	and keeps what it makes. A backend that is not ready renders the source unchanged, so a timeline stays
	usable while a model loads.

	@discussion The object works for one command, and the outputs belong to the applied effect (`kept`). Set
	the backend and the limits in the constructor or in `onCreate`, on every object alike, and share one
	backend between them:

		explicit Upscale(std::shared_ptr<InferenceBackend> model) { setInferenceBackend(std::move(model)); }

	A model reads the whole frame, so these effects ask for whole sources and render on the CPU. A manifest
	with a GPU capability makes them fail there.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Effect.hpp>
#include <aegrip/ae/features/InferencePass.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The effect. A subclass names its model's inputs, outputs, and parameters. */
class InferenceEffect : public Effect {
public:
	InferenceEffect();
	Error render(RenderContext& context) override;
	/*! All of every clip. */
	Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled) override;

	/*! The engine. Null brings the passthrough back. */
	void setInferenceBackend(std::shared_ptr<InferenceBackend> backend) { backend_ = std::move(backend); }
	/*! Never null. */
	std::shared_ptr<InferenceBackend> inferenceBackend() const;
	/*! Whether a frame's output is kept for the next render of that frame. Default true. */
	void setCacheEnabled(bool enabled) noexcept { cacheEnabled_ = enabled; }
	bool cacheEnabled() const noexcept { return cacheEnabled_; }
	InferenceCache& inferenceCache() { return pass()->cache(); }
	/*! The most bytes the disk tier keeps. Zero, the default, turns it off. It is the folder `inference` in
	    the plug-in's cache folder. */
	void setDiskCacheLimit(std::uint64_t bytes) noexcept { diskLimit_ = bytes; }
	std::uint64_t diskCacheLimit() const noexcept { return disk_ ? disk_->byteLimit() : diskLimit_; }
	/*! Sets the disk tier itself: a folder of the effect's choosing. Null takes the limit again. */
	void setDiskCache(std::shared_ptr<InferenceDiskCache> cache) { disk_ = std::move(cache); }
	/*! The disk tier, or null while it is off or no render has opened it. */
	std::shared_ptr<InferenceDiskCache> diskCache() { return pass()->diskCache(); }

	/*! The input the source goes under. */
	virtual std::string inputImageName() const { return "image"; }
	/*! The output the frame is read from. */
	virtual std::string outputImageName() const { return "image"; }
	/*! The scalar controls of a frame: a seed, a strength, a prompt. */
	virtual std::map<std::string, Value> inferenceParameters(const RenderSnapshot& snapshot) const;
	/*! What a kept frame depends on beyond its time and its source pixels: the backend's identifier, the
	    render scale, and the parameters. */
	virtual std::string cacheSignature(const RenderSnapshot& snapshot, const InferenceBackend& backend) const;

protected:
	using RequestBuilder = InferencePass::Builder;
	/*! One frame through the model: the memory cache, the disk tier, then a run. `build` fills the inputs
	    of a run. A `source` without pixels leaves the output to the time and the signature. */
	Error renderFrame(RenderContext& context, const std::shared_ptr<InferenceBackend>& backend, const std::string& signature, const ImageView& source, const RequestBuilder& build);
	/*! Copies the source to the output, or leaves the output clear without one. */
	Error showSource(RenderContext& context);
	/*! The pass of the applied effect, with this object's settings. */
	std::shared_ptr<InferencePass> pass();
	static InferencePass::Target target(const RenderContext& context);
	/*! An error for a render on a GPU. */
	static Error requireCpu(const RenderContext& context);

private:
	std::shared_ptr<InferenceBackend> backend_;
	bool cacheEnabled_{true};
	std::uint64_t diskLimit_{0};
	std::shared_ptr<InferenceDiskCache> disk_;
	Subscription atSnapshot_;
};

/*! The effect whose model makes the image from values, and reads no source. Its manifest declares
    `EffectKind::Generator`.

	@discussion A frame's output depends on its time only through the inputs and the parameters, so a model
	that varies over time takes the time from one of them. */
class InferenceGenerator : public InferenceEffect {
public:
	Error render(RenderContext& context) override;

	/*! The named inputs of a frame's request. Called once per render. */
	virtual std::map<std::string, InferenceItem> generatorInputs(const RenderSnapshot& snapshot) const;
	/*! Draws the frame while the backend is not ready, and where a run fails. The default leaves it clear. */
	virtual Error writePlaceholder(RenderContext& context);
};

AEGRIP_FXGRIP_NAMESPACE_END
