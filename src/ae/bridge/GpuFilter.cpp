// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "GpuFilter.hpp"

#include "RenderCall.hpp"
#include "SequenceData.hpp"

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#endif

#include <charconv>
#include <cmath>
#include <cstring>
#include <mutex>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

#if defined(AEGRIP_HAS_PPRO_SDK)

namespace {

// The author's header passes Adobe's types through as these.
static_assert(sizeof(prSuiteError) == sizeof(std::int32_t) && sizeof(csSDK_int32) == sizeof(std::int32_t) && sizeof(prBool) == sizeof(std::int32_t));

// ---- errors -----------------------------------------------------------------------------------------

Error suiteError(prSuiteError code, const char* function)
{
	if (code == suiteError_NoError) {
		return Error::none();
	}
	const ErrorCode kind = code == suiteError_OutOfMemory ? ErrorCode::Memory : ErrorCode::HostCall;
	return Error::make(kind, "The application reported an error.", function).with("suite error", std::to_string(static_cast<std::uint32_t>(code)));
}

void requireSuite(prSuiteError code, const char* function)
{
	if (code != suiteError_NoError) {
		throw AEGripException(suiteError(code, function));
	}
}

prSuiteError suiteCodeOf(const Error& error) noexcept
{
	switch (error.code()) {
	case ErrorCode::None:
		return suiteError_NoError;
	case ErrorCode::Memory:
		return suiteError_OutOfMemory;
	case ErrorCode::Cancelled:
		return suiteError_RenderedFrameCanceled;
	default:
		return suiteError_Fail;
	}
}

/*! Runs one of the filter's functions. No exception leaves it. */
template <typename Work>
prSuiteError guarded(const Work& work) noexcept
{
	Error error;
	try {
		error = work();
	} catch (...) {
		error = caught();
	}
	if (error && !error.isCancellation()) {
		try {
			systemLog().error("The GPU filter failed: " + error.describe());
		} catch (...) {
			return suiteCodeOf(error);
		}
	}
	return suiteCodeOf(error);
}

Error refusal(std::string why)
{
	return Error::make(ErrorCode::Unsupported, "The effect cannot render on this device.", std::move(why));
}

// ---- instance ---------------------------------------------------------------------------------------

SPBasicSuite* basicSuite(piSuitesPtr suites) noexcept
{
	return suites == nullptr || suites->utilFuncs == nullptr ? nullptr : suites->utilFuncs->getSPBasicSuite();
}

/*! What the filter keeps for an instance of the host. It does not change, and several threads can
    render with it. */
struct FilterInstance {
	FilterInstance(std::shared_ptr<const EffectDeclaration> effect, const PrGPUFilterInstance& host)
	: declaration(std::move(effect)), profile(HostProfile::forHost(HostProfile::kPremiereProId, {})), basic(basicSuite(host.piSuites)), devices(basic), frames(basic), segments(basic), memory(basic),
	  node(host.inNodeID), deviceIndex(host.inDeviceIndex)
	{
		requireSuite(Suite<PrSDKTimeSuite>(basic).required().GetTicksPerSecond(&ticksPerSecond), "GetTicksPerSecond");
		static_cast<void>(frames.required());
		static_cast<void>(memory.required());
		shared.emplace(basic, effectNumber());
		if (declaration->descriptor().sequenceType == nullptr) {
			own.emplace(Instance::create(nullptr));
		}
	}

	/*! The number the software path gets from its own suite. */
	std::optional<EffectNumber> effectNumber() const
	{
		PrMemoryPtr text = nullptr;
		if (segments.required().GetNodeProperty(node, kVideoSegmentProperty_Effect_RuntimeInstanceID, &text) != suiteError_NoError || text == nullptr) {
			return std::nullopt;
		}
		EffectNumber number = 0;
		const char* end = text + std::strlen(text);
		const bool isNumber = std::from_chars(text, end, number).ec == std::errc();
		memory->PrDisposePtr(text);
		return isNumber ? std::optional(number) : std::nullopt;
	}
	PrParam param(int index, PrTime time) const
	{
		PrParam out{};
		requireSuite(segments.required().GetParam(node, index, time, &out), "GetParam");
		return out;
	}
	/*! Runs work with the sequence data as it is now. */
	template <typename Work>
	auto withInstance(const Work& work) const
	{
		if (const SharedBytes bytes = shared->read()) {
			return work(decodeSequence(*bytes, declaration->descriptor().sequenceType));
		}
		if (!own) {
			throw AEGripException(refusal("the effect's sequence data is out of reach"));
		}
		return work(*own);
	}

