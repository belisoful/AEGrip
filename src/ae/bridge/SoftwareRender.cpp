// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "SoftwareRender.hpp"

#include "Clip.hpp"
#include "HostThreads.hpp"
#include "Params.hpp"
#include "SequenceData.hpp"

#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

/*! A world as AEGrip takes a frame: from the first row in memory with a positive distance between rows,
    and with the first pixel at the origin of the layer. */
Result<HostPixels> pixelsOf(const PF_PixelFormatSuite1& formats, const PF_EffectWorld& world, RowOrder firstRow)
{
	HostPixels pixels;
	if (world.data == nullptr || world.width <= 0 || world.height <= 0) {
		return pixels;
	}
	PrPixelFormat format = PrPixelFormat_Invalid;
	// The function reads the world, though its argument is not constant.
	if (Error error = hostError(formats.GetPixelFormat(const_cast<PF_EffectWorld*>(&world), &format), "GetPixelFormat")) {
		return error;
	}
	switch (format) {
	case PrPixelFormat_BGRA_4444_8u:
		pixels.format = PixelFormat::Bgra8;
		break;
	case PrPixelFormat_BGRA_4444_32f:
		pixels.format = PixelFormat::Bgra32f;
		break;
	case PrPixelFormat_ARGB_4444_8u:
		pixels.format = PixelFormat::Argb8;
		break;
	case PrPixelFormat_ARGB_4444_32f:
		pixels.format = PixelFormat::Argb32f;
		break;
	default:
		return Error::make(ErrorCode::Format, "The effect does not support this frame format.", "the world has a pixel format AEGrip did not ask for").with("format", std::to_string(static_cast<long>(format)));
	}
	pixels.bounds = {0, 0, world.width, world.height};
	pixels.data = world.data;
	pixels.rowBytes = world.rowbytes;
	pixels.rows = firstRow;
	if (world.rowbytes < 0) {
		// The world starts at its last row in memory.
		pixels.data = reinterpret_cast<std::uint8_t*>(world.data) + static_cast<std::ptrdiff_t>(world.rowbytes) * (world.height - 1);
		pixels.rowBytes = -pixels.rowBytes;
		pixels.rows = firstRow == RowOrder::TopFirst ? RowOrder::BottomFirst : RowOrder::TopFirst;
	}
	return pixels;
}

/*! Both sides of a render in one command. */
class SoftwareHost final : public PreRenderHost, public RenderHost {
public:
	SoftwareHost(const RenderCall& call, PF_ParamDef** params, const HostPixels& output, const PF_PixelFormatSuite1& formats)
	: call_(call), params_(params), output_(output), formats_(formats), threads_(call.in, call.profile)
	{
	}
	~SoftwareHost() override
	{
		for (PF_ParamDef& def : checkedOut_) {
			call_.in.inter.checkin_param(call_.in.effect_ref, &def);
		}
	}
	SoftwareHost(const SoftwareHost&) = delete;
	SoftwareHost& operator=(const SoftwareHost&) = delete;

	/*! Takes the layer the effect is on. */
	Error open()
	{
		if (params_ == nullptr || params_[0] == nullptr) {
			return Error::make(ErrorCode::HostCall, "The application sent an incomplete request.", "the render has no parameters");
		}
		Result<HostPixels> input = pixelsOf(formats_, params_[0]->u.ld, call_.profile.softwareRows());
		if (!input.ok()) {
			return input.error();
		}
		input_ = input.value();
		return Error::none();
	}
	RenderInfo info() const
	{
		const PF_InData& in = call_.in;
		RenderInfo info;
		info.time = HostTime(in.current_time, in.time_scale);
		info.frameRate = frameRate(in);
		info.duration = HostTime(in.total_time, in.time_scale);
		info.requested = output_.bounds;
		info.layerWidth = input_.bounds.empty() ? output_.bounds.width() : input_.bounds.width();
		info.layerHeight = input_.bounds.empty() ? output_.bounds.height() : input_.bounds.height();
		info.downsample = {ratioOf(in.downsample_x), ratioOf(in.downsample_y)};
		info.pixelAspect = ratioOf(in.pixel_aspect_ratio);
		info.field = fieldOf(in.field);
		if (isHalfHeight()) {
			info.downsample.y /= 2;
		}
		info.depth = depthOf(output_.format);
		info.draft = in.quality != PF_Quality_HI;
		return info;
	}

	const HostProfile& profile() const noexcept override { return call_.profile; }
	Error read(const ParamSpec& spec, int index, HostTime time, ParamValue& out) override
	{
		out = isNow(time) ? valueOf(call_.in, spec, *params_[index]) : checkedOutValue(call_.in, spec, index, time);
		// The host states a point in the pixels of the whole frame.
		if (const Point2D* point = out.value.tryAs<Point2D>(); point != nullptr && isHalfHeight()) {
			out.value = Value(Point2D{point->x, point->y / 2});
		}
		return Error::none();
	}
	Result<LayerExtent> checkOut(const LayerCheckout& request, int index) override
	{
		HostPixels pixels = input_;
		if (index != 0 || !isNow(request.time)) {
			PF_ParamDef& def = checkedOut_.emplace_back();
			const TimeArguments at = timeArguments(call_.in, request.time);
			if (Error error = hostError(call_.in.inter.checkout_param(call_.in.effect_ref, index, at.time, at.step, at.scale, &def), "checkout_param")) {
				checkedOut_.pop_back();
				return error;
			}
			Result<HostPixels> found = pixelsOf(formats_, def.u.ld, call_.profile.softwareRows());
			if (!found.ok()) {
				return found.error();
			}
			pixels = found.value();
		}
		layers_[request.request] = pixels;
		LayerExtent extent;
		extent.largest = pixels.bounds;
		extent.available = pixels.bounds.intersect(request.area);
		// A layer parameter set to None gives a world without pixels.
		extent.connected = index == 0 || !pixels.bounds.empty();
		return extent;
	}
	std::optional<ClipInfo> clip() override { return clipInfo(call_.in, call_.profile); }
	Error mixDependency(std::span<const std::uint8_t>) override { return Error::none(); }

