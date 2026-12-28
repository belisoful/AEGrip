// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// A log around the functions of Premiere Pro's GPU filter.
#include "ProbeModule.hpp"

#include <atomic>
#include <cstring>
#include <string>

namespace probe {

#if defined(AEGRIP_HAS_PPRO_SDK)

namespace {

/*! AEGrip's functions. Written once, when the filter starts, before the host has any instance. */
PrGPUFilter answering{};
std::atomic<int> rendering{0};
std::atomic<int> lastRender{0};

/*! The suites of an instance. */
class Suites {
public:
	explicit Suites(const PrGPUFilterInstance& instance) : basic_(instance.piSuites == nullptr || instance.piSuites->utilFuncs == nullptr ? nullptr : instance.piSuites->utilFuncs->getSPBasicSuite())
	{
		segments = static_cast<const PrSDKVideoSegmentSuite*>(acquireSuite(basic_, kPrSDKVideoSegmentSuite, kPrSDKVideoSegmentSuiteVersion));
		if (segments != nullptr) {
			version_ = kPrSDKVideoSegmentSuiteVersion;
		} else {
			segments = static_cast<const PrSDKVideoSegmentSuite*>(acquireSuite(basic_, kPrSDKVideoSegmentSuite, version_));
		}
		memory = static_cast<const PrSDKMemoryManagerSuite*>(acquireSuite(basic_, kPrSDKMemoryManagerSuite, kPrSDKMemoryManagerSuiteVersion));
		frames = static_cast<const PrSDKPPixSuite*>(acquireSuite(basic_, kPrSDKPPixSuite, kPrSDKPPixSuiteVersion));
	}
	~Suites()
	{
		if (segments != nullptr) {
			releaseSuite(basic_, kPrSDKVideoSegmentSuite, version_);
		}
		if (memory != nullptr) {
			releaseSuite(basic_, kPrSDKMemoryManagerSuite, kPrSDKMemoryManagerSuiteVersion);
		}
		if (frames != nullptr) {
			releaseSuite(basic_, kPrSDKPPixSuite, kPrSDKPPixSuiteVersion);
		}
	}
	Suites(const Suites&) = delete;
	Suites& operator=(const Suites&) = delete;
	/*! Whether the suite has the functions that came after the version AEGrip uses. */
	bool isNewest() const noexcept { return version_ == kPrSDKVideoSegmentSuiteVersion; }