	std::shared_ptr<const EffectDeclaration> declaration;
	HostProfile profile;
	SPBasicSuite* basic;
	Suite<PrSDKGPUDeviceSuite> devices;
	Suite<PrSDKPPixSuite> frames;
	Suite<PrSDKVideoSegmentSuite> segments;
	Suite<PrSDKMemoryManagerSuite> memory;
	std::optional<SharedSequence> shared;
	/*! Stands in for the shared instance of an effect without sequence data where none is in reach. */
	std::optional<Instance> own;
	csSDK_int32 node;
	csSDK_uint32 deviceIndex;
	GpuDevice device;
	PrTime ticksPerSecond{0};
};

const FilterInstance& instanceOf(const PrGPUFilterInstance* host)
{
	if (host == nullptr || host->ioPrivatePluginData == nullptr) {
		throw AEGripException(Error::make(ErrorCode::WrongPhase, "The effect failed.", "the host uses an instance that CreateInstance did not make"));
	}
	return *static_cast<const FilterInstance*>(host->ioPrivatePluginData);
}

// ---- values -----------------------------------------------------------------------------------------

/*! The number a value holds. Adobe packs the structure to 4 bytes, so its members are copied and never
    bound to a reference. */
std::optional<double> numberIn(const PrParam& param) noexcept
{
	switch (param.mType) {
	case kPrParamType_Int8:
		return param.mInt8;
	case kPrParamType_Int16:
		return param.mInt16;
	case kPrParamType_Int32:
		return param.mInt32;
	case kPrParamType_Int64:
		return static_cast<double>(param.mInt64);
	case kPrParamType_Float32:
		return param.mFloat32;
	case kPrParamType_Float64:
		return double{param.mFloat64};
	case kPrParamType_Bool:
		return param.mBool != 0 ? 1.0 : 0.0;
	default:
		return std::nullopt;
	}
}

/*! A value of the segment suite. Adobe documents the numbers and the points, whose coordinates are
    parts of the frame's size. It does not document a color, so an effect with one renders in software. */
Result<ParamValue> valueOf(const FilterInstance& filter, const ParamSpec& spec, const PrParam& param, Point2D layerSize)
{
	const auto unknown = [&] {
		return refusal("the host states a parameter in a form AEGrip does not know").with("parameter", spec.name).with("form", std::to_string(static_cast<int>(param.mType)));
	};
	switch (spec.type) {
	case ParamType::FloatSlider:
	case ParamType::Angle:
	case ParamType::Checkbox:
	case ParamType::Popup: {
		const std::optional<double> number = numberIn(param);
		return number ? Result<ParamValue>(ParamValue{Value(*number), nullptr}) : Result<ParamValue>(unknown());
	}
	case ParamType::Point:
		if (param.mType != kPrParamType_Point) {
			return unknown();
		}
		return ParamValue{Value(Point2D{param.mPoint.x * layerSize.x, param.mPoint.y * layerSize.y}), nullptr};
	case ParamType::Arbitrary: {
		if (param.mType != kPrParamType_PrMemoryPtr || param.mMemoryPtr == nullptr) {
			return unknown();
		}
		// The bytes are what the effect's own flatten callback wrote.
		const auto* bytes = reinterpret_cast<const std::uint8_t*>(param.mMemoryPtr);
		Result<std::shared_ptr<void>> value = spec.arbitrary->unflatten({bytes, filter.memory->GetPtrSize(param.mMemoryPtr)});
		if (!value.ok()) {
			return Error(value.error()).with("parameter", spec.name);
		}
		return ParamValue{{}, value.value()};
	}
	default:
		return unknown();
	}
}

// ---- render -----------------------------------------------------------------------------------------

/*! A GPU frame needs no loop on the CPU. */
class OneThread final : public ThreadingService {
public:
	unsigned cpuCount() override { return 1; }
	Error parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work) override
	{
		for (unsigned index = 0; index < count; ++index) {
			work(index, count);
		}
		return Error::none();
	}
	bool isSpawnedThread() override { return false; }
};

