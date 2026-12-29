// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "AfterEffects.hpp"

#include "HostCall.hpp"
#include "Memory.hpp"
#include "Panels.hpp"

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#endif

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <thread>

namespace minihost {

namespace {

constexpr std::uint8_t kUntouched = 0xA5;
constexpr std::size_t kRowPadding = 16;

/*! The thread's index in a loop of the host, or -1 outside one. */
thread_local A_long loopIndex = -1;

PixelRect fromHost(const PF_LRect& r)
{
	return {r.left, r.top, r.right, r.bottom};
}

PF_LRect toHost(const PixelRect& r)
{
	return {r.left, r.top, r.right, r.bottom};
}

// ---- worlds -----------------------------------------------------------------------------------------

std::size_t pixelBytes(int bits)
{
	return static_cast<std::size_t>(bits) / 2;
}

/*! Adobe's software pixels hold alpha, red, green, and blue. A GPU frame holds blue, green, red, and
    alpha as floats. */
void encode(int bits, bool gpu, const PixelF& color, std::uint8_t* out)
{
	const float channels[4] = {gpu ? color.b : color.a, gpu ? color.g : color.r, gpu ? color.r : color.g, gpu ? color.a : color.b};
	for (int c = 0; c < 4; ++c) {
		if (bits == 8) {
			out[c] = static_cast<std::uint8_t>(std::lround(channels[c] * 255.0f));
		} else if (bits == 16) {
			reinterpret_cast<std::uint16_t*>(out)[c] = static_cast<std::uint16_t>(std::lround(channels[c] * 32768.0f));
		} else {
			reinterpret_cast<float*>(out)[c] = channels[c];
		}
	}
}

PixelF decode(int bits, bool gpu, const std::uint8_t* in)
{
	float channels[4];
	for (int c = 0; c < 4; ++c) {
		channels[c] = bits == 8 ? static_cast<float>(in[c]) / 255.0f : bits == 16 ? static_cast<float>(reinterpret_cast<const std::uint16_t*>(in)[c]) / 32768.0f : reinterpret_cast<const float*>(in)[c];
	}
	return gpu ? PixelF{channels[2], channels[1], channels[0], channels[3]} : PixelF{channels[1], channels[2], channels[3], channels[0]};
}

/*! A frame of the host. Adobe's structure comes first, so its address leads back here. */
struct World {
	PF_EffectWorld world{};
	Bytes bytes;
	PixelRect bounds;
	int bits{8};
	bool gpu{false};
#if defined(AEGRIP_HAS_METAL)
	aegrip::metal::MetalBuffer buffer;
#endif

	World(int depth, bool onGpu, const PixelRect& place) : bounds(place), bits(depth), gpu(onGpu)
	{
		const std::size_t row = pixelBytes(bits) * static_cast<std::size_t>(bounds.width()) + kRowPadding;
		bytes.assign(row * static_cast<std::size_t>(bounds.height()), kUntouched);
		world.reserved0 = this;
		world.world_flags = bits == 8 ? 0 : PF_WorldFlag_DEEP;
		world.data = gpu ? nullptr : reinterpret_cast<PF_PixelPtr>(bytes.data());
		world.rowbytes = static_cast<A_long>(row);
		world.width = bounds.width();
		world.height = bounds.height();
		world.pix_aspect_ratio = {1, 1};
		world.origin_x = bounds.left;
		world.origin_y = bounds.top;
	}
	World(const World&) = delete;
	World& operator=(const World&) = delete;

