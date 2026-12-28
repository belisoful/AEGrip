// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Premiere.hpp"

#include "HostCall.hpp"
#include "Memory.hpp"

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#endif
#include <aegrip/core/Image.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>

namespace minihost::premiere {

namespace {

constexpr std::uint8_t kUntouched = 0xA5;
constexpr std::size_t kRowPadding = 16;

// ---- pixels -----------------------------------------------------------------------------------------

/*! A format in memory: whether blue or alpha comes first, and the bytes of a channel. */
struct Layout {
	bool bgra{true};
	std::size_t channel{4};
	std::size_t pixel() const noexcept { return channel * 4; }
};

std::optional<Layout> layoutOf(PrPixelFormat format)
{
	switch (format) {
	case PrPixelFormat_BGRA_4444_32f:
		return Layout{true, 4};
	case PrPixelFormat_BGRA_4444_8u:
		return Layout{true, 1};
	case PrPixelFormat_ARGB_4444_8u:
		return Layout{false, 1};
	default:
		break;
	}
#if defined(AEGRIP_HAS_PPRO_SDK)
	if (format == PrPixelFormat_GPU_BGRA_4444_32f) {
		return Layout{true, 4};
	}
	if (format == PrPixelFormat_GPU_BGRA_4444_16f) {
		return Layout{true, 2};
	}
#endif
	return std::nullopt;
}

void encode(const Layout& layout, const PixelF& color, std::uint8_t* out)
{
	const float bgra[4] = {color.b, color.g, color.r, color.a};
	const float argb[4] = {color.a, color.r, color.g, color.b};
	for (std::size_t c = 0; c < 4; ++c) {
		const float value = layout.bgra ? bgra[c] : argb[c];
		if (layout.channel == 1) {
			out[c] = static_cast<std::uint8_t>(std::lround(value * 255.0f));
		} else if (layout.channel == 2) {
			reinterpret_cast<std::uint16_t*>(out)[c] = aegrip::floatToHalf(value);
		} else {
			reinterpret_cast<float*>(out)[c] = value;
		}
	}
}

PixelF decode(const Layout& layout, const std::uint8_t* in)
{
	float c[4];
	for (std::size_t i = 0; i < 4; ++i) {
		c[i] = layout.channel == 1 ? static_cast<float>(in[i]) / 255.0f : layout.channel == 2 ? aegrip::halfToFloat(reinterpret_cast<const std::uint16_t*>(in)[i]) : reinterpret_cast<const float*>(in)[i];
	}
	return layout.bgra ? PixelF{c[2], c[1], c[0], c[3]} : PixelF{c[1], c[2], c[3], c[0]};
}

/*! Where the rows of a frame are. */
struct Rows {
	int width{0};
	int height{0};
	std::size_t first{0};       /*!< The byte of the top row. */
	std::ptrdiff_t step{0};     /*!< From a row to the one below it. */
	int scale{1};               /*!< The size of the frame is divided by this. */
	int fieldRow{0};            /*!< The row of the whole frame that the top row is. */
	int fieldStep{1};
};

/*! Memory with some rows of a frame. Everything else in it keeps a mark. */
struct Memory {
	Layout layout;
	Rows rows;
	Bytes bytes;

	std::uint8_t* pixel(int x, int y) { return bytes.data() + static_cast<std::ptrdiff_t>(rows.first) + y * rows.step + static_cast<std::ptrdiff_t>(x) * static_cast<std::ptrdiff_t>(layout.pixel()); }
	void show(const Picture& picture, double seconds)
	{
		for (int y = 0; y < rows.height; ++y) {
			for (int x = 0; x < rows.width; ++x) {
				const double fullX = (x + 0.5) * rows.scale;
				const double fullY = (rows.fieldRow + y * rows.fieldStep + 0.5) * rows.scale;
				encode(layout, picture.color(fullX, fullY, seconds), pixel(x, y));
			}
		}
	}
	/*! Takes the pixels out and finds writes beside them. */
	std::vector<PixelF> take()
	{
		std::vector<PixelF> out;
		for (int y = 0; y < rows.height; ++y) {
			for (int x = 0; x < rows.width; ++x) {
				out.push_back(decode(layout, pixel(x, y)));
				std::memset(pixel(x, y), kUntouched, layout.pixel());
			}
		}
		if (std::any_of(bytes.begin(), bytes.end(), [](std::uint8_t byte) { return byte != kUntouched; })) {
			broken("the render wrote outside its frame");
		}
		return out;
	}
};

int divided(int size, int by)
{
	return (size + by - 1) / by;
}

// ---- software ---------------------------------------------------------------------------------------

/*! A world of the host. `reserved0` of Adobe's structure leads back here, also from a copy. */
struct World {
	PF_LayerDef world{};
	PrPixelFormat format{PrPixelFormat_ARGB_4444_8u};
	Memory memory;
	Bytes before;