/*! A frame of the host as AEGrip takes it. A null handle has no pixels. */
HostPixels pixelsOf(const FilterInstance& filter, PPixHand frame)
{
	HostPixels pixels;
	if (frame == nullptr) {
		return pixels;
	}
	prRect bounds{};
	csSDK_int32 rowBytes = 0;
	PrPixelFormat format = PrPixelFormat_Invalid;
	requireSuite(filter.frames->GetBounds(frame, &bounds), "GetBounds");
	requireSuite(filter.frames->GetRowBytes(frame, &rowBytes), "GetRowBytes");
	requireSuite(filter.frames->GetPixelFormat(frame, &format), "GetPixelFormat");
	requireSuite(filter.devices->GetGPUPPixData(frame, &pixels.data), "GetGPUPPixData");
	if (format == PrPixelFormat_GPU_BGRA_4444_32f) {
		pixels.format = PixelFormat::Bgra32f;
	} else if (format == PrPixelFormat_GPU_BGRA_4444_16f) {
		pixels.format = PixelFormat::Bgra16f;
	} else {
		throw AEGripException(Error::make(ErrorCode::Format, "The effect does not support this frame format.", "the GPU frame has a pixel format AEGrip does not know").with("format", std::to_string(static_cast<long>(format))));
	}
	pixels.bounds = {0, 0, bounds.right - bounds.left, bounds.bottom - bounds.top};
	pixels.rowBytes = rowBytes;
	pixels.api = filter.device.api;
	pixels.device = filter.device.device;
	pixels.queue = filter.device.queue;
	return pixels;
}

/*! The field a render asks for. The host states the order of the two fields and which one it wants. */
Field fieldOf(const PrGPUFilterRenderParams& render) noexcept
{
	const bool upperFirst = render.inRenderFieldType == prFieldsUpperFirst;
	if ((!upperFirst && render.inRenderFieldType != prFieldsLowerFirst) || (render.inRenderField != pmFieldDisplay_ShowFirstField && render.inRenderField != pmFieldDisplay_ShowSecondField)) {
		return Field::None;
	}
	return upperFirst == (render.inRenderField == pmFieldDisplay_ShowFirstField) ? Field::Upper : Field::Lower;
}

/*! A frame the filter reads beside the current one. */
struct OtherFrame {
	csSDK_int32 track{0};
	PrTime sequenceTime{0};
};

/*! Both sides of a render. The host asks for the other frames before it has any, so `preRender` runs
    once for that question, without frames, and once for the render. */
class GpuFilterHost final : public PreRenderHost, public RenderHost {
public:
	/*! `frames` is empty for the question. */
	GpuFilterHost(const FilterInstance& filter, const PrGPUFilterRenderParams& render, std::vector<HostPixels> frames) : filter_(filter), render_(render), frames_(std::move(frames))
	{
		size_ = frames_.empty() ? PixelRect{0, 0, static_cast<int>(render.inRenderWidth), static_cast<int>(render.inRenderHeight)} : frames_.front().bounds;
	}

	RenderInfo info() const
	{
		RenderInfo info;
		info.time = now();
		if (render_.inRenderTicksPerFrame > 0) {
			const std::int64_t common = std::gcd<std::int64_t, std::int64_t>(filter_.ticksPerSecond, render_.inRenderTicksPerFrame);
			info.frameRate = {filter_.ticksPerSecond / common, render_.inRenderTicksPerFrame / common};
		}
		info.requested = size_;
		info.layerWidth = size_.width();
		info.layerHeight = size_.height();
		info.downsample = {scaleOf(render_.inDownsampleFactorX), scaleOf(render_.inDownsampleFactorY)};
		if (render_.inRenderPARNum > 0 && render_.inRenderPARDen > 0) {
			info.pixelAspect = static_cast<double>(render_.inRenderPARNum) / static_cast<double>(render_.inRenderPARDen);
		}
		info.field = fieldOf(render_);
		info.depth = frames_.empty() ? BitDepth::Float : depthOf(frames_.front().format);
		info.draft = render_.inQuality <= kPrRenderQuality_Low;
		info.gpu = true;
		return info;
	}
	const std::vector<OtherFrame>& others() const noexcept { return others_; }
	void setOutput(const HostPixels& output) noexcept { output_ = output; }