	const PrSDKVideoSegmentSuite* segments{nullptr};
	const PrSDKMemoryManagerSuite* memory{nullptr};
	const PrSDKPPixSuite* frames{nullptr};

private:
	SPBasicSuite* basic_;
	int version_{kPrSDKVideoSegmentSuiteVersion4};
};

/*! A value as the host states it. The structure is packed, so its members are copied. */
Fields paramFacts(const Suites& suites, const PrParam& param)
{
	Fields facts;
	facts.add("form", static_cast<int>(param.mType));
	switch (param.mType) {
	case kPrParamType_Int8:
		return facts.add("value", static_cast<int>(param.mInt8));
	case kPrParamType_Int16:
		return facts.add("value", static_cast<int>(param.mInt16));
	case kPrParamType_Int32:
		return facts.add("value", static_cast<long long>(param.mInt32));
	case kPrParamType_Int64: {
		// A color can arrive as four 16-bit channels in one number, so the hexadecimal form counts too.
		char text[24];
		std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(param.mInt64));
		return facts.add("value", static_cast<long long>(param.mInt64)).add("hex", text);
	}
	case kPrParamType_Float32:
		return facts.add("value", static_cast<double>(param.mFloat32));
	case kPrParamType_Float64:
		return facts.add("value", static_cast<double>(param.mFloat64));
	case kPrParamType_Bool:
		return facts.add("value", param.mBool != 0);
	case kPrParamType_Point:
		return facts.add("value", {static_cast<double>(param.mPoint.x), static_cast<double>(param.mPoint.y)});
	case kPrParamType_PrMemoryPtr: {
		const PrMemoryPtr bytes = param.mMemoryPtr;
		facts.add("at", static_cast<const void*>(bytes));
		return bytes == nullptr || suites.memory == nullptr ? facts : facts.add("bytes", suites.memory->GetPtrSize(bytes));
	}
	default:
		return facts;
	}
}

void logParams(const Suites& suites, csSDK_int32 node, PrTime time, const char* when)
{
	csSDK_int32 count = 0;
	const prSuiteError code = suites.segments->GetParamCount(node, &count);
	write("filter_param_count", Fields().add("when", when).add("node", node).add("count", count).add("error", code));
	for (csSDK_int32 index = 0; code == suiteError_NoError && index < count; ++index) {
		PrParam param{};
		const prSuiteError read = suites.segments->GetParam(node, index, time, &param);
		Fields facts;
		facts.add("when", when).add("node", node).add("index", index).add("time", static_cast<long long>(time)).add("error", read);
		if (read == suiteError_NoError) {
			facts.add("param", paramFacts(suites, param));
		}
		if (read == suiteError_NoError && param.mType == kPrParamType_PrMemoryPtr) {
			// The same address again means that the host keeps the memory. A new one means a copy for each
			// question, which somebody has to free.
			PrParam again{};
			if (suites.segments->GetParam(node, index, time, &again) == suiteError_NoError) {
				facts.add("again", paramFacts(suites, again));
			}
		}
		write("filter_param", facts);
	}
}

/*! The properties of a node that AEGrip uses or that a question names. */
void logNode(const Suites& suites, csSDK_int32 node, const char* which, std::initializer_list<const char*> keys)
{
	Fields facts;
	facts.add("which", which).add("node", node);
	for (const char* key : keys) {
		PrMemoryPtr text = nullptr;
		if (suites.segments->GetNodeProperty(node, key, &text) == suiteError_NoError && text != nullptr) {
			facts.add(key, static_cast<const char*>(text));
			if (suites.memory != nullptr) {
				suites.memory->PrDisposePtr(text);
			}
		}
	}
	write("node", facts);
}

void logOwner(const Suites& suites, csSDK_int32 node, PrTime time)
{
	if (!suites.isNewest()) {
		return;
	}
	csSDK_int32 clip = 0;
	const prSuiteError code = suites.segments->AcquireOperatorOwnerNodeID(node, &clip);
	if (code != suiteError_NoError) {
		write("no_clip_node", Fields().add("error", code));
		return;
	}
	logNode(suites, clip, "clip",
	        {kVideoSegmentProperty_Clip_ClipSpeed, kVideoSegmentProperty_Clip_ClipBackwards, kVideoSegmentProperty_Clip_TimeRemapping, kVideoSegmentProperty_Clip_TrackItemStartAsTicks,
	         kVideoSegmentProperty_Clip_TrackItemEndAsTicks, kVideoSegmentProperty_Clip_UntrimmedDuration});
	PrTime media = 0;
	const prSuiteError transformed = suites.segments->TransformNodeTime(clip, time, &media);
	double rate = 0;
	const prSuiteError scaled = suites.segments->GetNodeTimeScale(clip, time, &rate);
	write("clip_time", Fields().add("clip_time", static_cast<long long>(time)).add("media_time", static_cast<long long>(media)).add("transform_error", transformed).add("rate", rate).add("rate_error", scaled));
	csSDK_int32 inputs = 0;
	if (suites.segments->GetNodeInputCount(clip, &inputs) == suiteError_NoError && inputs > 0) {
		PrTime offset = 0;
		csSDK_int32 source = 0;
		if (suites.segments->AcquireInputNodeID(clip, 0, &offset, &source) == suiteError_NoError) {
			logNode(suites, source, "media",
			        {kVideoSegmentProperty_Media_ContentStart, kVideoSegmentProperty_Media_ContentEnd, kVideoSegmentProperty_Media_InPointMediaTimeAsTicks, kVideoSegmentProperty_Media_OutPointMediaTimeAsTicks,
			         kVideoSegmentProperty_Media_ClipSpeed, kVideoSegmentProperty_Media_StreamPixelAspectRatioNum, kVideoSegmentProperty_Media_StreamPixelAspectRatioDen, kVideoSegmentProperty_Media_StreamFrameRate});
			suites.segments->ReleaseVideoNodeID(source);
		}
	}
	suites.segments->ReleaseVideoNodeID(clip);
}

prSuiteError createInstance(PrGPUFilterInstance* instance)
{
	if (instance != nullptr) {
		const Suites suites(*instance);
		const csSDK_int32 node = instance->inNodeID;
		write("filter_create", Fields().add("node", node).add("timeline", static_cast<long long>(instance->inTimelineID)).add("device", instance->inDeviceIndex).add("segment_suite", suites.segments != nullptr));
		if (suites.segments != nullptr) {
			logNode(suites, node, "effect", {kVideoSegmentProperty_Effect_RuntimeInstanceID, kVideoSegmentProperty_Effect_FilterMatchName, kVideoSegmentProperty_Effect_EffectDuration, kVideoSegmentProperty_Effect_ClipName});
			logParams(suites, node, 0, "create");
			logOwner(suites, node, 0);
		}
	}
	const prSuiteError code = answering.CreateInstance(instance);
	write("filter_created", Fields().add("error", code));
	return code;
}

prSuiteError disposeInstance(PrGPUFilterInstance* instance)
{
	write("filter_dispose", Fields().add("node", instance == nullptr ? 0 : static_cast<long long>(instance->inNodeID)));
	return answering.DisposeInstance(instance);
}

Fields renderFacts(const PrGPUFilterRenderParams& render)
{
	Fields facts;
	facts.add("clip_time", static_cast<long long>(render.inClipTime)).add("sequence_time", static_cast<long long>(render.inSequenceTime)).add("quality", static_cast<int>(render.inQuality));
	facts.add("downsample", {static_cast<double>(render.inDownsampleFactorX), static_cast<double>(render.inDownsampleFactorY)});
	facts.add("width", static_cast<long long>(render.inRenderWidth)).add("height", static_cast<long long>(render.inRenderHeight));
	facts.add("pixel_aspect", {static_cast<double>(render.inRenderPARNum), static_cast<double>(render.inRenderPARDen)});
	facts.add("field_type", static_cast<int>(render.inRenderFieldType)).add("field", static_cast<int>(render.inRenderField)).add("ticks_per_frame", static_cast<long long>(render.inRenderTicksPerFrame));
	return facts;
}

prSuiteError getFrameDependencies(PrGPUFilterInstance* instance, const PrGPUFilterRenderParams* render, csSDK_int32* index, PrGPUFilterFrameDependency* out)
{
	const csSDK_int32 asked = *index;
	const prSuiteError code = answering.GetFrameDependencies(instance, render, index, out);
	Fields facts;
	facts.add("index", asked).add("next", *index).add("error", code).add("render", renderFacts(*render));
	if (code == suiteError_NoError) {
		facts.add("track", static_cast<long long>(out->outTrackID)).add("at", static_cast<long long>(out->outSequenceTime));
	}
	write("filter_dependency", facts);
	return code;
}

Fields frameFacts(const Suites& suites, PPixHand frame)
{
	Fields facts;
	if (frame == nullptr || suites.frames == nullptr) {
		return facts.add("none", true);
	}
	prRect bounds{};
	csSDK_int32 rowBytes = 0;
	PrPixelFormat format = PrPixelFormat_Invalid;
	suites.frames->GetBounds(frame, &bounds);
	suites.frames->GetRowBytes(frame, &rowBytes);
	suites.frames->GetPixelFormat(frame, &format);
	facts.add("ltrb", {static_cast<double>(bounds.left), static_cast<double>(bounds.top), static_cast<double>(bounds.right), static_cast<double>(bounds.bottom)});
	return facts.add("row_bytes", rowBytes).add("format", static_cast<long long>(format));
}

prSuiteError renderFrame(PrGPUFilterInstance* instance, const PrGPUFilterRenderParams* render, const PPixHand* frames, csSDK_size_t count, PPixHand* out)
{
	const int id = ++lastRender;
	const int beside = rendering.fetch_add(1);
	const Suites suites(*instance);
	Fields before;
	before.add("render", id).add("beside", beside).add("node", static_cast<long long>(instance->inNodeID)).add("frames", static_cast<long long>(count)).add("footprint", footprint()).add("params", renderFacts(*render));
	write("filter_render", before);
	for (csSDK_size_t i = 0; i < count; ++i) {
		write("filter_input", Fields().add("render", id).add("index", static_cast<long long>(i)).add("frame", frameFacts(suites, frames[i])));
	}
	if (suites.segments != nullptr) {
		logParams(suites, instance->inNodeID, render->inClipTime, "render");
		logOwner(suites, instance->inNodeID, render->inClipTime);
	}
	const double start = now();
	const prSuiteError code = answering.Render(instance, render, frames, count, out);
	Fields after;
	after.add("render", id).add("took_ms", now() - start).add("error", code);
	write("filter_rendered", after.add("frame", frameFacts(suites, code == suiteError_NoError && out != nullptr ? *out : nullptr)));
	--rendering;
	return code;
}

}  // namespace

void watchGpuFilter(void* filter) noexcept
{
	// The structures are packed, so they are copied whole.
	std::memcpy(&answering, filter, sizeof answering);
	const PrGPUFilter watched{&createInstance, &disposeInstance, &getFrameDependencies, answering.Precompute, &renderFrame};
	std::memcpy(filter, &watched, sizeof watched);
}

#else

void watchGpuFilter(void*) noexcept {}

#endif

}  // namespace probe