	World(PrPixelFormat of, int width, int height, const FrameSettings& settings) : format(of)
	{
		memory.layout = layoutOf(of).value();
		const int columns = divided(width, settings.downsample);
		const int lines = divided(height, settings.downsample);
		const std::size_t row = memory.layout.pixel() * static_cast<std::size_t>(columns) + kRowPadding;
		memory.bytes.assign(row * static_cast<std::size_t>(lines), kUntouched);
		// In its default format the host gives whole frames, as After Effects does.
		const bool half = settings.field != PF_Field_FRAME && of != PrPixelFormat_ARGB_4444_8u;
		Rows& rows = memory.rows;
		rows = {columns, lines, 0, static_cast<std::ptrdiff_t>(row), settings.downsample, 0, 1};
		if (half) {
			rows.fieldRow = settings.field == PF_Field_LOWER ? 1 : 0;
			rows.fieldStep = 2;
			rows.height = (lines + 1 - rows.fieldRow) / 2;
			rows.first = row * static_cast<std::size_t>(rows.fieldRow);
			rows.step *= 2;
		}
		if (settings.negativeRows) {
			rows.first += static_cast<std::size_t>(rows.step) * static_cast<std::size_t>(rows.height - 1);
			rows.step = -rows.step;
		}
		world.reserved0 = this;
		world.data = reinterpret_cast<PF_PixelPtr>(memory.pixel(0, 0));
		world.rowbytes = static_cast<A_long>(rows.step);
		world.width = rows.width;
		world.height = rows.height;
		world.pix_aspect_ratio = {1, 1};
	}
	World(const World&) = delete;
	World& operator=(const World&) = delete;