	const HostProfile& profile() const noexcept override { return filter_.profile; }
	Error read(const ParamSpec& spec, int index, HostTime time, ParamValue& out) override
	{
		// The segment suite does not count the input layer (Q-PPRO-002).
		Result<ParamValue> value = valueOf(filter_, spec, filter_.param(index - 1, ticksAt(time)), {static_cast<double>(size_.width()), static_cast<double>(size_.height())});
		if (!value.ok()) {
			return value.error();
		}
		out = std::move(value.value());
		return Error::none();
	}
	Result<LayerExtent> checkOut(const LayerCheckout& request, int index) override
	{
		OtherFrame frame{0, render_.inSequenceTime + (ticksAt(request.time) - render_.inClipTime)};
		if (index != 0) {
			// A layer parameter names a track (Q-PPRO-022).
			const std::optional<double> track = numberIn(filter_.param(index - 1, render_.inClipTime));
			if (!track) {
				return refusal("the host states a layer in a form AEGrip does not know");
			}
			frame.track = static_cast<csSDK_int32>(*track);
			if (frame.track == PF_LayerDefault_NONE) {
				return LayerExtent{};
			}
			frame.track = frame.track == PF_LayerDefault_MYSELF ? 0 : frame.track;
		}
		std::size_t place = 0;
		if (frame.track != 0 || frame.sequenceTime != render_.inSequenceTime) {
			others_.push_back(frame);
			// The current frame comes first, and the others follow in the order they were asked for.
			place = others_.size();
		}
		LayerExtent extent;
		extent.largest = size_;
		if (!frames_.empty()) {
			if (place >= frames_.size()) {
				return Error::make(ErrorCode::HostCall, "The application sent an incomplete request.", "the host did not deliver a frame the effect asked for");
			}
			extent.largest = frames_[place].bounds;
			layers_.emplace_back(request.request, frames_[place]);
		}
		extent.available = extent.largest.intersect(request.area);
		extent.connected = !extent.largest.empty();
		return extent;
	}
	Error mixDependency(std::span<const std::uint8_t>) override { return Error::none(); }

	Result<HostPixels> layer(const LayerCheckout& checkout) override
	{
		for (const auto& [request, pixels] : layers_) {
			if (request == checkout.request) {
				return pixels;
			}
		}
		return HostPixels{};
	}
	Result<HostPixels> output() override { return output_; }
	ThreadingService& threading() override { return thread_; }
	// The host gives a GPU filter no way to ask.
	bool aborted() override { return false; }

private:
	HostTime now() const noexcept { return {render_.inClipTime, filter_.ticksPerSecond}; }
	PrTime ticksAt(HostTime time) const noexcept
	{
		const std::optional<HostTime> exact = time.atScale(filter_.ticksPerSecond);
		return exact ? exact->value() : static_cast<PrTime>(std::llround(time.seconds() * static_cast<double>(filter_.ticksPerSecond)));
	}
	/*! Adobe names the factor and not its direction: 0.5 and 2 both mean half. */
	static double scaleOf(float factor) noexcept { return !(factor > 0) ? 1.0 : factor > 1 ? 1.0 / static_cast<double>(factor) : static_cast<double>(factor); }

	const FilterInstance& filter_;
	const PrGPUFilterRenderParams& render_;
	std::vector<HostPixels> frames_;
	PixelRect size_;
	HostPixels output_;
	std::vector<OtherFrame> others_;
	std::vector<std::pair<LayerRequest, HostPixels>> layers_;
	OneThread thread_;
};

Result<std::shared_ptr<const RenderSnapshot>> preRender(const FilterInstance& filter, GpuFilterHost& host)
{
	return filter.withInstance([&](const Instance& instance) { return PreRender::run(*filter.declaration, instance, host.info(), host); });
}

/*! Makes a new frame transparent black where the effect does not write. */
Error clearUnlessFilled(const HostPixels& output, const PixelRect& written)
{
	if (written == output.bounds) {
		return Error::none();
	}
#if defined(AEGRIP_HAS_METAL)
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::forQueue(output.queue);
	if (context != nullptr) {
		metal::MetalCommandBuffer commands = context->commandBuffer();
		const std::size_t size = static_cast<std::size_t>(output.rowBytes) * static_cast<std::size_t>(output.bounds.height());
		if (Error error = commands.fill(output.data, 0, size, 0)) {
			return error;
		}
		return commands.commit();
	}
#endif
	return refusal("no backend clears the frame");
}