	Result<HostPixels> layer(const LayerCheckout& checkout) override { return layers_.at(checkout.request); }
	Result<HostPixels> output() override { return output_; }
	ThreadingService& threading() override { return threads_; }
	bool aborted() override { return threads_.aborted(); }

private:
	bool isNow(HostTime time) const noexcept { return time == HostTime(call_.in.current_time, call_.in.time_scale); }
	/*! Whether the worlds hold one field. In 8-bit ARGB the host gives whole frames as After Effects
	    does, so the size decides. */
	bool isHalfHeight() const noexcept
	{
		const double whole = std::ceil(static_cast<double>(call_.in.height) * ratioOf(call_.in.downsample_y));
		return fieldOf(call_.in.field) != Field::None && output_.bounds.height() <= std::ceil(whole / 2);
	}

	const RenderCall& call_;
	PF_ParamDef** params_;
	const HostPixels output_;
	const PF_PixelFormatSuite1& formats_;
	HostThreads threads_;
	HostPixels input_;
	/*! The host gets the address of a definition back, so none moves. */
	std::deque<PF_ParamDef> checkedOut_;
	std::map<LayerRequest, HostPixels> layers_;
};

/*! Makes everything outside a part of a frame transparent black. */
void clearOutside(const HostPixels& pixels, const PixelRect& part)
{
	const PixelRect& all = pixels.bounds;
	const PixelRect kept = all.intersect(part);
	const std::size_t pixel = pixelBytesOf(pixels.format);
	for (int row = 0; row < all.height() && kept != all; ++row) {
		auto* memory = static_cast<std::uint8_t*>(pixels.data) + row * pixels.rowBytes;
		const int y = pixels.rows == RowOrder::TopFirst ? row : all.height() - 1 - row;
		const bool holdsPart = y >= kept.top && y < kept.bottom;
		const int left = holdsPart ? kept.left : all.width();
		std::memset(memory, 0, static_cast<std::size_t>(left) * pixel);
		if (holdsPart) {
			std::memset(memory + static_cast<std::size_t>(kept.right) * pixel, 0, static_cast<std::size_t>(all.width() - kept.right) * pixel);
		}
	}
}

}  // namespace

void registerPixelFormats(const PF_InData& in, const EffectDescriptor& effect)
{
	const Suite<PF_PixelFormatSuite1> suite(in);
	const PF_PixelFormatSuite1& formats = suite.required();
	require(formats.ClearSupportedPixelFormats(in.effect_ref), "ClearSupportedPixelFormats");
	if (effect.depth == DeepestDepth::Float) {
		require(formats.AddSupportedPixelFormat(in.effect_ref, PrPixelFormat_BGRA_4444_32f), "AddSupportedPixelFormat");
	}
	require(formats.AddSupportedPixelFormat(in.effect_ref, PrPixelFormat_BGRA_4444_8u), "AddSupportedPixelFormat");
	// Without this call another layer comes in 8-bit ARGB, whatever the format of the render is.
	const Suite<PF_UtilitySuite4> utility(in);
	if (utility) {
		require(utility->EffectWantsCheckedOutFramesToMatchRenderPixelFormat(in.effect_ref), "EffectWantsCheckedOutFramesToMatchRenderPixelFormat");
	}
	if (effect.readsClip) {
		dependOnClipName(in);
	}
}

Error softwareRender(const RenderCall& call, PF_ParamDef** params, PF_LayerDef* output)
{
	if (!call.profile.supports(Capability::PixelFormatSuite)) {
		return Error::make(ErrorCode::Unsupported, "This application is not supported.", "the host asks for a render without the smart render commands");
	}
	const Suite<PF_PixelFormatSuite1> formats(call.in);
	Result<HostPixels> pixels = output == nullptr ? Result<HostPixels>(HostPixels{}) : pixelsOf(formats.required(), *output, call.profile.softwareRows());
	if (!pixels.ok()) {
		return pixels.error();
	}
	if (pixels.value().bounds.empty()) {
		return Error::none();
	}
	SoftwareHost host(call, params, pixels.value(), formats.required());
	if (Error error = host.open()) {
		return error;
	}
	const Instance instance = decodeSequence(call.in, SharedSequence(call.in, call.profile), call.declaration.descriptor().sequenceType);
	const Result<std::shared_ptr<const RenderSnapshot>> snapshot = PreRender::run(call.declaration, instance, host.info(), host);
	if (!snapshot.ok()) {
		return snapshot.error();
	}
	// After Effects learns the result's place. This host shows the whole frame.
	clearOutside(pixels.value(), snapshot.value()->result());
	return RenderFrame::run(call.declaration, *snapshot.value(), host);
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
