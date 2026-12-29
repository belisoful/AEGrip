// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "SmartRender.hpp"

#include "Composition.hpp"
#include "HostThreads.hpp"
#include "Params.hpp"
#include "SequenceData.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

using SharedSnapshot = std::shared_ptr<const RenderSnapshot>;

/*! The longest side of a frame on the GPU, in pixels. Metal and CUDA make no larger texture, and a layer
    in After Effects can have 30000. */
constexpr int kLongestGpuSide = 16384;

/*! Whether every frame of a render fits the GPU. */
bool fitsGpu(const RenderSnapshot& snapshot) noexcept
{
	const auto fits = [](const PixelRect& area) { return area.width() <= kLongestGpuSide && area.height() <= kLongestGpuSide; };
	return fits(snapshot.result()) && std::all_of(snapshot.layers().begin(), snapshot.layers().end(), [&](const LayerCheckout& layer) { return fits(layer.extent.available); });
}

PixelRect fromHost(const PF_LRect& rect) noexcept
{
	return {rect.left, rect.top, rect.right, rect.bottom};
}

PF_LRect toHost(const PixelRect& rect) noexcept
{
	return rect.empty() ? PF_LRect{} : PF_LRect{rect.left, rect.top, rect.right, rect.bottom};
}

BitDepth depthOfBits(short bits) noexcept
{
	return bits == 32 ? BitDepth::Float : bits == 16 ? BitDepth::UInt15 : BitDepth::UInt8;
}

RenderInfo infoOf(const PF_InData& in, const PF_PreRenderInput& input, bool gpu) noexcept
{
	RenderInfo info;
	info.time = HostTime(in.current_time, in.time_scale);
	info.frameRate = frameRate(in);
	info.duration = HostTime(in.total_time, in.time_scale);
	info.requested = fromHost(input.output_request.rect);
	info.downsample = {ratioOf(in.downsample_x), ratioOf(in.downsample_y)};
	info.layerWidth = static_cast<int>(std::ceil(static_cast<double>(in.width) * info.downsample.x));
	info.layerHeight = static_cast<int>(std::ceil(static_cast<double>(in.height) * info.downsample.y));
	info.pixelAspect = ratioOf(in.pixel_aspect_ratio);
	info.field = fieldOf(input.output_request.field);
	info.depth = depthOfBits(input.bitdepth);
	info.draft = in.quality != PF_Quality_HI;
	info.gpu = gpu;
	return info;
}

class SmartPreRenderHost final : public PreRenderHost {
public:
	SmartPreRenderHost(const RenderCall& call, const PF_PreRenderExtra& extra) : call_(call), extra_(extra) {}

	const HostProfile& profile() const noexcept override { return call_.profile; }
	Error read(const ParamSpec& spec, int index, HostTime time, ParamValue& out) override
	{
		out = checkedOutValue(call_.in, spec, index, time);
		return Error::none();
	}
	Result<PathData> readPath(const ParamSpec&, int index, HostTime time) override { return checkedOutPath(call_.in, index, time); }
	Result<LayerExtent> checkOut(const LayerCheckout& request, int index) override
	{
		// The field, the reserved words, and a later effect's need for the color under zero alpha come from
		// the host's own request.
		PF_RenderRequest wanted = extra_.input->output_request;
		wanted.rect = toHost(request.area);
		wanted.channel_mask = PF_ChannelMask_ARGB;
		if (call_.declaration.descriptor().readsTransparentPixels) {
			wanted.preserve_rgb_of_zero_alpha = TRUE;
		}
		const TimeArguments at = timeArguments(call_.in, request.time);
		PF_CheckoutResult answer{};
		if (Error error = hostError(extra_.cb->checkout_layer(call_.in.effect_ref, index, request.request.number, &wanted, at.time, at.step, at.scale, &answer), "checkout_layer")) {
			return error;
		}
		LayerExtent extent;
		extent.available = fromHost(answer.result_rect).intersect(request.area);
		extent.largest = fromHost(answer.max_result_rect);
		// A layer parameter set to None gives an answer of zeros.
		extent.connected = index == 0 || !extent.largest.empty() || answer.ref_width > 0;
		return extent;
	}
	std::optional<CompositionCamera> camera(HostTime time) override { return readCamera(call_.in, time); }
	std::vector<CompositionLight> lights(HostTime time) override { return readLights(call_.in, time); }
	std::optional<RGB> background() override { return readBackground(call_.in); }
	Error mixDependency(std::span<const std::uint8_t> bytes) override
	{
		return hostError(extra_.cb->GuidMixInPtr(call_.in.effect_ref, static_cast<A_u_long>(bytes.size()), bytes.data()), "GuidMixInPtr");
	}

private:
	const RenderCall& call_;
	const PF_PreRenderExtra& extra_;
};