// ---- the filter's functions -------------------------------------------------------------------------

/*! The effect of this binary, from the filter's start to its end. */
struct CurrentEffect {
	std::mutex mutex;
	std::shared_ptr<const EffectDeclaration> declaration;

	std::shared_ptr<const EffectDeclaration> get()
	{
		const std::lock_guard lock(mutex);
		return declaration;
	}
	void set(std::shared_ptr<const EffectDeclaration> next)
	{
		const std::lock_guard lock(mutex);
		declaration.swap(next);
	}
};

CurrentEffect& currentEffect()
{
	static CurrentEffect current;
	return current;
}

Error create(PrGPUFilterInstance& host)
{
	host.ioPrivatePluginData = nullptr;
	std::shared_ptr<const EffectDeclaration> effect = currentEffect().get();
	if (effect == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The effect failed.", "the filter has no effect");
	}
	auto filter = std::make_unique<FilterInstance>(std::move(effect), host);
	PrGPUDeviceInfo device{};
	requireSuite(filter->devices.required().GetDeviceInfo(kPrSDKGPUDeviceSuiteVersion, filter->deviceIndex, &device), "GetDeviceInfo");
	if (device.outDeviceFramework != PrGPUDeviceFramework_Metal || device.outMeetsMinimumRequirementsForAcceleration == kPrFalse || device.outCommandQueueHandle == nullptr ||
	    KernelEngine::shared().backend(GpuApi::Metal) == nullptr) {
		return refusal("AEGrip serves no such device");
	}
	filter->device = {GpuApi::Metal, device.outDeviceHandle, device.outCommandQueueHandle};

	// A difference here shifts every index, so the values would belong to other parameters.
	const ParamTable& params = filter->declaration->params();
	csSDK_int32 count = 0;
	requireSuite(filter->segments->GetParamCount(filter->node, &count), "GetParamCount");
	if (count != params.hostCount() - 1) {
		return refusal("the host counts other parameters than the effect declared").with("count", std::to_string(count));
	}
	for (const ParamSpec& spec : params.specs()) {
		if (spec.hasValue() && spec.isOfferedBy(filter->profile)) {
			const Result<ParamValue> value = valueOf(*filter, spec, filter->param(params.gpuFilterIndexOf(spec.id), 0), {1, 1});
			if (!value.ok()) {
				return value.error();
			}
		}
	}
	filter->withInstance([](const Instance&) {});
	host.outIsRealtime = kPrTrue;
	host.ioPrivatePluginData = filter.release();
	return Error::none();
}

prSuiteError createInstance(PrGPUFilterInstance* host) noexcept
{
	return host == nullptr ? suiteError_InvalidParms : guarded([&] { return create(*host); });
}

prSuiteError disposeInstance(PrGPUFilterInstance* host) noexcept
{
	if (host != nullptr) {
		// The structure is packed to 4 bytes, so no reference binds to its member.
		void* const own = host->ioPrivatePluginData;
		host->ioPrivatePluginData = nullptr;
		delete static_cast<FilterInstance*>(own);
	}
	return suiteError_NoError;
}

prSuiteError getFrameDependencies(PrGPUFilterInstance* instance, const PrGPUFilterRenderParams* render, csSDK_int32* index, PrGPUFilterFrameDependency* out) noexcept
{
	bool answered = false;
	const prSuiteError code = guarded([&] {
		const FilterInstance& filter = instanceOf(instance);
		GpuFilterHost host(filter, *render, {});
		const auto snapshot = preRender(filter, host);
		if (!snapshot.ok()) {
			return snapshot.error();
		}
		const auto count = static_cast<csSDK_int32>(host.others().size());
		if (*index < 0 || *index >= count) {
			return Error::none();
		}
		const OtherFrame& frame = host.others()[static_cast<std::size_t>(*index)];
		out->outDependencyType = PrGPUDependency_InputFrame;
		out->outTrackID = frame.track;
		out->outSequenceTime = frame.sequenceTime;
		answered = true;
		// The host asks again while the index rises.
		if (*index + 1 < count) {
			++*index;
		}
		return Error::none();
	});
	return code == suiteError_NoError && !answered ? suiteError_NotImplemented : code;
}