	void show(const Picture& picture, double seconds)
	{
		memory.show(picture, seconds);
		before = memory.bytes;
	}
	void checkUnchanged() const
	{
		if (memory.bytes != before) {
			broken("the render wrote to a layer");
		}
	}
};

std::vector<PrPixelFormat> formats;
bool matchesOtherLayers = false;
bool nameMatters{false};  /*!< The plug-in stated that its pictures depend on the clip's name. */

PF_Err addFormat(PF_ProgPtr reference, PrPixelFormat format)
{
	if (callOf(reference, "AddSupportedPixelFormat").command != PF_Cmd_GLOBAL_SETUP || !layoutOf(format)) {
		broken("AddSupportedPixelFormat got an unknown format or came outside the global setup");
	}
	formats.push_back(format);
	return PF_Err_NONE;
}

PF_Err clearFormats(PF_ProgPtr reference)
{
	callOf(reference, "ClearSupportedPixelFormats");
	formats.clear();
	matchesOtherLayers = false;
	nameMatters = false;
	return PF_Err_NONE;
}

PF_Err formatOf(PF_EffectWorld* world, PrPixelFormat* out)
{
	*out = static_cast<const World*>(world->reserved0)->format;
	return PF_Err_NONE;
}

PF_Err wantMatchingLayers(PF_ProgPtr reference)
{
	callOf(reference, "EffectWantsCheckedOutFramesToMatchRenderPixelFormat");
	matchesOtherLayers = true;
	return PF_Err_NONE;
}

PF_Err numberOf(PF_ProgPtr reference, A_long* out)
{
	const Call& call = callOf(reference, "GetFilterInstanceID");
	*out = call.scene == nullptr ? 0 : call.scene->number;
	return call.scene == nullptr ? PF_Err_BAD_CALLBACK_PARAM : PF_Err_NONE;
}

// ---- the clip ---------------------------------------------------------------------------------------

Clip theClip;

#if defined(AEGRIP_HAS_PPRO_SDK)

PF_Err dependOnName(PF_ProgPtr reference, A_Boolean depends)
{
	callOf(reference, "EffectDependsOnClipName");
	nameMatters = depends != FALSE;
	return PF_Err_NONE;
}

std::mutex stringsMutex;
std::map<csSDK_int64, std::string> strings;
csSDK_int64 lastString{0};

PF_Err giveString(const std::string& text, PrSDKString* out)
{
	const std::lock_guard lock(stringsMutex);
	strings[++lastString] = text;
	out->opaque[0] = lastString;
	return PF_Err_NONE;
}

prSuiteError disposeString(const PrSDKString* string)
{
	const std::lock_guard lock(stringsMutex);
	// The host accepts an empty string here.
	return string->opaque[0] == 0 || strings.erase(string->opaque[0]) == 1 ? suiteError_NoError : suiteError_StringNotFound;
}

prSuiteError copyString(const PrSDKString* string, prUTF8Char* out, csSDK_uint32* size)
{
	const std::lock_guard lock(stringsMutex);
	const auto found = strings.find(string->opaque[0]);
	if (found == strings.end()) {
		return suiteError_InvalidParms;
	}
	const auto needed = static_cast<csSDK_uint32>(found->second.size() + 1);
	const bool fits = out != nullptr && *size >= needed;
	if (fits) {
		std::memcpy(out, found->second.c_str(), needed);
	}
	*size = needed;
	return fits ? suiteError_NoError : suiteError_StringBufferTooSmall;
}

prSuiteError ticksPerSecond(PrTime* out)
{
	*out = kTicks;
	return suiteError_NoError;
}

/*! Answers a question about the clip with one of its members. */
template <auto Member, typename Out>
PF_Err clipValue(PF_ProgPtr reference, Out* out)
{
	callOf(reference, "a function for the clip");
	*out = static_cast<Out>(theClip.*Member);
	return PF_Err_NONE;
}

void addClip(SuiteTable& suites)
{
	suites[{kPFUtilitySuite, kPFUtilitySuiteVersion9}] = makeSuite<PF_UtilitySuite>([](auto& s) {
		s.EffectDependsOnClipName = &dependOnName;
		s.GetClipSpeed = &clipValue<&Clip::speed, double>;
		s.GetClipStart = &clipValue<&Clip::start, A_long>;
		s.GetClipDuration = &clipValue<&Clip::duration, A_long>;
		s.GetTrackItemStart = &clipValue<&Clip::trackStart, A_long>;
		s.GetSequenceTime = &clipValue<&Clip::sequenceTime, PrTime>;
		s.GetMediaTimecode = [](PF_ProgPtr reference, A_long* frame, PF_TimeDisplay* display) {
			*display = theClip.display;
			return clipValue<&Clip::mediaFrame>(reference, frame);
		};
		s.GetMediaFrameRate = [](PF_ProgPtr reference, PrTime* ticks) { return theClip.synthetic ? PF_Err_BAD_CALLBACK_PARAM : clipValue<&Clip::ticksPerFrame>(reference, ticks); };
		s.GetClipName = [](PF_ProgPtr reference, A_Boolean, PrSDKString* out) {
			callOf(reference, "GetClipName");
			return giveString(theClip.name, out);
		};
		s.GetFileName = [](PF_ProgPtr reference, PrSDKString* out) {
			callOf(reference, "GetFileName");
			return theClip.synthetic ? PF_Err_BAD_CALLBACK_PARAM : giveString(theClip.fileName, out);
		};
	});
	suites[{kPrSDKStringSuite, kPrSDKStringSuiteVersion}] = makeSuite<PrSDKStringSuite>([](auto& s) {
		s.DisposeString = &disposeString;
		s.CopyToUTF8String = &copyString;
	});
}

#endif

// ---- shared data ------------------------------------------------------------------------------------

#if defined(AEGRIP_HAS_PPRO_SDK)

struct SharedEntry {
	OpaqueEffectDataType* data{nullptr};
	int references{0};
};
std::mutex sharedMutex;
std::map<csSDK_int32, SharedEntry> sharedEntries;

PF_Err acquireShared(csSDK_int32 number, OpaqueEffectDataType** out)
{
	const std::lock_guard lock(sharedMutex);
	const auto found = sharedEntries.find(number);
	*out = found == sharedEntries.end() ? nullptr : found->second.data;
	if (*out != nullptr) {
		++found->second.references;
	}
	return PF_Err_NONE;
}

PF_Err registerShared(csSDK_int32 number, OpaqueEffectDataType** data)
{
	const std::lock_guard lock(sharedMutex);
	SharedEntry& entry = sharedEntries[number];
	if (entry.data == nullptr) {
		entry.data = *data;
	}
	*data = entry.data;
	++entry.references;
	return PF_Err_NONE;
}

PF_Err releaseShared(csSDK_int32 number, OpaqueEffectDataType** out)
{
	const std::lock_guard lock(sharedMutex);
	*out = nullptr;
	const auto found = sharedEntries.find(number);
	if (found == sharedEntries.end()) {
		broken("ReleaseOpaqueEffectData without a reference");
		return PF_Err_NONE;
	}
	if (--found->second.references == 0) {
		*out = found->second.data;
		sharedEntries.erase(found);
	}
	return PF_Err_NONE;
}

#endif

// ---- GPU --------------------------------------------------------------------------------------------

#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)

constexpr csSDK_uint32 kDevice = 2;
const GpuFaults* faults = nullptr;

/*! Memory of the host's memory manager. The size stands before it. */
std::mutex memoryMutex;
std::set<PrMemoryPtr> pluginMemory;  /*!< What a plug-in has to free. */

PrMemoryPtr allocate(const void* bytes, std::size_t size, bool ownedByPlugin)
{
	auto* base = static_cast<char*>(std::malloc(size + 16));
	std::memcpy(base, &size, sizeof size);
	std::memcpy(base + 16, bytes, size);
	if (ownedByPlugin) {
		const std::lock_guard lock(memoryMutex);
		pluginMemory.insert(base + 16);
	}
	return base + 16;
}

csSDK_uint32 sizeOf(PrMemoryPtr memory)
{
	std::size_t size = 0;
	std::memcpy(&size, memory - 16, sizeof size);
	return static_cast<csSDK_uint32>(size);
}

void disposeMemory(PrMemoryPtr memory)
{
	const std::lock_guard lock(memoryMutex);
	if (pluginMemory.erase(memory) == 0) {
		broken("PrDisposePtr got memory the plug-in does not own");
		return;
	}
	std::free(memory - 16);
}

/*! A frame on the GPU. */
struct GpuFrame {
	PrPixelFormat format{PrPixelFormat_ARGB_4444_8u};
	Memory memory;
	aegrip::metal::MetalBuffer buffer;