	std::uint8_t* pixel(int x, int y)
	{
		return bytes.data() + static_cast<std::size_t>(y - bounds.top) * static_cast<std::size_t>(world.rowbytes) + static_cast<std::size_t>(x - bounds.left) * pixelBytes(bits);
	}
	/*! Puts the finished bytes where a GPU kernel finds them. */
	void upload()
	{
#if defined(AEGRIP_HAS_METAL)
		if (gpu) {
			buffer = aegrip::metal::MetalContext::systemDefault()->newBuffer(bytes.size(), bytes.data());
		}
#endif
	}
	/*! Waits for the GPU and takes its result. */
	void download()
	{
#if defined(AEGRIP_HAS_METAL)
		if (gpu) {
			if (!aegrip::metal::MetalContext::systemDefault()->waitIdle().ok()) {
				broken("a command buffer on the host's queue failed");
			}
			std::memcpy(bytes.data(), buffer.contents(), bytes.size());
		}
#endif
	}
};

World& worldOf(const PF_EffectWorld* world)
{
	return *static_cast<World*>(world->reserved0);
}

// ---- calls ------------------------------------------------------------------------------------------

/*! A layer request and, in the render, its pixels. */
struct LayerJob {
	Checkout checkout;
	const Picture* picture{nullptr};
	PixelRect given;
	std::unique_ptr<World> world{};
	Bytes before;
	bool checkedIn{false};
};

}  // namespace

/*! A smart render in progress. */
struct SmartJob {
	const RenderSettings& settings;
	PixelRect layer;
	PixelRect requested;
	std::map<A_long, LayerJob> layers;
	std::unique_ptr<World> output;
	PixelRect result;
	Bytes dependencies;
	int bits{32};
	bool gpu{false};
};

AppliedEffect* runningEffect = nullptr;

Call& callOf(PF_ProgPtr reference, const char* function)
{
	static Call none;
	if (reference == nullptr) {
		broken(std::string(function) + " got no effect_ref");
		return none;
	}
	Call& call = *reinterpret_cast<Call*>(reference);
	if (std::string(function) != "abort" && call.thread != std::this_thread::get_id()) {
		broken(std::string(function) + " was called on another thread than its command");
	}
	return call;
}

namespace {

PF_Err checkoutParam(PF_ProgPtr reference, PF_ParamIndex index, A_long time, A_long step, A_u_long scale, PF_ParamDef* out)
{
	Call& call = callOf(reference, "checkout_param");
	if (call.scene == nullptr || index < 0 || static_cast<std::size_t>(index) >= call.scene->values.size()) {
		return PF_Err_INVALID_INDEX;
	}
	static_cast<void>(step);
	if (scale == 0) {
		broken("checkout_param got a time without a scale");
	}
	const double seconds = static_cast<double>(time) / static_cast<double>(scale);
	call.definitions[out] = index;
	call.checkedOut.insert(out);
	if (call.scene->values[static_cast<std::size_t>(index)].param_type == PF_Param_LAYER) {
		if (call.checkOutLayer) {
			return call.checkOutLayer(index, seconds, *out);
		}
		broken("checkout_param got a layer; smart render has its own call for it");
	}
	call.parameterTimes.push_back(seconds);
	const PF_Err error = call.scene->valueAt(index, seconds, *out);
	if (error == PF_Err_NONE && call.job != nullptr) {
		scalePoint(*out, call.job->settings.downsampleX, call.job->settings.downsampleY);
	}
	return error;
}

PF_Err checkinParam(PF_ProgPtr reference, PF_ParamDef* def)
{
	Call& call = callOf(reference, "checkin_param");
	if (call.checkedOut.erase(def) == 0) {
		broken("checkin_param got a definition that is not checked out");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	call.definitions.erase(def);
	if (def->param_type == PF_Param_LAYER && call.checkInLayer) {
		call.checkInLayer(*def);
	}
	call.scene->release(*def);
	return PF_Err_NONE;
}

PF_Err addParam(PF_ProgPtr reference, PF_ParamIndex index, PF_ParamDef* def)
{
	Call& call = callOf(reference, "add_param");
	if (call.command != PF_Cmd_PARAMS_SETUP || index != -1) {
		broken("add_param was called outside the parameter setup or with an index");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	for (const PF_ParamDef& other : call.setup->params) {
		if (other.uu.id == def->uu.id) {
			broken("two parameters have one ID");
		}
	}
	const char* text = def->param_type == PF_Param_POPUP ? def->u.pd.u.PF_DEF_NAMESPTR
		: def->param_type == PF_Param_CHECKBOX           ? def->u.bd.u.PF_DEF_NAMEPTR
		: def->param_type == PF_Param_BUTTON             ? def->u.button_d.u.PF_DEF_NAMESPTR
														 : "";
	if (def->param_type == PF_Param_ARBITRARY_DATA) {
		if (def->u.arb_d.dephault == nullptr || (def->u.arb_d.value != nullptr) != has(def->flags, PF_ParamFlag_USE_VALUE_FOR_OLD_PROJECTS)) {
			broken("an arbitrary parameter needs a default, and a value for old projects only");
		}
		if (!has(def->ui_flags, PF_PUI_CONTROL | PF_PUI_TOPIC | PF_PUI_NO_ECW_UI)) {
			broken("an arbitrary parameter needs a control or the flag for none");
		}
	}
	call.setup->params.push_back(*def);
	const char* kept = call.setup->paramTexts.emplace_back(text == nullptr ? "" : text).c_str();
	PF_ParamDef& own = call.setup->params.back();
	if (def->param_type == PF_Param_POPUP) {
		own.u.pd.u.PF_DEF_NAMESPTR = kept;
	} else if (def->param_type == PF_Param_CHECKBOX) {
		own.u.bd.u.PF_DEF_NAMEPTR = kept;
	} else if (def->param_type == PF_Param_BUTTON) {
		own.u.button_d.u.PF_DEF_NAMESPTR = kept;
	}
	return PF_Err_NONE;
}

/*! Notes the panels whose events the effect wants. */
PF_Err registerPanels(PF_ProgPtr reference, PF_CustomUIInfo* info)
{
	const Call& call = callOf(reference, "register_ui");
	if (call.setup == nullptr || call.command != PF_Cmd_PARAMS_SETUP || !has(call.setup->flags, PF_OutFlag_CUSTOM_UI)) {
		broken("register_ui was called outside PARAMS_SETUP or without PF_OutFlag_CUSTOM_UI");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	call.setup->panelEvents = info->events;
	return PF_Err_NONE;
}

PF_Err abortCheck(PF_ProgPtr reference)
{
	Call& call = callOf(reference, "abort");
	const bool mayAsk = loopIndex == 0 || (loopIndex == -1 && call.thread == std::this_thread::get_id());
	if (!mayAsk || !call.cancelled) {
		broken("abort was called on a thread that may not call it");
		return PF_Err_NONE;
	}
	return call.cancelled() ? PF_Interrupt_CANCEL : PF_Err_NONE;
}

// ---- smart render -----------------------------------------------------------------------------------

PF_Err checkoutLayer(PF_ProgPtr reference, PF_ParamIndex index, A_long id, const PF_RenderRequest* request, A_long time, A_long, A_u_long scale, PF_CheckoutResult* out)
{
	Call& call = callOf(reference, "checkout_layer");
	SmartJob& job = *call.job;
	*out = {};
	if (id <= 0 || job.layers.count(id) != 0) {
		broken("checkout_layer got an ID that is not positive or not new");
	}
	if (index != 0 && call.scene->values.at(static_cast<std::size_t>(index)).param_type != PF_Param_LAYER) {
		broken("checkout_layer got a parameter that is no layer");
		return PF_Err_INVALID_INDEX;
	}
	LayerJob& layer = job.layers[id];
	layer.checkout = {index, id, fromHost(request->rect), static_cast<double>(time) / static_cast<double>(scale), *request};
	const auto found = call.scene->layers.find(index);
	if (found == call.scene->layers.end()) {
		return PF_Err_NONE;
	}
	layer.picture = &found->second;
	const PixelRect frame{0, 0, (found->second.width + job.settings.downsampleX - 1) / job.settings.downsampleX, (found->second.height + job.settings.downsampleY - 1) / job.settings.downsampleY};
	const PixelRect all = found->second.extent ? frame.intersect(found->second.extent(layer.checkout.seconds)) : frame;
	layer.given = all.intersect(layer.checkout.asked);
	out->result_rect = toHost(layer.given);
	out->max_result_rect = toHost(all);
	out->par = job.settings.pixelAspect;
	out->ref_width = found->second.width;
	out->ref_height = found->second.height;
	return PF_Err_NONE;
}

PF_Err mixGuid(PF_ProgPtr reference, A_u_long size, const void* bytes)
{
	SmartJob& job = *callOf(reference, "GuidMixInPtr").job;
	const auto* first = static_cast<const std::uint8_t*>(bytes);
	job.dependencies.insert(job.dependencies.end(), first, first + size);
	return PF_Err_NONE;
}

PF_Err checkoutPixels(PF_ProgPtr reference, A_long id, PF_EffectWorld** out)
{
	SmartJob& job = *callOf(reference, "checkout_layer_pixels").job;
	const auto found = job.layers.find(id);
	if (found == job.layers.end() || found->second.world != nullptr) {
		broken("checkout_layer_pixels got an ID that is unknown or already used");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	LayerJob& layer = found->second;
	*out = nullptr;
	if (layer.given.empty()) {
		return PF_Err_NONE;
	}
	layer.world = std::make_unique<World>(job.bits, job.gpu, layer.given.grownBy(job.settings.margin));
	for (int y = layer.world->bounds.top; y < layer.world->bounds.bottom; ++y) {
		for (int x = layer.world->bounds.left; x < layer.world->bounds.right; ++x) {
			const double fullX = (x + 0.5) * job.settings.downsampleX;
			const double fullY = (y + 0.5) * job.settings.downsampleY;
			const bool inside = fullX >= 0 && fullY >= 0 && fullX < layer.picture->width && fullY < layer.picture->height;
			encode(job.bits, job.gpu, inside ? layer.picture->color(fullX, fullY, layer.checkout.seconds) : PixelF{}, layer.world->pixel(x, y));
		}
	}
	layer.before = layer.world->bytes;
	layer.world->upload();
	*out = &layer.world->world;
	return PF_Err_NONE;
}

PF_Err checkinPixels(PF_ProgPtr reference, A_long id)
{
	SmartJob& job = *callOf(reference, "checkin_layer_pixels").job;
	const auto found = job.layers.find(id);
	if (found == job.layers.end() || found->second.checkedIn) {
		broken("checkin_layer_pixels got an ID that is not checked out");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	LayerJob& layer = found->second;
	layer.checkedIn = true;
	if (layer.world != nullptr) {
		layer.world->download();
		if (layer.world->bytes != layer.before) {
			broken("the render wrote to a layer");
		}
	}
	return PF_Err_NONE;
}

PF_Err checkoutOutput(PF_ProgPtr reference, PF_EffectWorld** out)
{
	SmartJob& job = *callOf(reference, "checkout_output").job;
	const bool hasLayer = job.layers.empty() || std::any_of(job.layers.begin(), job.layers.end(), [](const auto& entry) { return entry.second.world != nullptr || entry.second.given.empty(); });
	if (!hasLayer || job.output != nullptr) {
		broken("checkout_output was called before a layer or twice");
	}
	job.output = std::make_unique<World>(job.bits, job.gpu, job.result.grownBy(job.settings.margin));
	job.output->upload();
	*out = &job.output->world;
	return PF_Err_NONE;
}

// ---- suites -----------------------------------------------------------------------------------------

PF_Err pixelFormat(const PF_EffectWorld* world, PF_PixelFormat* out)
{
	const World& host = worldOf(world);
	*out = host.gpu ? PF_PixelFormat_GPU_BGRA128 : host.bits == 8 ? PF_PixelFormat_ARGB32 : host.bits == 16 ? PF_PixelFormat_ARGB64 : PF_PixelFormat_ARGB128;
	return PF_Err_NONE;
}

/*! Runs the work on threads of the host. The calling thread only waits. */
PF_Err iterateGeneric(A_long count, void* context, PF_Err (*work)(void*, A_long, A_long, A_long))
{
	std::atomic<A_long> next{0};
	std::atomic<PF_Err> error{PF_Err_NONE};
	std::vector<std::thread> threads;
	for (A_long thread = 0; thread < std::min<A_long>(count, 4); ++thread) {
		threads.emplace_back([&, thread] {
			loopIndex = thread;
			for (A_long i = next++; i < count && error == PF_Err_NONE; i = next++) {
				if (const PF_Err failed = work(context, thread, i, count)) {
					error = failed;
				}
			}
		});
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	return error;
}

int parameterOf(Call& call, const PF_ParamDef* def)
{
	const auto found = call.definitions.find(def);
	if (found == call.definitions.end()) {
		broken("a suite got a definition that is not the host's");
		return 0;
	}
	return found->second;
}

PF_Err exactColor(PF_ProgPtr reference, const PF_ParamDef* def, PF_PixelFloat* out)
{
	Call& call = callOf(reference, "PF_GetFloatingPointColorFromColorDef");
	const auto exact = call.scene->colors.find(parameterOf(call, def));
	const auto& color = def->u.cd.value;
	*out = exact != call.scene->colors.end() ? exact->second : PF_PixelFloat{1.0f, static_cast<float>(color.red) / 255.0f, static_cast<float>(color.green) / 255.0f, static_cast<float>(color.blue) / 255.0f};
	return PF_Err_NONE;
}

PF_Err exactPoint(PF_ProgPtr reference, const PF_ParamDef* def, A_FloatPoint* out)
{
	parameterOf(callOf(reference, "PF_GetFloatingPointValueFromPointDef"), def);
	*out = {def->u.td.x_value / 65536.0, def->u.td.y_value / 65536.0};
	return PF_Err_NONE;
}

PF_Err exactAngle(PF_ProgPtr reference, const PF_ParamDef* def, A_FpLong* out)
{
	parameterOf(callOf(reference, "PF_GetFloatingPointValueFromAngleDef"), def);
	*out = def->u.ad.value / 65536.0;
	return PF_Err_NONE;
}

}  // namespace

PF_Err updateParamUI(PF_ProgPtr reference, PF_ParamIndex index, const PF_ParamDef* def)
{
	Call& call = callOf(reference, "PF_UpdateParamUI");
	if (call.effect == nullptr || (call.command != PF_Cmd_UPDATE_PARAMS_UI && call.command != PF_Cmd_USER_CHANGED_PARAM)) {
		broken("PF_UpdateParamUI was called outside a command of the user interface");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	if (index < 1 || call.definitions.count(def) != 0) {
		broken("PF_UpdateParamUI got the input layer or the host's own definition");
	}
	PF_ParamDef& shown = call.effect->state.values.at(static_cast<std::size_t>(index));
	shown.ui_flags = def->ui_flags;
	std::memcpy(shown.PF_DEF_NAME, def->PF_DEF_NAME, sizeof shown.PF_DEF_NAME);
	if (def->param_type == PF_Param_POPUP && def->u.pd.u.PF_DEF_NAMESPTR != shown.u.pd.u.PF_DEF_NAMESPTR) {
		shown.u.pd.num_choices = def->u.pd.num_choices;
		shown.u.pd.u.PF_DEF_NAMESPTR = def->u.pd.u.PF_DEF_NAMESPTR;
		call.effect->entries[index] = def->u.pd.u.PF_DEF_NAMESPTR;
		if (std::count(call.effect->entries[index].begin(), call.effect->entries[index].end(), '|') + 1 != def->u.pd.num_choices) {
			broken("a popup's number of entries is not that of its text");
		}
	}
	call.effect->shown[index] = shown;
	return PF_Err_NONE;
}

namespace {

/*! The keyframes of a parameter, for the functions of the user interface. */
const std::vector<double>& keysOf(PF_ProgPtr reference, PF_ParamIndex index)
{
	static const std::vector<double> none;
	const Call& call = callOf(reference, "a keyframe function");
	if (call.effect == nullptr) {
		broken("a keyframe function was called outside a command of the user interface");
		return none;
	}
	const auto found = call.effect->state.keys.find(static_cast<int>(index));
	return found == call.effect->state.keys.end() ? none : found->second;
}

PF_Err keyCount(PF_ProgPtr reference, PF_ParamIndex index, PF_KeyIndex* count)
{
	const std::vector<double>& keys = keysOf(reference, index);
	*count = keys.empty() ? PF_KeyIndex_NONE : static_cast<PF_KeyIndex>(keys.size());
	return PF_Err_NONE;
}

PF_Err keyTime(PF_ProgPtr reference, PF_ParamIndex index, PF_KeyIndex key, A_long* time, A_u_long* scale)
{
	const std::vector<double>& keys = keysOf(reference, index);
	if (key < 0 || static_cast<std::size_t>(key) >= keys.size()) {
		broken("a keyframe that does not exist was asked for");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	*scale = 24000;
	*time = static_cast<A_long>(std::lround(keys[static_cast<std::size_t>(key)] * 24000));
	return PF_Err_NONE;
}

PF_Err checkOutMask(PF_ProgPtr reference, PF_PathID id, A_long, A_long, A_u_long, PF_PathOutlinePtr* out)
{
	Call& call = callOf(reference, "PF_CheckoutPath");
	const auto found = call.scene->masks.find(id);
	if (found == call.scene->masks.end()) {
		*out = nullptr;
		return PF_Err_NONE;
	}
	++call.references;
	*out = reinterpret_cast<PF_PathOutlinePtr>(const_cast<Mask*>(&found->second));
	return PF_Err_NONE;
}

PF_Err checkInMask(PF_ProgPtr reference, PF_PathID, PF_Boolean changed, PF_PathOutlinePtr)
{
	if (changed != FALSE) {
		broken("a render changed a mask");
	}
	--callOf(reference, "PF_CheckinPath").references;
	return PF_Err_NONE;
}

const Mask& maskOf(PF_PathOutlinePtr outline)
{
	return *reinterpret_cast<const Mask*>(outline);
}

PF_Err maskIsOpen(PF_ProgPtr, PF_PathOutlinePtr outline, PF_Boolean* open)
{
	*open = maskOf(outline).open ? TRUE : FALSE;
	return PF_Err_NONE;
}

PF_Err maskSegments(PF_ProgPtr, PF_PathOutlinePtr outline, A_long* count)
{
	const Mask& mask = maskOf(outline);
	*count = static_cast<A_long>(mask.vertices.size()) - (mask.open ? 1 : 0);
	return PF_Err_NONE;
}

PF_Err maskVertex(PF_ProgPtr, PF_PathOutlinePtr outline, A_long index, PF_PathVertex* vertex)
{
	const Mask& mask = maskOf(outline);
	const auto count = static_cast<A_long>(mask.vertices.size());
	if (index < 0 || index > (mask.open ? count - 1 : count)) {
		broken("a vertex that does not exist was asked for");
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	*vertex = mask.vertices[static_cast<std::size_t>(index % count)];
	return PF_Err_NONE;
}

PF_Err constSequence(PF_ProgPtr reference, PF_ConstHandle* out)
{
	const Call& call = callOf(reference, "PF_GetConstSequenceData");
	const bool flat = call.job != nullptr && call.job->settings.flatSequence;
	*out = const_cast<PF_ConstHandle>(reinterpret_cast<void**>(flat ? call.scene->flatSequence : call.scene->sequence));
	return PF_Err_NONE;
}

#if defined(AEGRIP_HAS_METAL)

PF_Err gpuDevice(PF_ProgPtr, A_u_long, PF_GPUDeviceInfo* out)
{
	const auto context = aegrip::metal::MetalContext::systemDefault();
	*out = {};
	out->device_framework = PF_GPU_Framework_METAL;
	out->compatibleB = TRUE;
	out->devicePV = context->device();
	out->command_queuePV = context->queue();
	return PF_Err_NONE;
}

PF_Err gpuData(PF_ProgPtr, PF_EffectWorld* world, void** out)
{
	*out = worldOf(world).buffer.handle();
	return PF_Err_NONE;
}

#endif

/*! A reference the plug-in has to free. */
struct Reference {
	Call* call;
	int index;
};

A_Err registerPlugin(AEGP_GlobalRefcon, const A_char* name, AEGP_PluginID* out)
{
	*out = 77;
	static_cast<void>(name);
	return A_Err_NONE;
}

A_Err effectReference(AEGP_PluginID plugin, PF_ProgPtr reference, AEGP_EffectRefH* out)
{
	Call& call = callOf(reference, "AEGP_GetNewEffectForEffect");
	if (plugin != 77 || call.effect == nullptr) {
		broken("an AEGP suite got a wrong plug-in ID or no effect");
	}
	++call.references;
	*out = reinterpret_cast<AEGP_EffectRefH>(new Reference{&call, CompositionLayer::kThisEffect});
	return A_Err_NONE;
}

A_Err streamReference(AEGP_PluginID, AEGP_EffectRefH effect, PF_ParamIndex index, AEGP_StreamRefH* out)
{
	Call* call = reinterpret_cast<Reference*>(effect)->call;
	++call->references;
	*out = reinterpret_cast<AEGP_StreamRefH>(new Reference{call, index});
	return A_Err_NONE;
}

template <typename Handle>
A_Err freeReference(Handle handle)
{
	auto* reference = reinterpret_cast<Reference*>(handle);
	--reference->call->references;
	delete reference;
	return A_Err_NONE;
}

/*! Puts a stream's value into a definition. */
void putStreamValue(const AEGP_StreamVal2& value, PF_ParamDef& def)
{
	const auto fixed = [](double number) { return static_cast<PF_Fixed>(std::lround(number * 65536)); };
	const auto byte = [](double part) { return static_cast<A_u_char>(std::lround(std::clamp(part, 0.0, 1.0) * 255)); };
	switch (def.param_type) {
	case PF_Param_FLOAT_SLIDER:
		def.u.fs_d.value = value.one_d;
		break;
	case PF_Param_ANGLE:
		def.u.ad.value = fixed(value.one_d);
		break;
	case PF_Param_CHECKBOX:
		def.u.bd.value = static_cast<PF_ParamValue>(value.one_d);
		break;
	case PF_Param_POPUP:
		def.u.pd.value = static_cast<PF_ParamValue>(value.one_d);
		break;
	case PF_Param_COLOR:
		def.u.cd.value = {255, byte(value.color.redF), byte(value.color.greenF), byte(value.color.blueF)};
		break;
	case PF_Param_POINT:
		def.u.td.x_value = fixed(value.two_d.x);
		def.u.td.y_value = fixed(value.two_d.y);
		break;
	case PF_Param_POINT_3D:
		def.u.point3d_d.x_value = value.three_d.x;
		def.u.point3d_d.y_value = value.three_d.y;
		def.u.point3d_d.z_value = value.three_d.z;
		break;
	default:
		broken("a keyframe of a parameter type without a stream value");
	}
}

/*! The value between two keyframes, on a straight line. */
AEGP_StreamVal2 between(const std::map<double, AEGP_StreamVal2>& keys, double seconds)
{
	const auto next = keys.lower_bound(seconds);
	if (next == keys.begin()) {
		return next->second;
	}
	const auto last = std::prev(next);
	if (next == keys.end()) {
		return last->second;
	}
	const double part = (seconds - last->first) / (next->first - last->first);
	AEGP_StreamVal2 out = last->second;
	// The four numbers of a color are the largest value a parameter has.
	const auto mix = [part](double a, double b) { return a + (b - a) * part; };
	out.color = {mix(out.color.alphaF, next->second.color.alphaF), mix(out.color.redF, next->second.color.redF), mix(out.color.greenF, next->second.color.greenF), mix(out.color.blueF, next->second.color.blueF)};
	return out;
}

/*! Shows the changed keyframes of a stream to the renders and to the functions of the user interface. */
void applyKeyframes(AppliedEffect& effect, int index)
{
	const auto& keys = effect.keyframes[index];
	std::vector<double>& times = effect.state.keys[index];
	times.clear();
	for (const auto& [time, value] : keys) {
		times.push_back(time);
	}
	if (keys.empty()) {
		effect.state.animated.erase(index);
		return;
	}
	effect.state.colors.erase(index);
	effect.state.animated[index] = [keys](double seconds, PF_ParamDef& def) { putStreamValue(between(keys, seconds), def); };
}

void applyKeyframes(const Reference& reference)
{
	applyKeyframes(*reference.call->effect, static_cast<int>(reference.index));
}

/*! The keyframes of a stream. The ones a test placed count from the first look on. */
std::map<double, AEGP_StreamVal2>& keyframesOf(const Reference& reference)
{
	AppliedEffect& effect = *reference.call->effect;
	const auto [found, isNew] = effect.keyframes.try_emplace(reference.index);
	const auto placed = effect.state.keys.find(reference.index);
	if (isNew && placed != effect.state.keys.end()) {
		for (const double time : placed->second) {
			found->second[time] = {};
		}
	}
	return found->second;
}

A_Err insertKeyframe(AEGP_StreamRefH stream, AEGP_LTimeMode mode, const A_Time* time, AEGP_KeyframeIndex* index)
{
	const auto& reference = *reinterpret_cast<const Reference*>(stream);
	if (mode != AEGP_LTimeMode_LayerTime || time->scale == 0) {
		broken("AEGP_InsertKeyframe got a time that is not a layer time");
		return A_Err_PARAMETER;
	}
	auto& keys = keyframesOf(reference);
	const auto [key, inserted] = keys.try_emplace(static_cast<double>(time->value) / static_cast<double>(time->scale));
	*index = static_cast<AEGP_KeyframeIndex>(std::distance(keys.begin(), key));
	applyKeyframes(reference);
	return A_Err_NONE;
}

A_Err keyframeCount(AEGP_StreamRefH stream, A_long* count)
{
	*count = static_cast<A_long>(keyframesOf(*reinterpret_cast<const Reference*>(stream)).size());
	return A_Err_NONE;
}

/*! The place of a keyframe, or null for an index that does not exist. */
std::map<double, AEGP_StreamVal2>::iterator keyframeAt(const Reference& reference, AEGP_KeyframeIndex index)
{
	auto& keys = keyframesOf(reference);
	if (index < 0 || index >= static_cast<AEGP_KeyframeIndex>(keys.size())) {
		broken("a keyframe that does not exist was named");
		return keys.end();
	}
	return std::next(keys.begin(), index);
}

A_Err keyframeTime(AEGP_StreamRefH stream, AEGP_KeyframeIndex index, AEGP_LTimeMode, A_Time* time)
{
	const auto& reference = *reinterpret_cast<const Reference*>(stream);
	const auto key = keyframeAt(reference, index);
	if (key == keyframesOf(reference).end()) {
		return A_Err_PARAMETER;
	}
	*time = {static_cast<A_long>(std::lround(key->first * 24000)), 24000};
	return A_Err_NONE;
}

A_Err deleteKeyframe(AEGP_StreamRefH stream, AEGP_KeyframeIndex index)
{
	const auto& reference = *reinterpret_cast<const Reference*>(stream);
	const auto key = keyframeAt(reference, index);
	if (key == keyframesOf(reference).end()) {
		return A_Err_PARAMETER;
	}
	keyframesOf(reference).erase(key);
	applyKeyframes(reference);
	return A_Err_NONE;
}

int openUndoGroups = 0;

A_Err startUndoGroup(const A_char*)
{
	if (runningEffect == nullptr) {
		broken("AEGP_StartUndoGroup outside a command of an effect");
		return A_Err_PARAMETER;
	}
	++runningEffect->undoGroups;
	++openUndoGroups;
	return A_Err_NONE;
}

A_Err endUndoGroup()
{
	if (--openUndoGroups < 0) {
		broken("AEGP_EndUndoGroup without a start");
	}
	return A_Err_NONE;
}

A_Err setKeyframeValue(AEGP_StreamRefH stream, AEGP_KeyframeIndex index, const AEGP_StreamValue2* value)
{
	const auto& reference = *reinterpret_cast<const Reference*>(stream);
	const auto key = keyframeAt(reference, index);
	if (key == keyframesOf(reference).end()) {
		return A_Err_PARAMETER;
	}
	key->second = value->val;
	applyKeyframes(reference);
	return A_Err_NONE;
}

A_Err runScript(AEGP_PluginID plugin, const A_char* script, A_Boolean, AEGP_MemHandle* answer, AEGP_MemHandle* problem)
{
	if (plugin != 77 || runningEffect == nullptr) {
		broken("AEGP_ExecuteScript got a wrong plug-in ID, or no command of an effect runs");
		return A_Err_PARAMETER;
	}
	runningEffect->scripts.push_back(script);
	*answer = reinterpret_cast<AEGP_MemHandle>(newHandle({'w', 'o', 'r', 'd', 0}));
	*problem = reinterpret_cast<AEGP_MemHandle>(newHandle({0}));
	return A_Err_NONE;
}

A_Err streamFlags(AEGP_StreamRefH stream, AEGP_DynStreamFlags* out)
{
	const auto& reference = *reinterpret_cast<const Reference*>(stream);
	*out = reference.call->effect->hidden.count(reference.index) != 0 ? AEGP_DynStreamFlag_HIDDEN : 0;
	return A_Err_NONE;
}

A_Err setStreamFlag(AEGP_StreamRefH stream, AEGP_DynStreamFlags flag, A_Boolean undoable, A_Boolean on)
{
	const auto& reference = *reinterpret_cast<const Reference*>(stream);
	if (flag != AEGP_DynStreamFlag_HIDDEN || undoable != FALSE) {
		broken("AEGP_SetDynamicStreamFlag got another flag than hidden, or an undoable change");
	}
	std::set<int>& hidden = reference.call->effect->hidden;
	if ((hidden.count(reference.index) != 0) == (on != FALSE)) {
		broken("AEGP_SetDynamicStreamFlag changed nothing");
	}
	if (on != FALSE) {
		hidden.insert(reference.index);
	} else {
		hidden.erase(reference.index);
	}
	return A_Err_NONE;
}

// ---- the composition ------------------------------------------------------------------------------------

/*! The composition of the effect that asked last on this thread. */
thread_local const Composition* currentComposition = nullptr;
/*! Stands for the effect's own layer. */
const CompositionLayer kOwnLayer{AEGP_ObjectType_AV, AEGP_LightType_NONE, {}, true, {}, 0, 0, 0, 0, {CompositionLayer::kThisEffect}};

const CompositionLayer& layerOf(AEGP_LayerH layer)
{
	return *reinterpret_cast<const CompositionLayer*>(layer);
}

AEGP_LayerH handleOf(const CompositionLayer& layer)
{
	return reinterpret_cast<AEGP_LayerH>(const_cast<CompositionLayer*>(&layer));
}

double secondsOf(const A_Time& time)
{
	return static_cast<double>(time.value) / static_cast<double>(time.scale);
}

const Composition& compositionOf(PF_ProgPtr reference, const char* function)
{
	const Call& call = callOf(reference, function);
	if (call.command == PF_Cmd_USER_CHANGED_PARAM && call.effect != nullptr) {
		currentComposition = &call.effect->state.composition;
		return *currentComposition;
	}
	if (call.command != PF_Cmd_SMART_PRE_RENDER || call.scene == nullptr) {
		broken(std::string(function) + " was called outside a render");
	}
	currentComposition = &call.scene->composition;
	return *currentComposition;
}

void needsFlag(PF_ProgPtr reference, long flag, const char* what)
{
	if (!has(callOf(reference, what).plugin->flags2, flag)) {
		broken(std::string(what) + " was called without its flag");
	}
}

/*! The command that asked for the effect's layer last on this thread. */
thread_local Call* layerCall = nullptr;

A_Err effectLayer(PF_ProgPtr reference, AEGP_LayerH* out)
{
	layerCall = &callOf(reference, "AEGP_GetEffectLayer");
	compositionOf(reference, "AEGP_GetEffectLayer");
	*out = handleOf(kOwnLayer);
	return A_Err_NONE;
}

A_Err layerStream(AEGP_PluginID plugin, AEGP_LayerH layer, AEGP_LayerStream which, AEGP_StreamRefH* out)
{
	if (plugin != 77 || layerCall == nullptr || layer != handleOf(kOwnLayer) || which != AEGP_LayerStream_TIME_REMAP) {
		broken("AEGP_GetNewLayerStream got a wrong plug-in ID, another layer, or another stream than time remapping");
		return A_Err_PARAMETER;
	}
	++layerCall->references;
	*out = reinterpret_cast<AEGP_StreamRefH>(new Reference{layerCall, 0});
	return A_Err_NONE;
}

/*! The layer plays twice as fast as its source. */
A_Err streamValue(AEGP_PluginID, AEGP_StreamRefH stream, AEGP_LTimeMode, const A_Time* time, A_Boolean, AEGP_StreamValue2* out)
{
	++reinterpret_cast<Reference*>(stream)->call->references;
	out->streamH = stream;
	out->val.one_d = 2 * secondsOf(*time);
	return A_Err_NONE;
}

A_Err freeStreamValue(AEGP_StreamValue2* value)
{
	--reinterpret_cast<Reference*>(value->streamH)->call->references;
	return A_Err_NONE;
}

A_Err effectCompositionTime(PF_ProgPtr reference, A_long time, A_u_long scale, A_Time* out)
{
	const Composition& composition = compositionOf(reference, "AEGP_ConvertEffectToCompTime");
	*out = {time + static_cast<A_long>(std::lround(composition.layerStart * static_cast<double>(scale))), scale};
	return A_Err_NONE;
}

A_Err effectCamera(PF_ProgPtr reference, const A_Time*, AEGP_LayerH* out)
{
	const Composition& composition = compositionOf(reference, "AEGP_GetEffectCamera");
	needsFlag(reference, PF_OutFlag2_I_USE_3D_CAMERA, "AEGP_GetEffectCamera");
	*out = composition.camera ? handleOf(*composition.camera) : nullptr;
	return A_Err_NONE;
}

A_Err effectCameraMatrix(PF_ProgPtr reference, const A_Time* time, A_Matrix4* matrix, A_FpLong* distance, A_short* width, A_short* height)
{
	const Composition& composition = compositionOf(reference, "AEGP_GetEffectCameraMatrix");
	*matrix = composition.camera.value().toWorld(secondsOf(*time));
	*distance = composition.distanceToImagePlane;
	*width = composition.imageWidth;
	*height = composition.imageHeight;
	return A_Err_NONE;
}

A_Err layerComposition(AEGP_LayerH, AEGP_CompH* out)
{
	*out = reinterpret_cast<AEGP_CompH>(const_cast<Composition*>(currentComposition));
	return A_Err_NONE;
}

A_Err layerCount(AEGP_CompH composition, A_long* out)
{
	*out = static_cast<A_long>(reinterpret_cast<const Composition*>(composition)->layers.size()) + 1;
	return A_Err_NONE;
}

A_Err layerByIndex(AEGP_CompH composition, A_long index, AEGP_LayerH* out)
{
	const std::vector<CompositionLayer>& layers = reinterpret_cast<const Composition*>(composition)->layers;
	*out = handleOf(static_cast<std::size_t>(index) < layers.size() ? layers[static_cast<std::size_t>(index)] : kOwnLayer);
	return A_Err_NONE;
}

A_Err layerStart(AEGP_LayerH layer, AEGP_LTimeMode mode, A_Time* out)
{
	if (mode != AEGP_LTimeMode_CompTime) {
		broken("AEGP_GetLayerInPoint was not asked in composition time");
	}
	const double start = layer == handleOf(kOwnLayer) ? currentComposition->layerStart : layerOf(layer).start;
	*out = {static_cast<A_long>(std::lround(start * 24000)), 24000};
	return A_Err_NONE;
}

A_Err layerTime(AEGP_LayerH layer, const A_Time* time, A_Time* out)
{
	const double start = layer == handleOf(kOwnLayer) ? currentComposition->layerStart : layerOf(layer).start;
	*out = {time->value - static_cast<A_long>(std::lround(start * static_cast<double>(time->scale))), time->scale};
	return A_Err_NONE;
}

A_Err layerEffect(AEGP_PluginID plugin, AEGP_LayerH layer, AEGP_EffectIndex index, AEGP_EffectRefH* out)
{
	const std::vector<int>& effects = layerOf(layer).effects;
	if (plugin != 77 || layerCall == nullptr || index < 0 || index >= static_cast<AEGP_EffectIndex>(effects.size())) {
		broken("AEGP_GetLayerEffectByIndex got a wrong plug-in ID or no such effect");
		return A_Err_PARAMETER;
	}
	++layerCall->references;
	*out = reinterpret_cast<AEGP_EffectRefH>(new Reference{layerCall, effects[static_cast<std::size_t>(index)]});
	return A_Err_NONE;
}

A_Err backgroundColor(AEGP_CompH composition, AEGP_ColorVal* out)
{
	*out = reinterpret_cast<const Composition*>(composition)->background;
	return A_Err_NONE;
}

A_Err setTimeMarker(AEGP_ItemH item, const A_Time* time)
{
	if (layerCall == nullptr || layerCall->command != PF_Cmd_USER_CHANGED_PARAM) {
		broken("AEGP_SetItemCurrentTime was called outside a user's change");
	}
	reinterpret_cast<Composition*>(item)->timeMarker = secondsOf(*time);
	return A_Err_NONE;
}

A_Err layerValue(AEGP_LayerH layer, AEGP_LayerStream stream, AEGP_LTimeMode, const A_Time*, A_Boolean, AEGP_StreamVal2* out, AEGP_StreamType*)
{
	const CompositionLayer& light = layerOf(layer);
	const bool isSpot = light.light == AEGP_LightType_SPOT;
	switch (stream) {
	case AEGP_LayerStream_COLOR:
		out->color = light.color;
		return A_Err_NONE;
	case AEGP_LayerStream_INTENSITY:
		out->one_d = light.intensity;
		return A_Err_NONE;
	case AEGP_LayerStream_CONE_ANGLE:
		out->one_d = light.coneAngle;
		return isSpot ? A_Err_NONE : A_Err_PARAMETER;
	case AEGP_LayerStream_CONE_FEATHER:
		out->one_d = light.coneFeather;
		return isSpot ? A_Err_NONE : A_Err_PARAMETER;
	default:
		return A_Err_PARAMETER;
	}
}

// ---- a layer's frames for a command of the user interface ----------------------------------------------

/*! What the options and the receipt of a render point at. */
struct FrameOrder {
	Call* call;
	A_Time time{0, 1};
	bool isDeep{false};
	bool isFullSize{false};
	bool isStraight{false};
	std::unique_ptr<World> world{};
};

template <typename Handle>
FrameOrder& orderOf(Handle handle)
{
	return *reinterpret_cast<FrameOrder*>(handle);
}

template <typename Handle>
A_Err endOrder(Handle handle)
{
	--orderOf(handle).call->references;
	delete &orderOf(handle);
	return A_Err_NONE;
}

A_Err upstreamOrder(AEGP_PluginID plugin, AEGP_EffectRefH effect, AEGP_LayerRenderOptionsH* out)
{
	Call* call = reinterpret_cast<Reference*>(effect)->call;
	if (plugin != 77 || call->command != PF_Cmd_USER_CHANGED_PARAM) {
		broken("a layer was rendered outside a user's click");
	}
	++call->references;
	*out = reinterpret_cast<AEGP_LayerRenderOptionsH>(new FrameOrder{call});
	return A_Err_NONE;
}

A_Err renderOrder(AEGP_LayerRenderOptionsH options, AEGP_RenderSuiteCheckForCancel, AEGP_CancelRefcon, AEGP_FrameReceiptH* out)
{
	const FrameOrder& order = orderOf(options);
	if (!order.isDeep || !order.isFullSize || !order.isStraight || order.time.scale == 0) {
		broken("a layer render lacks a time, the full size, 32 bits, or straight alpha");
	}
	Call* call = order.call;
	const Picture& layer = call->effect->state.layers.at(0);
	const double seconds = static_cast<double>(order.time.value) / static_cast<double>(order.time.scale);
	call->effect->layerFrames.push_back(seconds);
	auto* receipt = new FrameOrder{call};
	receipt->world = std::make_unique<World>(32, false, PixelRect{0, 0, layer.width, layer.height});
	for (int y = 0; y < layer.height; ++y) {
		for (int x = 0; x < layer.width; ++x) {
			encode(32, false, layer.color(x + 0.5, y + 0.5, seconds), receipt->world->pixel(x, y));
		}
	}
	++call->references;
	*out = reinterpret_cast<AEGP_FrameReceiptH>(receipt);
	return A_Err_NONE;
}

A_Err receiptWorld(AEGP_FrameReceiptH receipt, AEGP_WorldH* out)
{
	*out = reinterpret_cast<AEGP_WorldH>(orderOf(receipt).world.get());
	return A_Err_NONE;
}

A_Err effectWorld(AEGP_WorldH world, PF_EffectWorld* out)
{
	*out = reinterpret_cast<World*>(world)->world;
	return A_Err_NONE;
}

std::atomic<int> suitesHeld{0};
const Options* suiteOptions = nullptr;

const SuiteTable& suites()
{
	static const auto make = [](auto suite, const auto& fill) {
		fill(suite);
		return new decltype(suite)(suite);
	};
	static const SuiteTable table = [] {
		SuiteTable all{
			{{kPFWorldSuite, 2}, make(PF_WorldSuite2{}, [](auto& s) { s.PF_GetPixelFormat = &pixelFormat; })},
			{{kPFIterate8Suite, 2}, make(PF_Iterate8Suite2{}, [](auto& s) { s.iterate_generic = &iterateGeneric; })},
			{{kPFColorParamSuite, 1}, make(PF_ColorParamSuite1{}, [](auto& s) { s.PF_GetFloatingPointColorFromColorDef = &exactColor; })},
			{{kPFPointParamSuite, 1}, make(PF_PointParamSuite1{}, [](auto& s) { s.PF_GetFloatingPointValueFromPointDef = &exactPoint; })},
			{{kPFAngleParamSuite, 1}, make(PF_AngleParamSuite1{}, [](auto& s) { s.PF_GetFloatingPointValueFromAngleDef = &exactAngle; })},
			{{kPFParamUtilsSuite, 3}, make(PF_ParamUtilsSuite3{}, [](auto& s) {
				 s.PF_UpdateParamUI = &updateParamUI;
				 s.PF_GetKeyframeCount = &keyCount;
				 s.PF_KeyIndexToTime = &keyTime;
			 })},
			{{kPFPathQuerySuite, 1}, make(PF_PathQuerySuite1{}, [](auto& s) {
				 s.PF_CheckoutPath = &checkOutMask;
				 s.PF_CheckinPath = &checkInMask;
			 })},
			{{kPFPathDataSuite, 1}, make(PF_PathDataSuite1{}, [](auto& s) {
				 s.PF_PathIsOpen = &maskIsOpen;
				 s.PF_PathNumSegments = &maskSegments;
				 s.PF_PathVertexInfo = &maskVertex;
			 })},
			{{kPFEffectSequenceDataSuite, 1}, make(PF_EffectSequenceDataSuite1{}, [](auto& s) { s.PF_GetConstSequenceData = &constSequence; })},
#if defined(AEGRIP_HAS_METAL)
			{{kPFGPUDeviceSuite, 1}, make(PF_GPUDeviceSuite1{}, [](auto& s) {
				 s.GetDeviceInfo = &gpuDevice;
				 s.GetGPUWorldData = &gpuData;
			 })},
#endif
			{{kAEGPUtilitySuite, kAEGPUtilitySuiteVersion6}, make(AEGP_UtilitySuite6{}, [](auto& s) {
				 s.AEGP_RegisterWithAEGP = &registerPlugin;
				 s.AEGP_ExecuteScript = &runScript;
				 s.AEGP_StartUndoGroup = &startUndoGroup;
				 s.AEGP_EndUndoGroup = &endUndoGroup;
			 })},
			{{kAEGPMemorySuite, kAEGPMemorySuiteVersion1}, make(AEGP_MemorySuite1{}, [](auto& s) {
				 s.AEGP_LockMemHandle = [](AEGP_MemHandle handle, void** out) -> A_Err { return *out = *reinterpret_cast<PF_Handle>(handle), A_Err_NONE; };
				 s.AEGP_UnlockMemHandle = [](AEGP_MemHandle) -> A_Err { return A_Err_NONE; };
				 s.AEGP_FreeMemHandle = [](AEGP_MemHandle handle) -> A_Err { return dispose(reinterpret_cast<PF_Handle>(handle)), A_Err_NONE; };
			 })},
			{{kAEGPKeyframeSuite, kAEGPKeyframeSuiteVersion4}, make(AEGP_KeyframeSuite4{}, [](auto& s) {
				 s.AEGP_GetStreamNumKFs = &keyframeCount;
				 s.AEGP_GetKeyframeTime = &keyframeTime;
				 s.AEGP_DeleteKeyframe = &deleteKeyframe;
				 s.AEGP_InsertKeyframe = &insertKeyframe;
				 s.AEGP_SetKeyframeValue = &setKeyframeValue;
			 })},
			{{kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1}, make(AEGP_PFInterfaceSuite1{}, [](auto& s) {
				 s.AEGP_GetNewEffectForEffect = &effectReference;
				 s.AEGP_GetEffectLayer = &effectLayer;
				 s.AEGP_ConvertEffectToCompTime = &effectCompositionTime;
				 s.AEGP_GetEffectCamera = &effectCamera;
				 s.AEGP_GetEffectCameraMatrix = &effectCameraMatrix;
			 })},
			{{kAEGPLayerSuite, kAEGPLayerSuiteVersion8}, make(AEGP_LayerSuite8{}, [](auto& s) {
				 s.AEGP_GetLayerParentComp = &layerComposition;
				 s.AEGP_GetCompNumLayers = &layerCount;
				 s.AEGP_GetCompLayerByIndex = &layerByIndex;
				 s.AEGP_GetLayerInPoint = &layerStart;
				 s.AEGP_ConvertCompToLayerTime = &layerTime;
				 s.AEGP_GetLayerObjectType = [](AEGP_LayerH layer, AEGP_ObjectType* out) -> A_Err { return *out = layerOf(layer).object, A_Err_NONE; };
				 s.AEGP_IsVideoActive = [](AEGP_LayerH layer, AEGP_LTimeMode, const A_Time*, A_Boolean* out) -> A_Err { return *out = layerOf(layer).on ? TRUE : FALSE, A_Err_NONE; };
				 s.AEGP_GetLayerToWorldXform = [](AEGP_LayerH layer, const A_Time* time, A_Matrix4* out) -> A_Err { return *out = layerOf(layer).toWorld(secondsOf(*time)), A_Err_NONE; };
			 })},
			{{kAEGPLightSuite, kAEGPLightSuiteVersion2}, make(AEGP_LightSuite2{}, [](auto& s) {
				 s.AEGP_GetLightType = [](AEGP_LayerH layer, AEGP_LightType* out) -> A_Err { return *out = static_cast<AEGP_LightType>(layerOf(layer).light), A_Err_NONE; };
			 })},
			{{kAEGPEffectSuite, kAEGPEffectSuiteVersion4}, make(AEGP_EffectSuite4{}, [](auto& s) {
				 s.AEGP_DisposeEffect = &freeReference<AEGP_EffectRefH>;
				 s.AEGP_GetLayerNumEffects = [](AEGP_LayerH layer, A_long* out) -> A_Err { return *out = static_cast<A_long>(layerOf(layer).effects.size()), A_Err_NONE; };
				 s.AEGP_GetLayerEffectByIndex = &layerEffect;
				 s.AEGP_GetInstalledKeyFromLayerEffect = [](AEGP_EffectRefH effect, AEGP_InstalledEffectKey* out) -> A_Err { return *out = reinterpret_cast<const Reference*>(effect)->index, A_Err_NONE; };
			 })},
			{{kAEGPCompSuite, kAEGPCompSuiteVersion10}, make(AEGP_CompSuite10{}, [](auto& s) {
				 s.AEGP_GetItemFromComp = [](AEGP_CompH composition, AEGP_ItemH* out) -> A_Err { return *out = reinterpret_cast<AEGP_ItemH>(composition), A_Err_NONE; };
				 s.AEGP_GetCompBGColor = &backgroundColor;
			 })},
			{{kAEGPItemSuite, kAEGPItemSuiteVersion8}, make(AEGP_ItemSuite8{}, [](auto& s) { s.AEGP_SetItemCurrentTime = &setTimeMarker; })},
			{{kAEGPLayerRenderOptionsSuite, kAEGPLayerRenderOptionsSuiteVersion2}, make(AEGP_LayerRenderOptionsSuite2{}, [](auto& s) {
				 s.AEGP_NewFromUpstreamOfEffect = &upstreamOrder;
				 s.AEGP_Dispose = &endOrder<AEGP_LayerRenderOptionsH>;
				 s.AEGP_SetTime = [](AEGP_LayerRenderOptionsH options, A_Time time) -> A_Err { return orderOf(options).time = time, A_Err_NONE; };
				 s.AEGP_SetWorldType = [](AEGP_LayerRenderOptionsH options, AEGP_WorldType type) -> A_Err { return orderOf(options).isDeep = type == AEGP_WorldType_32, A_Err_NONE; };
				 s.AEGP_SetDownsampleFactor = [](AEGP_LayerRenderOptionsH options, A_short x, A_short y) -> A_Err { return orderOf(options).isFullSize = x == 1 && y == 1, A_Err_NONE; };
				 s.AEGP_SetMatteMode = [](AEGP_LayerRenderOptionsH options, AEGP_MatteMode mode) -> A_Err { return orderOf(options).isStraight = mode == AEGP_MatteMode_STRAIGHT, A_Err_NONE; };
			 })},
			{{kAEGPRenderSuite, kAEGPRenderSuiteVersion5}, make(AEGP_RenderSuite5{}, [](auto& s) {
				 s.AEGP_RenderAndCheckoutLayerFrame = &renderOrder;
				 s.AEGP_CheckinFrame = &endOrder<AEGP_FrameReceiptH>;
				 s.AEGP_GetReceiptWorld = &receiptWorld;
			 })},
			{{kAEGPWorldSuite, kAEGPWorldSuiteVersion3}, make(AEGP_WorldSuite3{}, [](auto& s) { s.AEGP_FillOutPFEffectWorld = &effectWorld; })},
			{{kAEGPStreamSuite, kAEGPStreamSuiteVersion5}, make(AEGP_StreamSuite5{}, [](auto& s) {
				 s.AEGP_GetNewEffectStreamByIndex = &streamReference;
				 s.AEGP_DisposeStream = &freeReference<AEGP_StreamRefH>;
				 s.AEGP_GetLayerStreamValue = &layerValue;
				 s.AEGP_GetNewLayerStream = &layerStream;
				 s.AEGP_GetNewStreamValue = &streamValue;
				 s.AEGP_DisposeStreamValue = &freeStreamValue;
			 })},
			{{kAEGPDynamicStreamSuite, kAEGPDynamicStreamSuiteVersion4}, make(AEGP_DynamicStreamSuite4{}, [](auto& s) {
				 s.AEGP_GetDynamicStreamFlags = &streamFlags;
				 s.AEGP_SetDynamicStreamFlag = &setStreamFlag;
			 })},
		};
		all.insert(panelSuites().begin(), panelSuites().end());
		return all;
	}();
	return table;
}

SPErr acquireSuite(const char* name, int32 version, const void** out)
{
	const SuiteTable& table = suiteOptions->suites == nullptr ? suites() : *suiteOptions->suites;
	const auto found = table.find({name, version});
	if (found == table.end() || suiteOptions->missingSuites.count(name) != 0) {
		*out = nullptr;
		return kSPSuiteNotFoundError;
	}
	++suitesHeld;
	*out = found->second;
	return kSPNoError;
}

SPErr releaseSuite(const char*, int32)
{
	--suitesHeld;
	return kSPNoError;
}

}  // namespace

SPBasicSuite* basicSuite()
{
	static SPBasicSuite basic = [] {
		SPBasicSuite suite{};
		suite.AcquireSuite = &acquireSuite;
		suite.ReleaseSuite = &releaseSuite;
		return suite;
	}();
	return &basic;
}

Arguments::Arguments(Call& call)
{
	const Options& options = call.plugin->options();
	in.inter.checkout_param = &checkoutParam;
	in.inter.checkin_param = &checkinParam;
	in.inter.add_param = &addParam;
	in.inter.abort = &abortCheck;
	in.inter.register_ui = &registerPanels;
	in.utils = &utils;
	in.effect_ref = reinterpret_cast<PF_ProgPtr>(&call);
	in.quality = PF_Quality_HI;
	in.version = options.version;
	in.appl_id = options.application;
	in.num_params = static_cast<A_long>(call.plugin->params.size());
	in.time_step = in.local_time_step = 1001;
	in.time_scale = 24000;
	in.total_time = 240240;
	in.downsample_x = in.downsample_y = in.pixel_aspect_ratio = {1, 1};
	in.pica_basicP = basicSuite();
	if (call.scene != nullptr && call.scene->layers.count(0) != 0) {
		in.width = call.scene->layers.at(0).width;
		in.height = call.scene->layers.at(0).height;
	}
}

void checkAfter(const Call& call)
{
	if (!call.checkedOut.empty()) {
		broken("a parameter was not checked in");
	}
	if (call.references != 0) {
		broken("an AEGP reference was not freed");
	}
}

std::string messageOf(const PF_OutData& out)
{
	return {out.return_msg, strnlen(out.return_msg, sizeof out.return_msg)};
}

// ---- Plugin -----------------------------------------------------------------------------------------

Plugin::Plugin(EntryPoint entry, Options options) : entry_(std::move(entry)), options_(std::move(options))
{
	suiteOptions = &options_;
}

Plugin::~Plugin()
{
	tearDown();
}

std::int32_t Plugin::call(PF_Cmd command, PF_InData& in, PF_OutData& out, PF_ParamDef** definitions, void* extra, PF_LayerDef* output) const
{
	return entry_(static_cast<std::int32_t>(command), &in, &out, reinterpret_cast<void**>(definitions), output, extra);
}

PF_Err Plugin::send(PF_Cmd command, void* extra)
{
	Call context;
	context.plugin = this;
	context.setup = this;
	context.command = command;
	Arguments arguments(context);
	const PF_Err error = call(command, arguments.in, arguments.out, nullptr, extra);
	message = messageOf(arguments.out);
	lastFlags = arguments.out.out_flags;
	if (command == PF_Cmd_GLOBAL_SETUP) {
		flags = arguments.out.out_flags;
		flags2 = arguments.out.out_flags2;
		version = arguments.out.my_version;
	}
	if (command == PF_Cmd_GPU_DEVICE_SETUP && !has(arguments.out.out_flags2, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32)) {
		static_cast<PF_GPUDeviceSetupExtra*>(extra)->output->gpu_data = nullptr;
	}
	if (command == PF_Cmd_PARAMS_SETUP && error == PF_Err_NONE && arguments.out.num_params != static_cast<A_long>(params.size())) {
		broken("num_params differs from the number of parameters");
	}
	checkAfter(context);
	return error;
}

PF_Err Plugin::setUp()
{
	if (const PF_Err error = send(PF_Cmd_GLOBAL_SETUP)) {
		return error;
	}
	isSetUp_ = true;
	PF_ParamDef input{};
	input.param_type = PF_Param_LAYER;
	params.push_back(input);
	paramTexts.emplace_back();
	return send(PF_Cmd_PARAMS_SETUP);
}

PF_Err Plugin::tearDown()
{
	if (!isSetUp_) {
		return PF_Err_NONE;
	}
	isSetUp_ = false;
	tearDownGpu();
	for (std::size_t i = 0; i < params.size(); ++i) {
		if (params[i].param_type == PF_Param_ARBITRARY_DATA) {
			const Arbitrary arbitrary(*this, static_cast<int>(i));
			arbitrary.dispose(params[i].u.arb_d.dephault);
			if (params[i].u.arb_d.value != nullptr) {
				arbitrary.dispose(params[i].u.arb_d.value);
			}
		}
	}
	const PF_Err error = send(PF_Cmd_GLOBAL_SETDOWN);
	if (suitesHeld != 0) {
		broken("a suite was not released");
		suitesHeld = 0;
	}
	return error;
}

bool Plugin::setUpGpu()
{
#if defined(AEGRIP_HAS_METAL)
	if (aegrip::metal::MetalContext::systemDefault() == nullptr) {
		return false;
	}
	PF_GPUDeviceSetupInput input{PF_GPU_Framework_METAL, 0};
	PF_GPUDeviceSetupOutput output{};
	PF_GPUDeviceSetupExtra extra{&input, &output};
	if (send(PF_Cmd_GPU_DEVICE_SETUP, &extra) == PF_Err_NONE) {
		gpuData = output.gpu_data;
	}
#endif
	return gpuData != nullptr;
}

void Plugin::tearDownGpu()
{
	if (gpuData != nullptr) {
		PF_GPUDeviceSetdownInput input{std::exchange(gpuData, nullptr), PF_GPU_Framework_METAL, 0};
		PF_GPUDeviceSetdownExtra extra{&input};
		send(PF_Cmd_GPU_DEVICE_SETDOWN, &extra);
	}
}

// ---- Scene ------------------------------------------------------------------------------------------

Scene::~Scene()
{
	for (std::size_t i = 0; i < values.size(); ++i) {
		release(values[i]);
	}
	for (const auto& [index, key] : secondKeys) {
		Arbitrary(plugin_, index).dispose(key);
	}
	if (sequence != nullptr) {
		Call context;
		context.plugin = &plugin_;
		context.scene = this;
		context.command = PF_Cmd_SEQUENCE_SETDOWN;
		Arguments arguments(context);
		arguments.in.sequence_data = arguments.out.sequence_data = sequence;
		plugin_.call(PF_Cmd_SEQUENCE_SETDOWN, arguments.in, arguments.out, nullptr, nullptr);
		if (arguments.out.sequence_data != nullptr) {
			broken("the sequence setdown left the data");
		}
	}
	if (flatSequence != nullptr) {
		dispose(flatSequence);
	}
}

void scalePoint(PF_ParamDef& def, int downsampleX, int downsampleY) noexcept
{
	if (def.param_type == PF_Param_POINT) {
		def.u.td.x_value /= downsampleX;
		def.u.td.y_value /= downsampleY;
	} else if (def.param_type == PF_Param_POINT_3D) {
		def.u.point3d_d.x_value /= downsampleX;
		def.u.point3d_d.y_value /= downsampleY;
	}
}

PF_Err Scene::valueAt(int index, double seconds, PF_ParamDef& out) const
{
	out = values.at(static_cast<std::size_t>(index));
	if (out.param_type == PF_Param_ARBITRARY_DATA) {
		const Arbitrary arbitrary(plugin_, index);
		const auto second = secondKeys.find(index);
		out.u.arb_d.value = second == secondKeys.end() ? arbitrary.copy(out.u.arb_d.value) : arbitrary.interpolate(out.u.arb_d.value, second->second, std::clamp(seconds, 0.0, 1.0));
		return PF_Err_NONE;
	}
	const auto moving = animated.find(index);
	if (moving != animated.end()) {
		moving->second(seconds, out);
	}
	return PF_Err_NONE;
}

void Scene::release(PF_ParamDef& def) const
{
	if (def.param_type != PF_Param_ARBITRARY_DATA) {
		return;
	}
	for (std::size_t i = 0; i < plugin_.params.size(); ++i) {
		if (plugin_.params[i].param_type == PF_Param_ARBITRARY_DATA && plugin_.params[i].u.arb_d.id == def.u.arb_d.id) {
			Arbitrary(plugin_, static_cast<int>(i)).dispose(def.u.arb_d.value);
			def.u.arb_d.value = nullptr;
			return;
		}
	}
}

Rendered Scene::render(const RenderSettings& settings) const
{
	const Picture& input = layers.at(0);
	SmartJob job{settings, {}, {}, {}, {}, {}, {}};
	job.layer = {0, 0, (input.width + settings.downsampleX - 1) / settings.downsampleX, (input.height + settings.downsampleY - 1) / settings.downsampleY};
	job.requested = settings.requested.value_or(job.layer.grownBy(64));
	job.bits = settings.bits;
	job.gpu = settings.gpu && plugin_.gpuData != nullptr;

	Call context;
	context.plugin = &plugin_;
	context.scene = this;
	context.job = &job;
	int abortCalls = 0;
	context.cancelled = [&] { return settings.cancelAfter >= 0 && abortCalls++ >= settings.cancelAfter; };
	const auto prepare = [&](Arguments& arguments) {
		PF_InData& in = arguments.in;
		in.quality = settings.quality;
		in.current_time = settings.time;
		in.time_step = in.local_time_step = settings.timeStep;
		in.time_scale = settings.timeScale;
		in.field = settings.field;
		in.downsample_x = {1, static_cast<A_u_long>(settings.downsampleX)};
		in.downsample_y = {1, static_cast<A_u_long>(settings.downsampleY)};
		in.pixel_aspect_ratio = settings.pixelAspect;
		in.sequence_data = settings.sequenceSuite ? nullptr : settings.flatSequence ? flatSequence : sequence;
	};

	Rendered out;
	PF_PreRenderInput preInput{};
	preInput.output_request.rect = toHost(job.requested);
	preInput.output_request.field = settings.field;
	preInput.output_request.channel_mask = PF_ChannelMask_ARGB;
	preInput.output_request.preserve_rgb_of_zero_alpha = settings.wantsTransparentColor ? TRUE : FALSE;
	preInput.bitdepth = static_cast<short>(settings.bits);
	PF_PreRenderCallbacks preCallbacks{&checkoutLayer, &mixGuid};
	PF_PreRenderOutput preOutput{};
	const auto forget = [&preOutput] {
		if (preOutput.pre_render_data != nullptr) {
			preOutput.delete_pre_render_data_func(preOutput.pre_render_data);
		}
		preOutput = {};
	};
	// The host asks for the GPU first, and again for the CPU when the effect does not take the frame.
	for (;;) {
		job.layers.clear();
		job.dependencies.clear();
		context.parameterTimes.clear();
		preInput.gpu_data = job.gpu ? plugin_.gpuData : nullptr;
		preInput.what_gpu = job.gpu ? PF_GPU_Framework_METAL : PF_GPU_Framework_NONE;
		PF_PreRenderExtra extra{&preInput, &preOutput, &preCallbacks};
		context.command = PF_Cmd_SMART_PRE_RENDER;
		Arguments arguments(context);
		prepare(arguments);
		out.preRenderError = plugin_.call(PF_Cmd_SMART_PRE_RENDER, arguments.in, arguments.out, nullptr, &extra);
		out.message = messageOf(arguments.out);
		checkAfter(context);
		if (out.preRenderError != PF_Err_NONE || !job.gpu || has(preOutput.flags, PF_RenderOutputFlag_GPU_RENDER_POSSIBLE)) {
			break;
		}
		forget();
		job.gpu = false;
	}
	for (const auto& [id, layer] : job.layers) {
		out.checkouts.push_back(layer.checkout);
	}
	out.dependencies = job.dependencies;
	out.parameterTimes = context.parameterTimes;
	out.gpu = job.gpu;
	if (out.preRenderError != PF_Err_NONE) {
		forget();
		return out;
	}
	job.result = fromHost(preOutput.result_rect);
	out.result = job.result;
	out.largest = fromHost(preOutput.max_result_rect);
	out.width = job.result.width();
	if (!job.requested.contains(job.result) || !out.largest.contains(job.result)) {
		broken("the result leaves the request or the largest result");
	}
	if (job.result.empty()) {
		forget();
		return out;
	}

	PF_SmartRenderInput renderInput{};
	renderInput.output_request = preInput.output_request;
	renderInput.bitdepth = preInput.bitdepth;
	renderInput.pre_render_data = preOutput.pre_render_data;
	renderInput.gpu_data = preInput.gpu_data;
	renderInput.what_gpu = preInput.what_gpu;
	PF_SmartRenderCallbacks renderCallbacks{&checkoutPixels, &checkinPixels, &checkoutOutput};
	PF_SmartRenderExtra extra{&renderInput, &renderCallbacks};
	context.command = job.gpu ? PF_Cmd_SMART_RENDER_GPU : PF_Cmd_SMART_RENDER;
	Arguments arguments(context);
	prepare(arguments);
	out.error = plugin_.call(context.command, arguments.in, arguments.out, nullptr, &extra);
	out.message = messageOf(arguments.out);
	checkAfter(context);
	forget();
	for (const auto& [id, layer] : job.layers) {
		if (layer.world != nullptr && !layer.checkedIn) {
			broken("a layer's pixels were not checked in");
		}
	}
	if (job.output == nullptr) {
		return out;
	}
	World& frame = *job.output;
	frame.download();
	for (int y = job.result.top; y < job.result.bottom; ++y) {
		for (int x = job.result.left; x < job.result.right; ++x) {
			std::uint8_t* pixel = frame.pixel(x, y);
			out.pixels.push_back(decode(frame.bits, frame.gpu, pixel));
			std::memset(pixel, kUntouched, pixelBytes(frame.bits));
		}
	}
	if (std::any_of(frame.bytes.begin(), frame.bytes.end(), [](std::uint8_t byte) { return byte != kUntouched; })) {
		broken("the render wrote outside its result");
	}
	return out;
}

bool Rendered::operator==(const Rendered& other) const
{
	return error == other.error && result == other.result && std::equal(pixels.begin(), pixels.end(), other.pixels.begin(), other.pixels.end(), [](const PixelF& a, const PixelF& b) {
		return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
	});
}

// ---- AppliedEffect ----------------------------------------------------------------------------------

namespace {

/*! The declared value of such a parameter is for old projects only. */
void startWithDefault(PF_ParamDef& def)
{
	switch (def.param_type) {
	case PF_Param_CHECKBOX:
		def.u.bd.value = def.u.bd.dephault;
		break;
	case PF_Param_POPUP:
		def.u.pd.value = def.u.pd.dephault;
		break;
	case PF_Param_FLOAT_SLIDER:
		def.u.fs_d.value = def.u.fs_d.dephault;
		break;
	case PF_Param_ANGLE:
		def.u.ad.value = def.u.ad.dephault;
		break;
	case PF_Param_COLOR:
		def.u.cd.value = def.u.cd.dephault;
		break;
	default:
		break;
	}
}

}  // namespace

AppliedEffect::AppliedEffect(const Plugin& plugin, Picture layer) : state(plugin), plugin_(plugin)
{
	static std::atomic<A_long> next{4000};
	state.number = ++next;
	state.layers[0] = std::move(layer);
	for (std::size_t i = 0; i < plugin.params.size(); ++i) {
		PF_ParamDef def = plugin.params[i];
		if (def.param_type == PF_Param_ARBITRARY_DATA) {
			def.u.arb_d.value = Arbitrary(plugin, static_cast<int>(i)).copy(def.u.arb_d.dephault);
		}
		if (has(def.flags, PF_ParamFlag_USE_VALUE_FOR_OLD_PROJECTS)) {
			startWithDefault(def);
		}
		// The defaults of a point are percent of the layer, and its values are pixels.
		if (def.param_type == PF_Param_POINT) {
			def.u.td.x_value = static_cast<PF_Fixed>(def.u.td.x_dephault / 100 * state.layers[0].width);
			def.u.td.y_value = static_cast<PF_Fixed>(def.u.td.y_dephault / 100 * state.layers[0].height);
		}
		state.values.push_back(def);
	}
	send(PF_Cmd_SEQUENCE_SETUP);
}

AppliedEffect::AppliedEffect(const Plugin& plugin, Picture layer, const Bytes& saved) : AppliedEffect(plugin, std::move(layer))
{
	if (state.sequence != nullptr) {
		send(PF_Cmd_SEQUENCE_SETDOWN);
	}
	state.sequence = newHandle(saved, 8);
	send(PF_Cmd_SEQUENCE_RESETUP);
}

AppliedEffect::AppliedEffect(const Plugin& plugin, Picture layer, const Project& project) : AppliedEffect(plugin, std::move(layer), project.sequence)
{
	for (std::size_t i = 1; i < state.values.size(); ++i) {
		PF_ParamDef& def = state.values[i];
		const auto found = project.values.find(def.uu.id);
		const bool isNew = found == project.values.end();
		if (isNew && !has(def.flags, PF_ParamFlag_USE_VALUE_FOR_OLD_PROJECTS)) {
			continue;
		}
		if (def.param_type != PF_Param_ARBITRARY_DATA) {
			def.u = isNew ? plugin.params[i].u : found->second.def.u;
			continue;
		}
		const Arbitrary arbitrary(plugin, static_cast<int>(i));
		arbitrary.dispose(def.u.arb_d.value);
		def.u.arb_d.value = isNew ? arbitrary.copy(plugin.params[i].u.arb_d.value) : arbitrary.unflatten(found->second.arbitrary);
	}
}

AppliedEffect::~AppliedEffect() = default;

Project AppliedEffect::project()
{
	Project out;
	out.sequence = save();
	for (std::size_t i = 1; i < state.values.size(); ++i) {
		Project::Saved saved;
		saved.def = state.values[i];
		if (saved.def.param_type == PF_Param_ARBITRARY_DATA) {
			saved.arbitrary = Arbitrary(plugin_, static_cast<int>(i)).flatten(saved.def.u.arb_d.value);
		}
		out.values[saved.def.uu.id] = saved;
	}
	return out;
}

PF_Err AppliedEffect::send(PF_Cmd command, void* extra)
{
	Call context;
	context.plugin = &plugin_;
	context.scene = &state;
	context.effect = this;
	context.command = command;
	Arguments arguments(context);
	std::vector<PF_ParamDef> definitions;
	std::vector<PF_ParamDef*> pointers;
	if (command == PF_Cmd_USER_CHANGED_PARAM || command == PF_Cmd_UPDATE_PARAMS_UI || command == PF_Cmd_DO_DIALOG || command == PF_Cmd_EVENT) {
		definitions = state.values;
		for (std::size_t i = 0; i < definitions.size(); ++i) {
			definitions[i].uu.change_flags = PF_ChangeFlag_NONE;
			pointers.push_back(&definitions[i]);
			context.definitions[&definitions[i]] = static_cast<int>(i);
		}
	}
	const Bytes before = state.sequence == nullptr ? Bytes{} : bytesOf(state.sequence);
	arguments.in.sequence_data = state.sequence;
	arguments.in.pixel_aspect_ratio = pixelAspect;
	arguments.in.current_time = time;
	// A stale pointer here crashes After Effects, so the command has to replace it.
	int stale = 0;
	arguments.out.sequence_data = command == PF_Cmd_GET_FLATTENED_SEQUENCE_DATA ? reinterpret_cast<PF_Handle>(&stale) : state.sequence;
	runningEffect = this;
	const PF_Err error = plugin_.call(command, arguments.in, arguments.out, pointers.empty() ? nullptr : pointers.data(), extra);
	runningEffect = nullptr;
	message = messageOf(arguments.out);
	lastFlags = arguments.out.out_flags;
	lastFlags2 = arguments.out.out_flags2;
	checkAfter(context);
	if (command == PF_Cmd_GET_FLATTENED_SEQUENCE_DATA) {
		if (arguments.out.sequence_data == reinterpret_cast<PF_Handle>(&stale)) {
			broken("GET_FLATTENED_SEQUENCE_DATA left the output as it was");
			return error;
		}
		renderData_.clear();
		if (arguments.out.sequence_data != nullptr) {
			renderData_ = bytesOf(arguments.out.sequence_data);
			dispose(arguments.out.sequence_data);
		}
		return error;
	}
	state.sequence = arguments.out.sequence_data;
	for (std::size_t i = 0; i < definitions.size(); ++i) {
		if ((definitions[i].uu.change_flags & PF_ChangeFlag_CHANGED_VALUE) != 0) {
			state.values[i].u = definitions[i].u;
			changedParams.insert(static_cast<int>(i));
			state.colors.erase(static_cast<int>(i));
			// A plain value of a keyframed parameter is a keyframe at the current time.
			const auto keyed = keyframes.find(static_cast<int>(i));
			if (keyed != keyframes.end() && !keyed->second.empty() && definitions[i].param_type == PF_Param_FLOAT_SLIDER) {
				keyed->second[static_cast<double>(time) / static_cast<double>(arguments.in.time_scale)].one_d = definitions[i].u.fs_d.value;
				applyKeyframes(*this, static_cast<int>(i));
			}
		}
	}
	const bool rerender = has(lastFlags, PF_OutFlag_FORCE_RERENDER);
	const bool isSetup = command == PF_Cmd_SEQUENCE_SETUP || command == PF_Cmd_SEQUENCE_RESETUP || command == PF_Cmd_SEQUENCE_FLATTEN || command == PF_Cmd_SEQUENCE_SETDOWN;
	renderDataIsOld_ = renderDataIsOld_ || rerender || isSetup;
	if (!isSetup && !rerender && state.sequence != nullptr && bytesOf(state.sequence) != before) {
		broken("the sequence data changed without FORCE_RERENDER, so the render threads keep the old one");
	}
	return error;
}

Bytes AppliedEffect::save()
{
	const Bytes kept = std::exchange(renderData_, {});
	send(PF_Cmd_GET_FLATTENED_SEQUENCE_DATA);
	return std::exchange(renderData_, kept);
}

Bytes AppliedEffect::flatten()
{
	send(PF_Cmd_SEQUENCE_FLATTEN);
	const Bytes saved = state.sequence == nullptr ? Bytes{} : bytesOf(state.sequence);
	send(PF_Cmd_SEQUENCE_RESETUP);
	return saved;
}

PF_Err AppliedEffect::change(int index, const std::function<void(PF_ParamDef&)>& edit)
{
	PF_ParamDef& def = state.values.at(static_cast<std::size_t>(index));
	if (edit) {
		edit(def);
	}
	if (!has(def.flags, PF_ParamFlag_SUPERVISE)) {
		return PF_Err_NONE;
	}
	PF_UserChangedParamExtra extra{};
	extra.param_index = index;
	return send(PF_Cmd_USER_CHANGED_PARAM, &extra);
}

PF_Err AppliedEffect::updateUI()
{
	return !has(plugin_.flags, PF_OutFlag_SEND_UPDATE_PARAMS_UI) ? PF_Err_NONE : send(PF_Cmd_UPDATE_PARAMS_UI);
}

std::shared_ptr<Scene> AppliedEffect::values() const
{
	auto copy = std::make_shared<Scene>(plugin_);
	copy->number = state.number;
	copy->animated = state.animated;
	copy->colors = state.colors;
	copy->layers = state.layers;
	copy->masks = state.masks;
	copy->composition = state.composition;
	for (std::size_t i = 0; i < state.values.size(); ++i) {
		PF_ParamDef def = state.values[i];
		if (def.param_type == PF_Param_ARBITRARY_DATA) {
			def.u.arb_d.value = Arbitrary(plugin_, static_cast<int>(i)).copy(def.u.arb_d.value);
		}
		copy->values.push_back(def);
	}
	for (const auto& [index, key] : state.secondKeys) {
		copy->secondKeys[index] = Arbitrary(plugin_, index).copy(key);
	}
	return copy;
}

std::shared_ptr<const Scene> AppliedEffect::scene()
{
	if (renderDataIsOld_) {
		send(PF_Cmd_GET_FLATTENED_SEQUENCE_DATA);
		renderDataIsOld_ = false;
		++renderCopies;
	}
	std::shared_ptr<Scene> copy = values();
	if (!renderData_.empty()) {
		copy->flatSequence = newHandle(renderData_);
		Call context;
		context.plugin = &plugin_;
		context.scene = copy.get();
		context.command = PF_Cmd_SEQUENCE_RESETUP;
		Arguments arguments(context);
		arguments.in.sequence_data = arguments.out.sequence_data = newHandle(renderData_, 8);
		plugin_.call(PF_Cmd_SEQUENCE_RESETUP, arguments.in, arguments.out, nullptr, nullptr);
		copy->sequence = arguments.out.sequence_data;
	}
	return copy;
}

// ---- Arbitrary --------------------------------------------------------------------------------------

Arbitrary::Arbitrary(const Plugin& plugin, int index) : plugin_(plugin), id_(plugin.params.at(static_cast<std::size_t>(index)).u.arb_d.id) {}

PF_Err Arbitrary::send(PF_ArbParamsExtra& extra) const
{
	Call context;
	context.plugin = &plugin_;
	Arguments arguments(context);
	// After Effects leaves this empty in some of the callbacks.
	arguments.in.effect_ref = nullptr;
	return plugin_.call(PF_Cmd_ARBITRARY_CALLBACK, arguments.in, arguments.out, nullptr, &extra);
}

namespace {

PF_ArbParamsExtra request(A_short id, PF_FunctionSelector function)
{
	PF_ArbParamsExtra extra{};
	extra.id = id;
	extra.which_function = function;
	return extra;
}

/*! Sends a callback that has to succeed. */
void sendGood(const Arbitrary& arbitrary, PF_ArbParamsExtra& extra)
{
	if (arbitrary.send(extra) != PF_Err_NONE) {
		broken("an arbitrary data callback failed");
	}
}

}  // namespace

PF_ArbitraryH Arbitrary::make() const
{
	PF_ArbitraryH out = nullptr;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_NEW_FUNC);
	extra.u.new_func_params.arbPH = &out;
	sendGood(*this, extra);
	return out;
}

PF_ArbitraryH Arbitrary::copy(PF_ArbitraryH source) const
{
	PF_ArbitraryH out = nullptr;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_COPY_FUNC);
	extra.u.copy_func_params.src_arbH = source;
	extra.u.copy_func_params.dst_arbPH = &out;
	sendGood(*this, extra);
	return out;
}

PF_ArbitraryH Arbitrary::interpolate(PF_ArbitraryH left, PF_ArbitraryH right, double t) const
{
	PF_ArbitraryH out = nullptr;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_INTERP_FUNC);
	extra.u.interp_func_params.left_arbH = left;
	extra.u.interp_func_params.right_arbH = right;
	extra.u.interp_func_params.tF = t;
	extra.u.interp_func_params.interpPH = &out;
	sendGood(*this, extra);
	return out;
}

Bytes Arbitrary::flatten(PF_ArbitraryH value) const
{
	A_u_long size = 0;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_FLAT_SIZE_FUNC);
	extra.u.flat_size_func_params.arbH = value;
	extra.u.flat_size_func_params.flat_data_sizePLu = &size;
	sendGood(*this, extra);
	Bytes out(size);
	extra = request(id_, PF_Arbitrary_FLATTEN_FUNC);
	extra.u.flatten_func_params.arbH = value;
	extra.u.flatten_func_params.buf_sizeLu = size;
	extra.u.flatten_func_params.flat_dataPV = out.data();
	sendGood(*this, extra);
	return out;
}

PF_ArbitraryH Arbitrary::unflatten(const Bytes& bytes) const
{
	PF_ArbitraryH out = nullptr;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_UNFLATTEN_FUNC);
	extra.u.unflatten_func_params.buf_sizeLu = static_cast<A_u_long>(bytes.size());
	extra.u.unflatten_func_params.flat_dataPV = bytes.data();
	extra.u.unflatten_func_params.arbPH = &out;
	sendGood(*this, extra);
	return out;
}

PF_ArbCompareResult Arbitrary::compare(PF_ArbitraryH a, PF_ArbitraryH b) const
{
	PF_ArbCompareResult out = -1;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_COMPARE_FUNC);
	extra.u.compare_func_params.a_arbH = a;
	extra.u.compare_func_params.b_arbH = b;
	extra.u.compare_func_params.compareP = &out;
	sendGood(*this, extra);
	return out;
}

std::string Arbitrary::print(PF_ArbitraryH value) const
{
	A_u_long size = 0;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_PRINT_SIZE_FUNC);
	extra.u.print_size_func_params.arbH = value;
	extra.u.print_size_func_params.print_sizePLu = &size;
	sendGood(*this, extra);
	std::vector<char> text(size, 'x');
	extra = request(id_, PF_Arbitrary_PRINT_FUNC);
	extra.u.print_func_params.arbH = value;
	extra.u.print_func_params.print_sizeLu = size;
	extra.u.print_func_params.print_bufferPC = text.data();
	sendGood(*this, extra);
	return {text.data(), strnlen(text.data(), size)};
}

PF_ArbitraryH Arbitrary::scan(const std::string& text) const
{
	PF_ArbitraryH out = nullptr;
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_SCAN_FUNC);
	extra.u.scan_func_params.bufPC = text.c_str();
	extra.u.scan_func_params.bytes_to_scanLu = static_cast<A_u_long>(text.size() + 1);
	extra.u.scan_func_params.arbPH = &out;
	return send(extra) == PF_Err_NONE ? out : nullptr;
}

void Arbitrary::dispose(PF_ArbitraryH value) const
{
	PF_ArbParamsExtra extra = request(id_, PF_Arbitrary_DISPOSE_FUNC);
	extra.u.dispose_func_params.arbH = value;
	sendGood(*this, extra);
}

// ---- Bundle -----------------------------------------------------------------------------------------

Bundle::Bundle(const std::filesystem::path& bundle)
{
#if defined(_WIN32)
	// The plug-in is one file, which holds the resource too.
	resource = bundle;
	library = LoadLibraryW(bundle.c_str());
	if (library == nullptr) {
		throw std::runtime_error("the plug-in does not load, system error " + std::to_string(GetLastError()));
	}
#else
	const std::string name = bundle.stem().string();
	resource = bundle / "Contents" / "Resources" / (name + ".rsrc");
	library = dlopen((bundle / "Contents" / "MacOS" / name).c_str(), RTLD_NOW | RTLD_LOCAL);
	if (library == nullptr) {
		throw std::runtime_error(dlerror());
	}
#endif
}

void* Bundle::symbol(const std::string& name) const
{
#if defined(_WIN32)
	return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name.c_str()));
#else
	return dlsym(library, name.c_str());
#endif
}

}  // namespace minihost