prSuiteError precompute(PrGPUFilterInstance*, const PrGPUFilterRenderParams*, csSDK_int32, PPixHand) noexcept
{
	return suiteError_NotImplemented;
}

Error renderFrame(const FilterInstance& filter, const PrGPUFilterRenderParams& render, std::span<const PPixHand> inputs, PPixHand& out)
{
	std::vector<HostPixels> frames;
	for (const PPixHand input : inputs) {
		frames.push_back(pixelsOf(filter, input));
	}
	if (frames.empty() || frames.front().bounds.empty()) {
		return Error::make(ErrorCode::HostCall, "The application sent an incomplete request.", "the render has no input frame");
	}
	const HostPixels input = frames.front();
	GpuFilterHost host(filter, render, std::move(frames));
	const Result<std::shared_ptr<const RenderSnapshot>> snapshot = preRender(filter, host);
	if (!snapshot.ok()) {
		return snapshot.error();
	}
	/*! Frees the new frame unless the host gets it. */
	struct NewFrame {
		const PrSDKPPixSuite& suite;
		PPixHand frame{nullptr};
		~NewFrame()
		{
			if (frame != nullptr) {
				suite.Dispose(frame);
			}
		}
	} made{*filter.frames.operator->()};
	const PrPixelFormat format = input.format == PixelFormat::Bgra16f ? PrPixelFormat_GPU_BGRA_4444_16f : PrPixelFormat_GPU_BGRA_4444_32f;
	requireSuite(filter.devices->CreateGPUPPix(filter.deviceIndex, format, input.bounds.width(), input.bounds.height(), static_cast<int>(render.inRenderPARNum), static_cast<int>(render.inRenderPARDen),
	                                           render.inRenderFieldType, &made.frame),
	             "CreateGPUPPix");
	const HostPixels output = pixelsOf(filter, made.frame);
	if (Error error = clearUnlessFilled(output, snapshot.value()->result())) {
		return error;
	}
	host.setOutput(output);
	if (Error error = RenderFrame::run(*filter.declaration, *snapshot.value(), host)) {
		return error;
	}
	out = std::exchange(made.frame, nullptr);
	return Error::none();
}

prSuiteError render(PrGPUFilterInstance* instance, const PrGPUFilterRenderParams* render, const PPixHand* frames, csSDK_size_t count, PPixHand* out) noexcept
{
	return guarded([&] { return renderFrame(instanceOf(instance), *render, {frames, static_cast<std::size_t>(count)}, *out); });
}

}  // namespace

std::int32_t answerGpuFilterEntry(const GpuFilterEntry& entry, const std::function<std::shared_ptr<const EffectDeclaration>()>& declared) noexcept
{
	if (!entry.startup) {
		currentEffect().set(nullptr);
		return suiteError_NoError;
	}
	auto* filter = static_cast<PrGPUFilter*>(entry.filter);
	auto* info = static_cast<PrGPUFilterInfo*>(entry.info);
	// A binary holds one effect. A host that asks for a second filter gets no answer.
	if (filter == nullptr || info == nullptr || entry.index == nullptr || *entry.index != 0) {
		return suiteError_InvalidParms;
	}
	return guarded([&] {
		std::shared_ptr<const EffectDeclaration> effect = declared();
		if (!effect->descriptor().rendersOnGpu) {
			return refusal("the effect renders in software");
		}
		if (effect->descriptor().readsClip) {
			return refusal("the filter has no function for the clip the effect reads");
		}
		currentEffect().set(std::move(effect));
		// The structures are packed, so none of their members gives out its address here.
		const PrGPUFilter functions{&createInstance, &disposeInstance, &getFrameDependencies, &precompute, &render};
		std::memcpy(filter, &functions, sizeof functions);
		// An empty match name stands for the effect of this binary.
		info->outInterfaceVersion = PrSDKGPUFilterInterfaceVersion;
		info->outMatchName = {};
		return Error::none();
	});
}

#else

std::int32_t answerGpuFilterEntry(const GpuFilterEntry&, const std::function<std::shared_ptr<const EffectDeclaration>()>&) noexcept
{
	// Premiere Pro's `suiteError_NotImplemented`, whose header this build does not have.
	return static_cast<std::int32_t>(0x80000004u);
}

#endif

}  // namespace bridge

AEGRIP_NAMESPACE_END