	GpuFrame(PrPixelFormat of, int width, int height, int scale) : format(of)
	{
		memory.layout = layoutOf(of).value();
		const std::size_t row = memory.layout.pixel() * static_cast<std::size_t>(width) + kRowPadding;
		memory.bytes.assign(row * static_cast<std::size_t>(height), kUntouched);
		memory.rows = {width, height, 0, static_cast<std::ptrdiff_t>(row), scale, 0, 1};
	}
	void upload() { buffer = aegrip::metal::MetalContext::systemDefault()->newBuffer(memory.bytes.size(), memory.bytes.data()); }
	Bytes download() const
	{
		const auto* first = static_cast<const std::uint8_t*>(buffer.contents());
		return {first, first + memory.bytes.size()};
	}
};

std::mutex framesMutex;
std::set<GpuFrame*> frames;

PPixHand handleOf(GpuFrame* frame)
{
	const std::lock_guard lock(framesMutex);
	frames.insert(frame);
	return reinterpret_cast<PPixHand>(frame);
}

GpuFrame& frameOf(PPixHand handle)
{
	auto* frame = reinterpret_cast<GpuFrame*>(handle);
	const std::lock_guard lock(framesMutex);
	if (frames.count(frame) == 0) {
		broken("a suite got a frame that does not exist");
	}
	return *frame;
}

prSuiteError disposeFrame(PPixHand handle)
{
	auto* frame = reinterpret_cast<GpuFrame*>(handle);
	const std::lock_guard lock(framesMutex);
	if (frames.erase(frame) == 0) {
		broken("Dispose got a frame that does not exist");
		return suiteError_InvalidParms;
	}
	delete frame;
	return suiteError_NoError;
}

prSuiteError frameBounds(PPixHand handle, prRect* out)
{
	const Rows& rows = frameOf(handle).memory.rows;
	*out = {};
	out->right = static_cast<decltype(out->right)>(rows.width);
	out->bottom = static_cast<decltype(out->bottom)>(rows.height);
	return suiteError_NoError;
}

prSuiteError frameRowBytes(PPixHand handle, csSDK_int32* out)
{
	*out = static_cast<csSDK_int32>(frameOf(handle).memory.rows.step);
	return suiteError_NoError;
}

prSuiteError frameFormat(PPixHand handle, PrPixelFormat* out)
{
	*out = frameOf(handle).format;
	return suiteError_NoError;
}

prSuiteError frameData(PPixHand handle, void** out)
{
	*out = frameOf(handle).buffer.handle();
	return suiteError_NoError;
}

prSuiteError newFrame(csSDK_uint32 device, PrPixelFormat format, int width, int height, int, int, prFieldType, PPixHand* out)
{
	if (faults->noNewFrames) {
		return suiteError_OutOfMemory;
	}
	if (device != kDevice || !layoutOf(format) || width <= 0 || height <= 0) {
		broken("CreateGPUPPix got a wrong argument");
		return suiteError_InvalidParms;
	}
	auto frame = std::make_unique<GpuFrame>(format, width, height, 1);
	frame->upload();
	*out = handleOf(frame.release());
	return suiteError_NoError;
}

prSuiteError deviceInfo(csSDK_uint32 version, csSDK_uint32 device, PrGPUDeviceInfo* out)
{
	if (version != kPrSDKGPUDeviceSuiteVersion || device != kDevice) {
		broken("GetDeviceInfo got a wrong argument");
	}
	const auto context = aegrip::metal::MetalContext::systemDefault();
	PrGPUDeviceInfo info{};
	info.outDeviceFramework = faults->otherFramework ? PrGPUDeviceFramework_OpenCL : PrGPUDeviceFramework_Metal;
	info.outMeetsMinimumRequirementsForAcceleration = faults->weakDevice ? kPrFalse : kPrTrue;
	info.outDeviceHandle = context->device();
	info.outCommandQueueHandle = context->queue();
	*out = info;
	return suiteError_NoError;
}

#endif

}  // namespace

#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)

/*! The effect in the segments the host shows a filter. Its static functions are the segment suite. */
struct GpuInstance::Node {
	csSDK_int32 id{0};
	std::shared_ptr<const Scene> scene;
	mutable std::mutex mutex;
	mutable std::vector<double> times;
	/*! The bytes of arbitrary values, which stay the host's. */
	mutable std::vector<PrMemoryPtr> memory;

