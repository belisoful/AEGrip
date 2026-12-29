// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "ProbeModule.hpp"

#include "PremierePanel.hpp"
#include "ProbeButton.hpp"

#include <aegrip/ae/effect/Command.hpp>
#include <aegrip/ae/host/HostProfile.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>

namespace probe {

using aegrip::raw::EntryArguments;

namespace {

/*! A call of the entry point on this thread. A host can enter a probe again from one of its functions, for
    another effect of the layer, so the calls form a stack. */
struct Frame {
	const EntryArguments* call{nullptr};
	int id{0};
	const PF_PreRenderCallbacks* preRender{nullptr};
	const PF_SmartRenderCallbacks* render{nullptr};
	PF_EffectWorld* output{nullptr};
	PF_Err (*addParam)(PF_ProgPtr, PF_ParamIndex, PF_ParamDefPtr){nullptr};
	bool givesControls{false};
	Frame* below{nullptr};
};

thread_local Frame* running = nullptr;
std::atomic<int> lastCall{0};
/*! The renders in progress in the whole process. */
std::atomic<int> renders{0};
std::atomic<AEGP_PluginID> plugin{0};

class Running {
public:
	explicit Running(Frame& frame) : frame_(frame)
	{
		frame_.below = running;
		running = &frame_;
	}
	~Running() { running = frame_.below; }
	Running(const Running&) = delete;
	Running& operator=(const Running&) = delete;

private:
	Frame& frame_;
};

const char* selectorName(PF_Cmd selector) noexcept
{
	static constexpr std::array<std::pair<PF_Cmd, const char*>, 24> kNames{{
		{PF_Cmd_ABOUT, "ABOUT"},
		{PF_Cmd_GLOBAL_SETUP, "GLOBAL_SETUP"},
		{PF_Cmd_GLOBAL_SETDOWN, "GLOBAL_SETDOWN"},
		{PF_Cmd_PARAMS_SETUP, "PARAMS_SETUP"},
		{PF_Cmd_SEQUENCE_SETUP, "SEQUENCE_SETUP"},
		{PF_Cmd_SEQUENCE_RESETUP, "SEQUENCE_RESETUP"},
		{PF_Cmd_SEQUENCE_FLATTEN, "SEQUENCE_FLATTEN"},
		{PF_Cmd_SEQUENCE_SETDOWN, "SEQUENCE_SETDOWN"},
		{PF_Cmd_GET_FLATTENED_SEQUENCE_DATA, "GET_FLATTENED_SEQUENCE_DATA"},
		{PF_Cmd_DO_DIALOG, "DO_DIALOG"},
		{PF_Cmd_FRAME_SETUP, "FRAME_SETUP"},
		{PF_Cmd_RENDER, "RENDER"},
		{PF_Cmd_SMART_PRE_RENDER, "SMART_PRE_RENDER"},
		{PF_Cmd_SMART_RENDER, "SMART_RENDER"},
		{PF_Cmd_SMART_RENDER_GPU, "SMART_RENDER_GPU"},
		{PF_Cmd_GPU_DEVICE_SETUP, "GPU_DEVICE_SETUP"},
		{PF_Cmd_GPU_DEVICE_SETDOWN, "GPU_DEVICE_SETDOWN"},
		{PF_Cmd_USER_CHANGED_PARAM, "USER_CHANGED_PARAM"},
		{PF_Cmd_UPDATE_PARAMS_UI, "UPDATE_PARAMS_UI"},
		{PF_Cmd_EVENT, "EVENT"},
		{PF_Cmd_ARBITRARY_CALLBACK, "ARBITRARY_CALLBACK"},
		{PF_Cmd_GET_EXTERNAL_DEPENDENCIES, "GET_EXTERNAL_DEPENDENCIES"},
		{PF_Cmd_QUERY_DYNAMIC_FLAGS, "QUERY_DYNAMIC_FLAGS"},
		{PF_Cmd_COMPLETELY_GENERAL, "COMPLETELY_GENERAL"},
	}};
	const auto found = std::find_if(kNames.begin(), kNames.end(), [&](const auto& entry) { return entry.first == selector; });
	return found == kNames.end() ? "" : found->second;
}

bool isRender(PF_Cmd selector) noexcept
{
	return selector == PF_Cmd_RENDER || selector == PF_Cmd_SMART_PRE_RENDER || selector == PF_Cmd_SMART_RENDER || selector == PF_Cmd_SMART_RENDER_GPU;
}

// ---- what the host states -----------------------------------------------------------------------------

/*! Whether a command brings the effect's own data on the host's main thread. In the others, the handle can be
    of another thread or point at nothing, and the probe states its address alone. */
bool ownsSequence(PF_Cmd selector) noexcept
{
	return selector == PF_Cmd_SEQUENCE_RESETUP || selector == PF_Cmd_SEQUENCE_FLATTEN || selector == PF_Cmd_SEQUENCE_SETDOWN || selector == PF_Cmd_GET_FLATTENED_SEQUENCE_DATA || selector == PF_Cmd_USER_CHANGED_PARAM;
}

double ratio(const PF_RationalScale& scale) noexcept
{
	return scale.den == 0 ? 0 : static_cast<double>(scale.num) / static_cast<double>(scale.den);
}

/*! The size and a checksum of a handle's bytes, so two lines show whether the data is the same. */
Fields handleFacts(const PF_InData& in, PF_Handle handle)
{
	Fields facts;
	facts.add("at", static_cast<const void*>(handle));
	if (handle == nullptr || in.utils == nullptr) {
		return facts;
	}
	const auto size = static_cast<std::size_t>(in.utils->host_get_handle_size(handle));
	facts.add("bytes", size);
	if (const auto* bytes = static_cast<const std::uint8_t*>(in.utils->host_lock_handle(handle))) {
		std::uint32_t sum = 2166136261u;
		for (std::size_t i = 0; i < size; ++i) {
			sum = (sum ^ bytes[i]) * 16777619u;
		}
		facts.add("sum", sum);
		in.utils->host_unlock_handle(handle);
	}
	return facts;
}

/*! The data that a render thread reads through a suite of its own. */
const void* constSequence(const PF_InData& in)
{
	const auto* suite = static_cast<const PF_EffectSequenceDataSuite1*>(acquireSuite(in.pica_basicP, kPFEffectSequenceDataSuite, kPFEffectSequenceDataSuiteVersion1));
	if (suite == nullptr) {
		return nullptr;
	}
	PF_ConstHandle data = nullptr;
	const PF_Err code = suite->PF_GetConstSequenceData(in.effect_ref, &data);
	releaseSuite(in.pica_basicP, kPFEffectSequenceDataSuite, kPFEffectSequenceDataSuiteVersion1);
	return code == PF_Err_NONE ? static_cast<const void*>(data) : nullptr;
}

Fields hostFacts(const PF_InData& in)
{
	Fields facts;
	facts.add("effect", static_cast<const void*>(in.effect_ref)).add("time", in.current_time).add("step", in.time_step).add("scale", in.time_scale).add("total", in.total_time);
	facts.add("local_step", in.local_time_step).add("width", in.width).add("height", in.height).add("quality", in.quality).add("field", in.field);
	facts.add("downsample", {ratio(in.downsample_x), ratio(in.downsample_y)}).add("pixel_aspect", ratio(in.pixel_aspect_ratio));
	facts.add("output_origin", {static_cast<double>(in.output_origin_x), static_cast<double>(in.output_origin_y)});
	facts.add("source_origin", {static_cast<double>(in.pre_effect_source_origin_x), static_cast<double>(in.pre_effect_source_origin_y)});
	return facts;
}

/*! How a channel lies in memory. */
enum class Channel { Unknown, Byte, Word, Float };

/*! Where red, green, blue, and alpha lie in a pixel's memory. */
using Order = std::array<std::size_t, 4>;
constexpr Order kArgb{1, 2, 3, 0};
constexpr Order kBgra{2, 1, 0, 3};

/*! A pixel as red, green, blue, and alpha, whatever the order of its memory is. */
void addPixel(Fields& facts, const char* key, const PF_EffectWorld& world, Channel channel, const Order& order, long row, long column)
{
	const auto* line = reinterpret_cast<const std::uint8_t*>(world.data) + static_cast<std::ptrdiff_t>(world.rowbytes) * row;
	std::array<double, 4> value{};
	for (std::size_t i = 0; i < value.size(); ++i) {
		const std::size_t at = static_cast<std::size_t>(column) * 4 + order[i];
		if (channel == Channel::Byte) {
			value[i] = line[at];
		} else if (channel == Channel::Word) {
			std::uint16_t word = 0;
			std::memcpy(&word, line + at * sizeof word, sizeof word);
			value[i] = word;
		} else {
			float number = 0;
			std::memcpy(&number, line + at * sizeof number, sizeof number);
			value[i] = static_cast<double>(number);
		}
	}
	facts.add(key, {value[0], value[1], value[2], value[3]});
}

Fields worldFacts(const PF_InData& in, PF_EffectWorld* world, bool readsPixels)
{
	Fields facts;
	if (world == nullptr) {
		return facts.add("none", true);
	}
	facts.add("data", static_cast<const void*>(world->data)).add("row_bytes", world->rowbytes).add("width", world->width).add("height", world->height);
	facts.add("origin", {static_cast<double>(world->origin_x), static_cast<double>(world->origin_y)}).add("flags", world->world_flags).add("pixel_aspect", ratio(world->pix_aspect_ratio));
	facts.add("extent", {static_cast<double>(world->extent_hint.left), static_cast<double>(world->extent_hint.top), static_cast<double>(world->extent_hint.right), static_cast<double>(world->extent_hint.bottom)});
	Channel channel = Channel::Unknown;
	Order order = kArgb;
	if (const auto* worlds = static_cast<const PF_WorldSuite2*>(acquireSuite(in.pica_basicP, kPFWorldSuite, kPFWorldSuiteVersion2))) {
		PF_PixelFormat format = PF_PixelFormat_INVALID;
		if (worlds->PF_GetPixelFormat(world, &format) == PF_Err_NONE) {
			facts.add("format", static_cast<long long>(format));
			channel = format == PF_PixelFormat_ARGB32 ? Channel::Byte : format == PF_PixelFormat_ARGB64 ? Channel::Word : format == PF_PixelFormat_ARGB128 ? Channel::Float : Channel::Unknown;
		}
		releaseSuite(in.pica_basicP, kPFWorldSuite, kPFWorldSuiteVersion2);
	}
	if (const auto* formats = static_cast<const PF_PixelFormatSuite1*>(acquireSuite(in.pica_basicP, kPFPixelFormatSuite, kPFPixelFormatSuiteVersion1))) {
		PrPixelFormat format = PrPixelFormat_Invalid;
		if (formats->GetPixelFormat(world, &format) == PF_Err_NONE) {
			facts.add("premiere_format", static_cast<long long>(format));
			order = kBgra;
			channel = format == PrPixelFormat_BGRA_4444_8u ? Channel::Byte : format == PrPixelFormat_BGRA_4444_32f ? Channel::Float : Channel::Unknown;
		}
		releaseSuite(in.pica_basicP, kPFPixelFormatSuite, kPFPixelFormatSuiteVersion1);
	}
	if (readsPixels && channel != Channel::Unknown && world->data != nullptr && world->width > 0 && world->height > 0) {
		// Two quarters of the memory from its first row on, and the middle. The test card has another color in each.
		addPixel(facts, "first_quarter", *world, channel, order, world->height / 4, world->width / 4);
		addPixel(facts, "last_quarter", *world, channel, order, world->height * 3 / 4, world->width / 4);
		addPixel(facts, "middle", *world, channel, order, world->height / 2, world->width / 2);
	}
	return facts;
}

Fields rectFacts(const PF_LRect& rect)
{
	return Fields().add("ltrb", {static_cast<double>(rect.left), static_cast<double>(rect.top), static_cast<double>(rect.right), static_cast<double>(rect.bottom)});
}

// ---- the host's functions, with a log around them -------------------------------------------------------

PF_Err watchedCheckout(PF_ProgPtr effect, PF_ParamIndex index, A_long id, const PF_RenderRequest* request, A_long time, A_long step, A_u_long scale, PF_CheckoutResult* result)
{
	const Frame& frame = *running;
	const PF_Err code = frame.preRender->checkout_layer(effect, index, id, request, time, step, scale, result);
	Fields facts;
	facts.add("call", frame.id).add("index", index).add("time", time).add("scale", scale).add("asked", rectFacts(request->rect)).add("error", code);
	if (code == PF_Err_NONE && result != nullptr) {
		facts.add("result", rectFacts(result->result_rect)).add("largest", rectFacts(result->max_result_rect)).add("solid", result->solid != FALSE);
		facts.add("pixel_aspect", ratio(result->par)).add("reference_width", result->ref_width).add("reference_height", result->ref_height);
	}
	write("checkout_layer", facts);
	return code;
}

PF_Err watchedPixels(PF_ProgPtr effect, A_long id, PF_EffectWorld** pixels)
{
	const Frame& frame = *running;
	const PF_Err code = frame.render->checkout_layer_pixels(effect, id, pixels);
	Fields facts;
	facts.add("call", frame.id).add("id", id).add("error", code);
	if (code == PF_Err_NONE && pixels != nullptr) {
		facts.add("world", worldFacts(*frame.call->in, *pixels, true));
	}
	write("layer_pixels", facts);
	return code;
}

PF_Err watchedOutput(PF_ProgPtr effect, PF_EffectWorld** output)
{
	Frame& frame = *running;
	const PF_Err code = frame.render->checkout_output(effect, output);
	Fields facts;
	facts.add("call", frame.id).add("error", code);
	if (code == PF_Err_NONE && output != nullptr) {
		frame.output = *output;
		facts.add("world", worldFacts(*frame.call->in, *output, false));
	}
	write("output", facts);
	return code;
}

PF_Err watchedAddParam(PF_ProgPtr effect, PF_ParamIndex index, PF_ParamDefPtr def)
{
	const Frame& frame = *running;
	const bool drawn = frame.givesControls && giveControl(*def);
	const PF_ParamDef placeholder = *def;
	const bool replaced = replacePlaceholder(*def);
	PF_Err code = frame.addParam(effect, index, def);
	write("add_param", Fields().add("name", def->PF_DEF_NAME).add("type", def->param_type).add("drawn", drawn).add("placeholder", replaced).add("error", code));
	if (code != PF_Err_NONE && replaced) {
		// The count of the parameters has to stay as AEGrip states it.
		*def = placeholder;
		code = frame.addParam(effect, index, def);
	}
	return code;
}

// ---- commands -------------------------------------------------------------------------------------------

/*! The suites an effect could ask for. The first word of a line's key is what the quirk registry asks. */
struct Asked {
	const char* name;
	int version;
};
constexpr Asked kAsked[]{
	{kPFWorldSuite, kPFWorldSuiteVersion1},
	{kPFWorldSuite, kPFWorldSuiteVersion2},
	{kPFPixelFormatSuite, 1},
	{kPFPixelFormatSuite, 2},
	{kPFIterate8Suite, 1},
	{kPFIterate8Suite, 2},
	{kPFIterate16Suite, 1},
	{kPFIterate16Suite, 2},
	{kPFIterateFloatSuite, 1},
	{kPFIterateFloatSuite, 2},
	{kPFWorldTransformSuite, 1},
	{kPFFillMatteSuite, 2},
	{"PF AE Channel Suite", 1},
	{kPFParamUtilsSuite, 3},
	{kPFColorParamSuite, 1},
	{kPFPointParamSuite, 1},
	{kPFAngleParamSuite, 1},
	{kPFPathQuerySuite, 1},
	{kPFPathDataSuite, 1},
	{kPFAppSuite, kPFAppSuiteVersion4},
	{kPFAppSuite, kPFAppSuiteVersion5},
	{kPFAppSuite, kPFAppSuiteVersion6},
	{kPFEffectUISuite, 1},
	{kPFEffectCustomUISuite, 1},
	{kPFEffectCustomUISuite, 2},
	{kPFEffectCustomUIOverlayThemeSuite, 1},
	{kPFEffectSequenceDataSuite, 1},
	{kPFGPUDeviceSuite, 1},
	{kDRAWBOT_DrawSuite, kDRAWBOT_DrawSuite_Version1},
	{kDRAWBOT_SurfaceSuite, kDRAWBOT_SurfaceSuite_Version2},
	{kPFUtilitySuite, kPFUtilitySuiteVersion4},
	{kPFUtilitySuite, kPFUtilitySuiteVersion9},
	{kAEGPUtilitySuite, kAEGPUtilitySuiteVersion6},
	{kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1},
	{kAEGPEffectSuite, kAEGPEffectSuiteVersion4},
	{kAEGPStreamSuite, kAEGPStreamSuiteVersion5},
	{kAEGPDynamicStreamSuite, kAEGPDynamicStreamSuiteVersion4},
	{kAEGPKeyframeSuite, kAEGPKeyframeSuiteVersion4},
	{kAEGPKeyframeSuite, kAEGPKeyframeSuiteVersion5},
	{kAEGPLayerSuite, kAEGPLayerSuiteVersion8},
	{kAEGPLightSuite, kAEGPLightSuiteVersion2},
	{kAEGPRenderSuite, kAEGPRenderSuiteVersion5},
#if defined(AEGRIP_HAS_PPRO_SDK)
	{kPrSDKGPUDeviceSuite, kPrSDKGPUDeviceSuiteVersion},
	{kPrSDKOpaqueEffectDataSuite, kPrSDKOpaqueEffectDataSuiteVersion2},
	{kPrSDKStringSuite, kPrSDKStringSuiteVersion},
	{kPrSDKTimeSuite, kPrSDKTimeSuiteVersion},
	{kPrSDKVideoSegmentSuite, kPrSDKVideoSegmentSuiteVersion4},
	{kPrSDKVideoSegmentSuite, kPrSDKVideoSegmentSuiteVersion},
#endif
};

void logHost(const PF_InData& in, const char* name)
{
	std::string application(4, ' ');
	const auto id = static_cast<std::uint32_t>(in.appl_id);
	for (std::size_t i = 0; i < application.size(); ++i) {
		application[i] = static_cast<char>((id >> (24 - 8 * i)) & 0xFF);
	}
	write("host", Fields().add("application", application).add("api_major", in.version.major).add("api_minor", in.version.minor).add("built_api_major", PF_AE_PLUG_IN_VERSION).add("built_api_minor", PF_AE_PLUG_IN_SUBVERS));
	for (const Asked& suite : kAsked) {
		const bool found = acquireSuite(in.pica_basicP, suite.name, suite.version) != nullptr;
		if (found) {
			releaseSuite(in.pica_basicP, suite.name, suite.version);
		}
		write("suite", Fields().add("name", suite.name).add("version", suite.version).add("found", found));
	}
	withSuite<PFAppSuite6>(kPFAppSuite, kPFAppSuiteVersion6, [](const PFAppSuite6& app, const PF_InData&) {
		if (app.PF_IsRenderEngine != nullptr) {
			PF_Boolean engine = FALSE;
			const PF_Err code = app.PF_IsRenderEngine(&engine);
			write("render_engine", Fields().add("error", code).add("answer", engine != FALSE));
		}
	});
	withSuite<AEGP_UtilitySuite6>(kAEGPUtilitySuite, kAEGPUtilitySuiteVersion6, [name](const AEGP_UtilitySuite6& utility, const PF_InData&) {
		AEGP_PluginID given = 0;
		const A_Err code = utility.AEGP_RegisterWithAEGP(nullptr, name, &given);
		write("register_aegp", Fields().add("error", code).add("id", given));
		if (code == A_Err_NONE) {
			plugin = given;
		}
	});
}

Fields eventFacts(const PF_EventExtra& extra)
{
	Fields facts;
	facts.add("type", extra.e_type).add("context", static_cast<const void*>(extra.contextH));
	if (extra.contextH != nullptr && *extra.contextH != nullptr) {
		const PF_Context& context = **extra.contextH;
		facts.add("window", static_cast<int>(context.w_type)).add("panel_number", static_cast<long long>(context.plugin_state[0]));
		if (context.w_type == PF_Window_EFFECT) {
			const PF_UnionableRect& row = extra.effect_win.current_frame;
			facts.add("row", extra.effect_win.index).add("area", static_cast<int>(extra.effect_win.area));
			facts.add("row_ltrb", {static_cast<double>(row.left), static_cast<double>(row.top), static_cast<double>(row.right), static_cast<double>(row.bottom)});
		}
	}
	if (extra.e_type == PF_Event_DO_CLICK || extra.e_type == PF_Event_DRAG) {
		const PF_DoClickEventInfo& click = extra.u.do_click;
		facts.add("at", {static_cast<double>(click.screen_point.h), static_cast<double>(click.screen_point.v)}).add("clicks", click.num_clicks);
		facts.add("sends_drag", click.send_drag != FALSE).add("last", click.last_time != FALSE);
	} else if (extra.e_type == PF_Event_KEYDOWN) {
		facts.add("key", extra.u.key_down.keycode);
	}
	return facts.add("in_flags", extra.evt_in_flags).add("out_flags", extra.evt_out_flags);
}

/*! What came with a command. */
Fields extraFacts(const EntryArguments& call)
{
	Fields facts;
	if (call.extra == nullptr && call.command != PF_Cmd_RENDER) {
		return facts;
	}
	switch (call.command) {
	case PF_Cmd_SMART_PRE_RENDER: {
		const PF_PreRenderInput& input = *static_cast<const PF_PreRenderExtra*>(call.extra)->input;
		return facts.add("asked", rectFacts(input.output_request.rect)).add("bits", input.bitdepth).add("gpu", input.what_gpu).add("gpu_data", input.gpu_data).add("device", input.device_index).add("keeps_rgb", input.output_request.preserve_rgb_of_zero_alpha != FALSE);
	}
	case PF_Cmd_SMART_RENDER:
	case PF_Cmd_SMART_RENDER_GPU: {
		const PF_SmartRenderInput& input = *static_cast<const PF_SmartRenderExtra*>(call.extra)->input;
		return facts.add("asked", rectFacts(input.output_request.rect)).add("bits", input.bitdepth).add("gpu", input.what_gpu).add("device", input.device_index);
	}
	case PF_Cmd_RENDER:
		if (call.params != nullptr) {
			facts.add("input", worldFacts(*call.in, &call.params[0]->u.ld, true));
		}
		return facts.add("output", worldFacts(*call.in, call.output, false));
	case PF_Cmd_GPU_DEVICE_SETUP: {
		const PF_GPUDeviceSetupInput& input = *static_cast<const PF_GPUDeviceSetupExtra*>(call.extra)->input;
		return facts.add("gpu", input.what_gpu).add("device", input.device_index);
	}
	case PF_Cmd_USER_CHANGED_PARAM:
		facts.add("index", static_cast<const PF_UserChangedParamExtra*>(call.extra)->param_index);
		// The pixels of the layer, if the host hands them over here. Only the address is safe to read.
		return call.params == nullptr ? facts : facts.add("layer_data", static_cast<const void*>(call.params[0]->u.ld.data)).add("layer_width", call.params[0]->u.ld.width);
	case PF_Cmd_EVENT:
		return eventFacts(*static_cast<const PF_EventExtra*>(call.extra));
	case PF_Cmd_ARBITRARY_CALLBACK: {
		const auto& arbitrary = *static_cast<const PF_ArbParamsExtra*>(call.extra);
		return facts.add("function", static_cast<int>(arbitrary.which_function)).add("id", arbitrary.id);
	}
	default:
		return facts;
	}
}

/*! What an answered command left behind. */
Fields answerFacts(const EntryArguments& call, const Frame& frame, bool leavesFlatPlace)
{
	Fields facts;
	if (call.command == PF_Cmd_SMART_PRE_RENDER && call.extra != nullptr) {
		const PF_PreRenderOutput& output = *static_cast<const PF_PreRenderExtra*>(call.extra)->output;
		facts.add("result", rectFacts(output.result_rect)).add("largest", rectFacts(output.max_result_rect)).add("gpu_possible", (output.flags & PF_RenderOutputFlag_GPU_RENDER_POSSIBLE) != 0);
	} else if (call.command == PF_Cmd_SMART_RENDER && frame.output != nullptr) {
		facts.add("written", worldFacts(*call.in, frame.output, true));
	} else if (call.command == PF_Cmd_RENDER) {
		facts.add("written", worldFacts(*call.in, call.output, true));
	} else if (call.command == PF_Cmd_EVENT && call.extra != nullptr) {
		facts.add("event", eventFacts(*static_cast<const PF_EventExtra*>(call.extra)));
	} else if (call.command == PF_Cmd_GET_FLATTENED_SEQUENCE_DATA && leavesFlatPlace) {
		// The place still holds what the host left there, and that may point at nothing (Q-AE-004).
		facts.add("place", static_cast<const void*>(call.out->sequence_data));
	} else if (call.command == PF_Cmd_SEQUENCE_SETUP || call.command == PF_Cmd_SEQUENCE_RESETUP || call.command == PF_Cmd_SEQUENCE_FLATTEN || call.command == PF_Cmd_GET_FLATTENED_SEQUENCE_DATA) {
		facts.add("sequence", handleFacts(*call.in, call.out->sequence_data));
	}
	return facts;
}

// ---- registration -----------------------------------------------------------------------------------------

/*! The host's registration function and the name to state, while `PluginDataEntryFunction2` runs. */
struct Registering {
	PF_PluginDataCB2 host{nullptr};
	const char* name{nullptr};
};
thread_local Registering registering;

A_Err registerUnderName(PF_PluginDataPtr data, const A_u_char* name, const A_u_char* matchName, const A_u_char* category, const A_u_char* entry, A_long kind, A_long major, A_long minor, A_long reserved, const A_u_char* url)
{
	const A_u_char* stated = registering.name == nullptr ? name : reinterpret_cast<const A_u_char*>(registering.name);
	const A_Err code = registering.host(data, stated, matchName, category, entry, kind, major, minor, reserved, url);
	write("registered", Fields().add("name", reinterpret_cast<const char*>(stated)).add("match_name", reinterpret_cast<const char*>(matchName)).add("api_major", major).add("api_minor", minor).add("error", code));
	return code;
}

}  // namespace

// ---- suites -------------------------------------------------------------------------------------------------

const EntryArguments* currentCall() noexcept
{
	return running == nullptr ? nullptr : running->call;
}

const void* acquireSuite(SPBasicSuite* basic, const char* name, int version) noexcept
{
	const void* suite = nullptr;
	return basic != nullptr && basic->AcquireSuite(name, version, &suite) == 0 ? suite : nullptr;
}

void releaseSuite(SPBasicSuite* basic, const char* name, int version) noexcept
{
	basic->ReleaseSuite(name, version);
}

AEGP_PluginID pluginId() noexcept
{
	return plugin;
}

// ---- Module --------------------------------------------------------------------------------------------------

Module::Module(aegrip::EffectModule::Make make, Options options) : effect_(make), options_(options)
{
	openLog(options_.name);
}

std::int32_t Module::handle(std::int32_t command, void* inData, void* outData, void** params, void* output, void* extra) noexcept
{
	const EntryArguments call{static_cast<PF_Cmd>(command), static_cast<PF_InData*>(inData), static_cast<PF_OutData*>(outData), reinterpret_cast<PF_ParamDef**>(params), static_cast<PF_LayerDef*>(output), extra};
	if (call.in == nullptr || call.out == nullptr) {
		return effect_.handle(command, inData, outData, params, output, extra);
	}
	Frame frame;
	frame.call = &call;
	frame.id = ++lastCall;
	const Running entered(frame);
	const bool render = isRender(call.command);
	const int beside = render ? renders.fetch_add(1) : renders.load();

	if (call.command == PF_Cmd_GLOBAL_SETUP) {
		noteMainThread();
	}
	Fields before;
	before.add("call", frame.id).add("selector", command).add("name", selectorName(call.command)).add("renders_beside", beside).add("in", hostFacts(*call.in));
	if (render) {
		// Handles belong to the host's main thread, so a render states the addresses only.
		before.add("sequence", static_cast<const void*>(call.in->sequence_data)).add("const_sequence", constSequence(*call.in)).add("footprint", footprint());
	} else if (ownsSequence(call.command)) {
		before.add("sequence", handleFacts(*call.in, call.in->sequence_data));
	} else {
		before.add("sequence", Fields().add("at", static_cast<const void*>(call.in->sequence_data)));
	}
	write("call", before.add("extra", extraFacts(call)));

	const double start = now();
	const std::int32_t code = answer(call);
	const double took = now() - start;

	Fields after;
	after.add("call", frame.id).add("name", selectorName(call.command)).add("took_ms", took).add("error", code).add("out_flags", call.out->out_flags).add("out_flags2", call.out->out_flags2);
	write("done", after.add("message", std::string(call.out->return_msg, strnlen(call.out->return_msg, sizeof call.out->return_msg))).add("extra", answerFacts(call, frame, options_.leavesFlatPlace)));
	if (render) {
		--renders;
	}
	return code;
}

std::int32_t Module::answer(const EntryArguments& call) noexcept
{
	const auto pass = [&](PF_InData* in, void* extra) {
		return effect_.handle(static_cast<std::int32_t>(call.command), in, call.out, reinterpret_cast<void**>(call.params), call.output, extra);
	};
	const bool drawsHere = options_.drawsInPremiere && !aegrip::HostProfile::forHost(static_cast<std::uint32_t>(call.in->appl_id), {call.in->version.major, call.in->version.minor}).supports(aegrip::Capability::CustomUI);
	switch (call.command) {
	case PF_Cmd_GLOBAL_SETUP: {
		const std::int32_t code = pass(call.in, call.extra);
		logHost(*call.in, options_.name);
		call.out->out_flags |= options_.undeclaredFlags;
		if (drawsHere) {
			call.out->out_flags |= PF_OutFlag_CUSTOM_UI;
		}
		return code;
	}
	case PF_Cmd_PARAMS_SETUP: {
		running->addParam = call.in->inter.add_param;
		running->givesControls = drawsHere;
		PF_InData in = *call.in;
		in.inter.add_param = &watchedAddParam;
		const std::int32_t code = pass(&in, call.extra);
		if (drawsHere) {
			registerPremierePanel(*call.in);
		}
		return code;
	}
	case PF_Cmd_EVENT:
		if (drawsHere && call.extra != nullptr) {
			drawPremierePanel(*call.in, *static_cast<PF_EventExtra*>(call.extra));
		}
		return pass(call.in, call.extra);
	case PF_Cmd_GET_FLATTENED_SEQUENCE_DATA:
		return options_.leavesFlatPlace ? PF_Err_NONE : pass(call.in, call.extra);
	case PF_Cmd_SMART_PRE_RENDER: {
		if (call.extra == nullptr) {
			return pass(call.in, call.extra);
		}
		PF_PreRenderExtra extra = *static_cast<PF_PreRenderExtra*>(call.extra);
		running->preRender = extra.cb;
		PF_PreRenderCallbacks watched = *extra.cb;
		watched.checkout_layer = &watchedCheckout;
		extra.cb = &watched;
		return pass(call.in, &extra);
	}
	case PF_Cmd_SMART_RENDER:
	case PF_Cmd_SMART_RENDER_GPU: {
		if (call.extra == nullptr) {
			return pass(call.in, call.extra);
		}
		PF_SmartRenderExtra extra = *static_cast<PF_SmartRenderExtra*>(call.extra);
		running->render = extra.cb;
		PF_SmartRenderCallbacks watched = *extra.cb;
		watched.checkout_layer_pixels = &watchedPixels;
		watched.checkout_output = &watchedOutput;
		extra.cb = &watched;
		return pass(call.in, &extra);
	}
	default:
		return pass(call.in, call.extra);
	}
}

std::int32_t Module::registerWith(void* data, void* callback, const char* host, const char* version) noexcept
{
	write("registration", Fields().add("host", host).add("version", version));
	registering = {reinterpret_cast<PF_PluginDataCB2>(callback), options_.registeredName};
	const std::int32_t code = effect_.registerWith(data, reinterpret_cast<void*>(&registerUnderName));
	registering = {};
	return code != 0 ? code : options_.registrationResult;
}

std::int32_t Module::gpuFilter(std::uint32_t hostVersion, std::int32_t* index, bool startup, void* suites, void* filter, void* info) noexcept
{
	write("gpu_filter_entry", Fields().add("host_version", hostVersion).add("index", index == nullptr ? -1 : *index).add("startup", startup));
	const std::int32_t code = effect_.gpuFilter(hostVersion, index, startup, suites, filter, info);
	write("gpu_filter_answer", Fields().add("error", code));
	if (code == 0 && startup) {
		watchGpuFilter(filter);
	}
	return code;
}

}  // namespace probe