class SmartRenderHost final : public RenderHost {
public:
	SmartRenderHost(const RenderCall& call, const PF_SmartRenderExtra& extra, const GpuDevice* gpu)
	: call_(call), extra_(extra), gpu_(gpu), threads_(call.in, call.profile), worlds_(call.in)
	{
	}
	~SmartRenderHost() override
	{
		for (const A_long id : checkedOut_) {
			extra_.cb->checkin_layer_pixels(call_.in.effect_ref, id);
		}
	}

	const HostProfile& profile() const noexcept override { return call_.profile; }
	Result<HostPixels> layer(const LayerCheckout& checkout) override
	{
		PF_EffectWorld* world = nullptr;
		if (Error error = hostError(extra_.cb->checkout_layer_pixels(call_.in.effect_ref, checkout.request.number, &world), "checkout_layer_pixels")) {
			return error;
		}
		checkedOut_.push_back(checkout.request.number);
		return pixelsOf(world);
	}
	Result<HostPixels> output() override
	{
		PF_EffectWorld* world = nullptr;
		if (Error error = hostError(extra_.cb->checkout_output(call_.in.effect_ref, &world), "checkout_output")) {
			return error;
		}
		return pixelsOf(world);
	}
	ThreadingService& threading() override { return threads_; }
	bool aborted() override { return threads_.aborted(); }

private:
	Result<HostPixels> pixelsOf(PF_EffectWorld* world) const
	{
		// A layer without pixels in the requested part has no world.
		if (world == nullptr || world->width <= 0 || world->height <= 0) {
			return HostPixels{};
		}
		HostPixels pixels;
		// The origin is the place of the first pixel in the layer.
		pixels.bounds = {world->origin_x, world->origin_y, world->origin_x + world->width, world->origin_y + world->height};
		pixels.rowBytes = world->rowbytes;
		PF_PixelFormat format = PF_PixelFormat_INVALID;
		if (Error error = hostError(worlds_.required().PF_GetPixelFormat(world, &format), "PF_GetPixelFormat")) {
			return error;
		}
		switch (format) {
		case PF_PixelFormat_ARGB32:
			pixels.format = PixelFormat::Argb8;
			break;
		case PF_PixelFormat_ARGB64:
			pixels.format = PixelFormat::Argb16;
			break;
		case PF_PixelFormat_ARGB128:
			pixels.format = PixelFormat::Argb32f;
			break;
		case PF_PixelFormat_GPU_BGRA128:
			pixels.format = PixelFormat::Bgra32f;
			break;
		default:
			return Error::make(ErrorCode::Format, "The effect does not support this frame format.", "the world has a pixel format AEGrip does not know").with("format", std::to_string(static_cast<long>(format)));
		}
		if ((format == PF_PixelFormat_GPU_BGRA128) != (gpu_ != nullptr)) {
			return Error::make(ErrorCode::Format, "The effect does not support this frame format.", "the frame and the render command disagree about the GPU");
		}
		if (gpu_ == nullptr) {
			pixels.data = world->data;
			return pixels;
		}
		const Suite<PF_GPUDeviceSuite1> devices(call_.in);
		if (Error error = hostError(devices.required().GetGPUWorldData(call_.in.effect_ref, world, &pixels.data), "GetGPUWorldData")) {
			return error;
		}
		pixels.api = gpu_->api;
		pixels.device = gpu_->device;
		pixels.queue = gpu_->queue;
		return pixels;
	}