	static std::mutex tableMutex;
	static std::map<csSDK_int32, const Node*> table;

	static const Node* find(csSDK_int32 id)
	{
		const std::lock_guard lock(tableMutex);
		const auto found = table.find(id);
		if (found == table.end()) {
			broken("the segment suite got an unknown node");
			return nullptr;
		}
		return found->second;
	}
	static prSuiteError property(csSDK_int32 id, const char* key, PrMemoryPtr* out)
	{
		const Node* node = find(id);
		if (node == nullptr || faults->noNumber || std::string(key) != kVideoSegmentProperty_Effect_RuntimeInstanceID) {
			return suiteError_Fail;
		}
		const std::string text = std::to_string(node->scene->number);
		*out = allocate(text.c_str(), text.size() + 1, true);
		return suiteError_NoError;
	}
	static prSuiteError count(csSDK_int32 id, csSDK_int32* out)
	{
		const Node* node = find(id);
		*out = node == nullptr ? 0 : static_cast<csSDK_int32>(node->scene->values.size()) - (faults->oneParameterMore ? 0 : 1);
		return suiteError_NoError;
	}
	static prSuiteError param(csSDK_int32 id, csSDK_int32 filterIndex, PrTime time, PrParam* out)
	{
		const Node* node = find(id);
		const int index = filterIndex + 1;
		if (node == nullptr || index < 1 || static_cast<std::size_t>(index) >= node->scene->values.size()) {
			broken("GetParam got a wrong index");
			return suiteError_InvalidParms;
		}
		const Scene& scene = *node->scene;
		const double seconds = static_cast<double>(time) / static_cast<double>(kTicks);
		PF_ParamDef def{};
		scene.valueAt(index, seconds, def);
		PrParam value{};
		value.mType = kPrParamType_Int32;
		switch (def.param_type) {
		case PF_Param_FLOAT_SLIDER:
			value.mType = kPrParamType_Float64;
			value.mFloat64 = def.u.fs_d.value;
			break;
		case PF_Param_ANGLE:
			value.mType = kPrParamType_Float32;
			value.mFloat32 = static_cast<float>(def.u.ad.value / 65536.0);
			break;
		case PF_Param_CHECKBOX:
			value.mType = kPrParamType_Bool;
			value.mBool = def.u.bd.value != 0 ? 1 : 0;
			break;
		case PF_Param_POPUP:
			value.mInt32 = def.u.pd.value;
			break;
		case PF_Param_POINT:
			value.mType = kPrParamType_Point;
			value.mPoint = {def.u.td.x_value / 65536.0 / scene.layers.at(0).width, def.u.td.y_value / 65536.0 / scene.layers.at(0).height};
			break;
		case PF_Param_COLOR:
			value.mType = kPrParamType_Int64;
			break;
		case PF_Param_LAYER:
			// The tracks have the numbers of their parameters.
			value.mInt32 = scene.layers.count(index) != 0 ? index : PF_LayerDefault_NONE;
			break;
		case PF_Param_ARBITRARY_DATA: {
			const Bytes flat = Arbitrary(scene.plugin(), index).flatten(def.u.arb_d.value);
			value.mType = kPrParamType_PrMemoryPtr;
			const PrMemoryPtr memory = allocate(flat.data(), flat.size(), false);
			value.mMemoryPtr = memory;
			const std::lock_guard lock(node->mutex);
			node->memory.push_back(memory);
			break;
		}
		default:
			break;
		}
		scene.release(def);
		*out = value;
		const std::lock_guard lock(node->mutex);
		node->times.push_back(seconds);
		return suiteError_NoError;
	}
};

std::mutex GpuInstance::Node::tableMutex;
std::map<csSDK_int32, const GpuInstance::Node*> GpuInstance::Node::table;

#endif

Options options(std::set<std::string> missingSuites)
{
	static const SuiteTable table = [] {
		SuiteTable suites{
			{{kPFPixelFormatSuite, kPFPixelFormatSuiteVersion1}, makeSuite<PF_PixelFormatSuite1>([](auto& s) {
				 s.AddSupportedPixelFormat = &addFormat;
				 s.ClearSupportedPixelFormats = &clearFormats;
				 s.GetPixelFormat = &formatOf;
			 })},
			{{kPFUtilitySuite, kPFUtilitySuiteVersion4}, makeSuite<PF_UtilitySuite4>([](auto& s) {
				 s.GetFilterInstanceID = &numberOf;
				 s.EffectWantsCheckedOutFramesToMatchRenderPixelFormat = &wantMatchingLayers;
			 })},
			{{kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3}, makeSuite<PF_ParamUtilsSuite3>([](auto& s) { s.PF_UpdateParamUI = &updateParamUI; })},
		};
#if defined(AEGRIP_HAS_PPRO_SDK)
		suites[{kPrSDKOpaqueEffectDataSuite, kPrSDKOpaqueEffectDataSuiteVersion2}] = makeSuite<PrSDKOpaqueEffectDataSuite>([](auto& s) {
			s.AcquireOpaqueEffectData = &acquireShared;
			s.RegisterOpaqueEffectData = &registerShared;
			s.ReleaseOpaqueEffectData = &releaseShared;
		});
		suites[{kPrSDKTimeSuite, kPrSDKTimeSuiteVersion}] = makeSuite<PrSDKTimeSuite>([](auto& s) { s.GetTicksPerSecond = &ticksPerSecond; });
		addClip(suites);
#endif
#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
		GpuInstance::addSuites(suites);
#endif
		return suites;
	}();
	// Premiere Pro states an API version of its own.
	return {kAppID_Premiere, {13, 4}, std::move(missingSuites), &table};
}

void setClip(Clip clip)
{
	theClip = std::move(clip);
}

bool dependsOnClipName()
{
	return nameMatters;
}

std::size_t liveStrings()
{
#if defined(AEGRIP_HAS_PPRO_SDK)
	const std::lock_guard lock(stringsMutex);
	return strings.size();
#else
	return 0;
#endif
}

std::size_t sharedData()
{
#if defined(AEGRIP_HAS_PPRO_SDK)
	const std::lock_guard lock(sharedMutex);
	return sharedEntries.size();
#else
	return 0;
#endif
}

std::vector<PrPixelFormat> statedFormats()
{
	return formats;
}

std::shared_ptr<const Scene> renderCopy(const AppliedEffect& effect)
{
	std::shared_ptr<Scene> copy = effect.values();
	Call context;
	context.plugin = &copy->plugin();
	context.scene = copy.get();
	context.command = PF_Cmd_SEQUENCE_RESETUP;
	Arguments arguments(context);
	if (copy->plugin().call(PF_Cmd_SEQUENCE_RESETUP, arguments.in, arguments.out, nullptr, nullptr) != PF_Err_NONE) {
		broken("a render copy could not be set up");
	}
	copy->sequence = arguments.out.sequence_data;
	checkAfter(context);
	return copy;
}

Rendered render(const Scene& copy, const FrameSettings& settings)
{
	const bool isStated = settings.format == PrPixelFormat_ARGB_4444_8u || std::find(formats.begin(), formats.end(), settings.format) != formats.end();
	if (!isStated) {
		broken("the test asks for a pixel format that the plug-in did not state");
	}
	const Picture& picture = copy.layers.at(0);
	const double seconds = static_cast<double>(settings.time) / settings.timeScale;
	std::map<const void*, std::unique_ptr<World>> others;
	int abortCalls = 0;

	Call context;
	context.plugin = &copy.plugin();
	context.scene = &copy;
	context.command = PF_Cmd_RENDER;
	context.cancelled = [&] { return settings.cancelAfter >= 0 && abortCalls++ >= settings.cancelAfter; };
	Rendered out;
	context.checkOutLayer = [&](int index, double at, PF_ParamDef& def) -> PF_Err {
		def = copy.values.at(static_cast<std::size_t>(index));
		def.u.ld = {};
		out.checkouts.push_back({index, 0, {}, at, {}});
		const auto found = copy.layers.find(index);
		if (found != copy.layers.end()) {
			auto world = std::make_unique<World>(matchesOtherLayers ? settings.format : PrPixelFormat_ARGB_4444_8u, found->second.width, found->second.height, settings);
			world->show(found->second, at);
			def.u.ld = world->world;
			others[world.get()] = std::move(world);
		}
		return PF_Err_NONE;
	};
	context.checkInLayer = [&](PF_ParamDef& def) {
		if (def.u.ld.reserved0 != nullptr) {
			others.at(def.u.ld.reserved0)->checkUnchanged();
			others.erase(def.u.ld.reserved0);
		}
	};
	Arguments arguments(context);
	PF_InData& in = arguments.in;
	in.current_time = settings.time;
	in.time_step = in.local_time_step = settings.timeStep;
	in.time_scale = settings.timeScale;
	in.field = settings.field;
	in.downsample_x = in.downsample_y = {1, static_cast<A_u_long>(settings.downsample)};
	in.sequence_data = arguments.out.sequence_data = copy.sequence;

	World input(settings.format, picture.width, picture.height, settings);
	input.show(picture, seconds);
	World output(settings.format, picture.width, picture.height, settings);
	std::vector<PF_ParamDef> values(copy.values.size());
	std::vector<PF_ParamDef*> pointers;
	for (std::size_t i = 0; i < values.size(); ++i) {
		copy.valueAt(static_cast<int>(i), seconds, values[i]);
		scalePoint(values[i], settings.downsample, settings.downsample);
		pointers.push_back(&values[i]);
		context.definitions[&values[i]] = static_cast<int>(i);
	}
	values[0].u.ld = input.world;
	out.error = copy.plugin().call(PF_Cmd_RENDER, in, arguments.out, pointers.data(), nullptr, &output.world);
	out.message = messageOf(arguments.out);
	out.parameterTimes = context.parameterTimes;
	checkAfter(context);
	for (PF_ParamDef& def : values) {
		copy.release(def);
	}
	input.checkUnchanged();
	out.result = out.largest = {0, 0, output.memory.rows.width, output.memory.rows.height};
	out.width = output.memory.rows.width;
	out.pixels = output.memory.take();
	return out;
}

// ---- GPU filter -------------------------------------------------------------------------------------

#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)

namespace {

SPBasicSuite* filterSuites()
{
	return basicSuite();
}

piSuites& standardSuites()
{
	static PlugUtilFuncs utilities = [] {
		PlugUtilFuncs functions{};
		functions.getSPBasicSuite = &filterSuites;
		return functions;
	}();
	// The structure is packed. The linker refuses a pointer at an odd place in static memory.
	static piSuites* const suites = [] {
		auto* all = new piSuites{};
		all->utilFuncs = &utilities;
		return all;
	}();
	return *suites;
}

}  // namespace

void GpuInstance::addSuites(SuiteTable& suites)
{
	suites[{kPrSDKGPUDeviceSuite, kPrSDKGPUDeviceSuiteVersion}] = makeSuite<PrSDKGPUDeviceSuite>([](auto& s) {
		s.GetDeviceInfo = &deviceInfo;
		s.CreateGPUPPix = &newFrame;
		s.GetGPUPPixData = &frameData;
	});
	suites[{kPrSDKPPixSuite, kPrSDKPPixSuiteVersion}] = makeSuite<PrSDKPPixSuite>([](auto& s) {
		s.Dispose = &disposeFrame;
		s.GetBounds = &frameBounds;
		s.GetRowBytes = &frameRowBytes;
		s.GetPixelFormat = &frameFormat;
	});
	suites[{kPrSDKMemoryManagerSuite, kPrSDKMemoryManagerSuiteVersion}] = makeSuite<PrSDKMemoryManagerSuite>([](auto& s) {
		s.GetPtrSize = &sizeOf;
		s.PrDisposePtr = &disposeMemory;
	});
	suites[{kPrSDKVideoSegmentSuite, kPrSDKVideoSegmentSuiteVersion4}] = makeSuite<PrSDKVideoSegmentSuite>([](auto& s) {
		s.GetNodeProperty = &Node::property;
		s.GetParamCount = &Node::count;
		s.GetParam = &Node::param;
	});
}

GpuFilter::GpuFilter(FilterEntry entry) : entry_(std::move(entry))
{
	faults = {};
	premiere::faults = &faults;
	csSDK_int32 index = 0;
	started = entry_(PrSDKGPUFilterInterfaceVersion, &index, kPrTrue, &standardSuites(), &functions, &info);
	if (started == suiteError_NoError && index != 0) {
		broken("the filter's entry point announced a second filter");
	}
	csSDK_int32 second = 1;
	PrGPUFilter none{};
	PrGPUFilterInfo nothing{};
	if (entry_(PrSDKGPUFilterInterfaceVersion, &second, kPrTrue, &standardSuites(), &none, &nothing) == suiteError_NoError) {
		broken("the filter's entry point answered for a second filter");
	}
}

GpuFilter::~GpuFilter()
{
	csSDK_int32 index = 0;
	entry_(PrSDKGPUFilterInterfaceVersion, &index, kPrFalse, &standardSuites(), &functions, &info);
	if (!frames.empty()) {
		broken("a GPU frame was not disposed of");
		frames.clear();
	}
	if (!pluginMemory.empty()) {
		broken("memory of the memory manager was not freed");
		pluginMemory.clear();
	}
}

GpuInstance::GpuInstance(const GpuFilter& filter, std::shared_ptr<const Scene> scene) : filter_(filter), node_(std::make_unique<Node>())
{
	static csSDK_int32 next = 700;
	node_->id = ++next;
	node_->scene = std::move(scene);
	{
		const std::lock_guard lock(Node::tableMutex);
		Node::table[node_->id] = node_.get();
	}
	instance_.piSuites = &standardSuites();
	instance_.inDeviceIndex = kDevice;
	instance_.inNodeID = node_->id;
	created = filter.functions.CreateInstance(&instance_);
	if ((created == suiteError_NoError) != (instance_.ioPrivatePluginData != nullptr)) {
		broken("CreateInstance left data after an error, or none after a success");
	}
}

GpuInstance::~GpuInstance()
{
	if (created == suiteError_NoError) {
		filter_.functions.DisposeInstance(&instance_);
	}
	{
		const std::lock_guard lock(Node::tableMutex);
		Node::table.erase(node_->id);
	}
	for (PrMemoryPtr memory : node_->memory) {
		std::free(memory - 16);
	}
}

std::vector<double> GpuInstance::parameterTimes() const
{
	const std::lock_guard lock(node_->mutex);
	return node_->times;
}

Rendered GpuInstance::render(const GpuSettings& settings) const
{
	const Scene& scene = *node_->scene;
	const Picture& picture = scene.layers.at(0);
	PrGPUFilterRenderParams request{};
	request.inClipTime = settings.time;
	request.inSequenceTime = settings.time + settings.clipStart;
	request.inQuality = kPrRenderQuality_High;
	request.inDownsampleFactorX = request.inDownsampleFactorY = 1.0f / static_cast<float>(settings.downsample);
	request.inRenderWidth = static_cast<csSDK_uint32>(divided(picture.width, settings.downsample));
	request.inRenderHeight = static_cast<csSDK_uint32>(divided(picture.height, settings.downsample));
	request.inRenderPARNum = request.inRenderPARDen = 1;
	request.inRenderFieldType = settings.fieldOrder;
	request.inRenderField = settings.field;
	request.inRenderTicksPerFrame = settings.ticksPerFrame != 0 ? settings.ticksPerFrame : kTicks / 24;

	const PrPixelFormat format = settings.half ? PrPixelFormat_GPU_BGRA_4444_16f : PrPixelFormat_GPU_BGRA_4444_32f;
	std::vector<PPixHand> inputs;
	const auto add = [&](const Picture& shown, PrTime clipTime) {
		auto frame = std::make_unique<GpuFrame>(format, divided(shown.width, settings.downsample), divided(shown.height, settings.downsample), settings.downsample);
		frame->memory.show(shown, static_cast<double>(clipTime) / static_cast<double>(kTicks));
		frame->upload();
		inputs.push_back(handleOf(frame.release()));
	};
	add(picture, settings.time);

	Rendered out;
	out.gpu = true;
	csSDK_int32 index = 0;
	for (;;) {
		const csSDK_int32 asked = index;
		PrGPUFilterFrameDependency wanted{};
		const prSuiteError answer = filter_.functions.GetFrameDependencies(&instance_, &request, &index, &wanted);
		if (answer == suiteError_NotImplemented) {
			break;
		}
		if (answer != suiteError_NoError || wanted.outDependencyType != PrGPUDependency_InputFrame) {
			out.preRenderError = PF_Err_INTERNAL_STRUCT_DAMAGED;
			break;
		}
		const csSDK_int32 track = wanted.outTrackID;
		const PrTime sequenceTime = wanted.outSequenceTime;
		out.checkouts.push_back({track, 0, {}, static_cast<double>(sequenceTime) / static_cast<double>(kTicks), {}});
		if (!filter_.faults.noOtherFrames) {
			add(scene.layers.at(track), sequenceTime - settings.clipStart);
		}
		if (index == asked) {
			break;
		}
	}

	std::vector<Bytes> before;
	for (const PPixHand input : inputs) {
		before.push_back(frameOf(input).memory.bytes);
	}
	PPixHand result = nullptr;
	const prSuiteError code = filter_.functions.Render(&instance_, &request, inputs.data(), inputs.size(), &result);
	if (!aegrip::metal::MetalContext::systemDefault()->waitIdle().ok()) {
		broken("a command buffer on the host's queue failed");
	}
	out.error = code == suiteError_NoError ? PF_Err_NONE : PF_Err_INTERNAL_STRUCT_DAMAGED;
	for (std::size_t i = 0; i < inputs.size(); ++i) {
		if (frameOf(inputs[i]).download() != before[i]) {
			broken("the render wrote to an input frame");
		}
		disposeFrame(inputs[i]);
	}
	if ((result != nullptr) != (code == suiteError_NoError)) {
		broken("the GPU render gave a frame with an error, or none without one");
	}
	if (result != nullptr) {
		GpuFrame& frame = frameOf(result);
		if (frame.format != format) {
			broken("the output frame has another format than the input");
		}
		// A blit can fill whole rows, so the bytes beside the pixels do not count here.
		const Bytes drawn = frame.download();
		for (int y = 0; y < frame.memory.rows.height; ++y) {
			for (int x = 0; x < frame.memory.rows.width; ++x) {
				out.pixels.push_back(decode(frame.memory.layout, drawn.data() + (frame.memory.pixel(x, y) - frame.memory.bytes.data())));
			}
		}
		out.width = frame.memory.rows.width;
		out.result = out.largest = {0, 0, frame.memory.rows.width, frame.memory.rows.height};
		disposeFrame(result);
	}
	return out;
}

#endif

}  // namespace minihost::premiere