	const RenderCall& call_;
	const PF_SmartRenderExtra& extra_;
	const GpuDevice* gpu_;
	HostThreads threads_;
	Suite<PF_WorldSuite2> worlds_;
	std::vector<A_long> checkedOut_;
};

void deleteSnapshot(void* data)
{
	delete static_cast<SharedSnapshot*>(data);
}

}  // namespace

Error smartPreRender(const RenderCall& call, PF_PreRenderExtra& extra)
{
	const bool gpu = extra.input->what_gpu != PF_GPU_Framework_NONE && extra.input->gpu_data != nullptr;
	const Instance instance = decodeSequenceForRender(call.in, SharedSequence(call.in, call.profile), call.declaration.descriptor().sequenceType);
	SmartPreRenderHost host(call, extra);
	Result<SharedSnapshot> snapshot = PreRender::run(call.declaration, instance, infoOf(call.in, *extra.input, gpu), host);
	if (!snapshot.ok()) {
		return snapshot.error();
	}
	PF_PreRenderOutput& output = *extra.output;
	output.result_rect = toHost(snapshot.value()->result());
	output.max_result_rect = toHost(snapshot.value()->largestResult());
	output.solid = FALSE;
	// Without this flag the host asks again for a render on the CPU.
	output.flags = gpu && fitsGpu(*snapshot.value()) ? PF_RenderOutputFlag_GPU_RENDER_POSSIBLE : 0;
	output.pre_render_data = new SharedSnapshot(std::move(snapshot.value()));
	output.delete_pre_render_data_func = &deleteSnapshot;
	return Error::none();
}

Error smartRender(const RenderCall& call, PF_SmartRenderExtra& extra)
{
	const auto* kept = static_cast<const SharedSnapshot*>(extra.input->pre_render_data);
	if (kept == nullptr || *kept == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The effect failed.", "the render has no data from the pre-render");
	}
	const auto* gpu = extra.input->what_gpu == PF_GPU_Framework_NONE ? nullptr : static_cast<const GpuDevice*>(extra.input->gpu_data);
	SmartRenderHost host(call, extra, gpu);
	return RenderFrame::run(call.declaration, **kept, host);
}

Error setUpGpuDevice(const RenderCall& call, PF_GPUDeviceSetupExtra& extra)
{
	extra.output->gpu_data = nullptr;
	const bool serves = extra.input->what_gpu == PF_GPU_Framework_METAL && KernelEngine::shared().backend(GpuApi::Metal) != nullptr;
	if (!serves || !call.declaration.flags().has(EffectFlag::GpuFloat)) {
		return Error::none();
	}
	const Suite<PF_GPUDeviceSuite1> devices(call.in);
	PF_GPUDeviceInfo info{};
	if (Error error = hostError(devices.required().GetDeviceInfo(call.in.effect_ref, extra.input->device_index, &info), "GetDeviceInfo")) {
		return error;
	}
	if (info.compatibleB == FALSE || info.command_queuePV == nullptr) {
		return Error::none();
	}
	extra.output->gpu_data = new GpuDevice{GpuApi::Metal, info.devicePV, info.command_queuePV};
	call.out.out_flags2 = PF_OutFlag2_SUPPORTS_GPU_RENDER_F32;
	return Error::none();
}

void tearDownGpuDevice(PF_GPUDeviceSetdownExtra& extra) noexcept
{
	delete static_cast<const GpuDevice*>(extra.input->gpu_data);
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
