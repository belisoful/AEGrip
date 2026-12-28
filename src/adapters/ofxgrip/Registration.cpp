// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/Registration.hpp>

#include "Call.hpp"
#include "Controls.hpp"
#include "InstanceActions.hpp"
#include "Lowering.hpp"
#include "Objects.hpp"
#include "Overlay.hpp"
#include "Planner.hpp"

#include <aegrip/ae/features/CompositionScene.hpp>
#include <aegrip/ae/features/Licensing.hpp>
#include <aegrip/ae/host/SystemServices.hpp>
#include <aegrip/core/PathText.hpp>
#include <aegrip/gpu/AlphaConversion.hpp>

#include <algorithm>
#include <array>
#include <deque>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! An address in this binary. */
constexpr int kAnchor = 0;

void throwIf(const Error& error)
{
	if (error) {
		throw AEGripException(error);
	}
}

LicenseState licenseOf(LicenseStatus status) noexcept
{
	switch (status) {
	case LicenseStatus::Unknown:
		return LicenseState::Unknown;
	case LicenseStatus::Trial:
		return LicenseState::Trial;
	default:
		return licenseStatusUnlocks(status) ? LicenseState::Licensed : LicenseState::Unlicensed;
	}
}

/*! The context the plug-in runs in. */
EffectKind contextOf(const EffectDescriptor& effect)
{
	constexpr std::array kPreferred{EffectKind::Filter, EffectKind::General, EffectKind::Generator, EffectKind::Transition};
	const auto found = std::find_if(kPreferred.begin(), kPreferred.end(), [&](EffectKind kind) { return std::find(effect.contexts.begin(), effect.contexts.end(), kind) != effect.contexts.end(); });
	if (found == kPreferred.end()) {
		throw AEGripException(Error::make(ErrorCode::InvalidManifest, "Adobe's hosts have no form for a retimer or a paint effect"));
	}
	return *found;
}

/*! Whether the effect and its components render on the GPU API of this platform. */
bool rendersOnGpu(const EffectDescriptor& effect, const std::vector<std::unique_ptr<Component>>& components)
{
#if defined(__APPLE__)
	constexpr GpuApi api = GpuApi::Metal;
	const bool declared = effect.metalRender;
#else
	constexpr GpuApi api = GpuApi::Cuda;
	const bool declared = effect.cudaRender;
#endif
	return declared && std::all_of(components.begin(), components.end(), [](const auto& component) { return component->rendersOn(api); });
}

/*! The regions of an image's description, which the frame of the layer knows. */
ImageDesc& descOf(KernelImage& image) noexcept
{
	return image.isGpu() ? image.gpu.desc : image.cpu.desc;
}

}  // namespace

/*! What the process keeps for the effect. Constant after `setup`, except the objects. */
struct ImageEffectPlugin::Core {
	Core(EffectRegistration who, EffectMaker maker) : registration(std::move(who)), make(std::move(maker)), ids(registration.parameterIds) {}

	std::unique_ptr<ImageEffect> made(const EffectMaker& maker) const;
	/*! The object of an applied effect. The thread is in a call that reads parameters. */
	std::shared_ptr<ImageEffect> object(const std::string& id);

	EffectRegistration registration;
	EffectMaker make;
	ParameterIds ids;
	std::string bundlePath;
	std::shared_ptr<const HostInstance::Identity> identity;
	std::unique_ptr<LoweredEffect> lowered;
	std::shared_ptr<const std::deque<ParamDeclaration>> described;
	std::shared_ptr<std::recursive_mutex> renderLock{std::make_shared<std::recursive_mutex>()};
	/*! Blends the keyframes of custom parameters. It never becomes an instance. */
	std::unique_ptr<ImageEffect> blender;
	bool loaded{false};
	/*! The last member, because an object uses the others until it ends. */
	Objects objects;
};

std::unique_ptr<ImageEffect> ImageEffectPlugin::Core::made(const EffectMaker& maker) const
{
	std::unique_ptr<ImageEffect> effect = maker ? maker() : nullptr;
	if (effect == nullptr) {
		throw AEGripException(Error::make(ErrorCode::InvalidManifest, "The registration made no effect object").with("effect", registration.identifier));
	}
	return effect;
}

std::shared_ptr<ImageEffect> ImageEffectPlugin::Core::object(const std::string& id)
{
	if (std::shared_ptr<ImageEffect> found = objects.find(id)) {
		return found;
	}
	// Two threads can each make one. Neither waits for the other, because both call the host.
	std::unique_ptr<ImageEffect> fresh = made(make);
	throwIf(InstanceActions::create(*fresh, {*lowered, identity, ids, described, bundlePath, renderLock}));
	return objects.keep(id, std::shared_ptr<ImageEffect>(fresh.release(), [](ImageEffect* effect) {
		Call ending(unnamedHost());
		const CallScope scope(ending);
		InstanceActions::destroy(*effect);
		delete effect;
	}));
}

ImageEffectPlugin::ImageEffectPlugin(EffectRegistration registration, EffectMaker make) : core_(std::make_unique<Core>(std::move(registration), std::move(make))) {}

ImageEffectPlugin::~ImageEffectPlugin() = default;

const std::vector<std::string>& ImageEffectPlugin::omissions() const
{
	static const std::vector<std::string> none;
	return core_->lowered ? core_->lowered->omissions() : none;
}

// ---- the description ----------------------------------------------------------------------------------------

void ImageEffectPlugin::setup(aegrip::EffectDescriptor& native)
{
	Core& core = *core_;
	const EffectRegistration& who = core.registration;
	if (who.onLoad) {
		who.onLoad(unnamedHost(), systemLog());
	}
	core.loaded = true;
	core.objects.clear();
	core.bundlePath = pathText(resourceBundleOf(pluginFileOf(&kAnchor)));

	const std::unique_ptr<ImageEffect> describer = core.made(who.describer ? who.describer : core.make);
	EffectDescriptor effect;
	effect.bundlePath = core.bundlePath;
	effect.log = &systemLog();
	describer->describe(effect);
	if (effect.label.empty() || effect.contexts.empty() || effect.depths.empty()) {
		throwIf(Error::make(ErrorCode::InvalidManifest, "An effect needs a label, a context, and a pixel depth").with("effect", who.identifier));
	}
	const EffectKind kind = contextOf(effect);
	ContextDescriptor context(kind, unnamedHost(), core.ids, core.bundlePath, DescribePurpose::Host);
	throwIf(InstanceActions::describeContext(*describer, context));

	core.identity = std::make_shared<const HostInstance::Identity>(HostInstance::Identity{who.identifier, effect.label, std::make_shared<SystemPaths>(who.identifier)});
	core.lowered = std::make_unique<LoweredEffect>(std::move(effect), kind, context.params().declarations(), context.clips(), core.ids);
	core.described = std::make_shared<const std::deque<ParamDeclaration>>(core.lowered->declarations());
	core.blender = core.made(who.describer ? who.describer : core.make);
	core.lowered->describe(native, rendersOnGpu(core.lowered->effect(), context.components()));
	native.matchName = who.matchName.empty() ? who.identifier : who.matchName;
	native.version = {who.major, who.minor, who.bugfix};
	for (const std::string& each : core.lowered->omissions()) {
		systemLog().warning(who.identifier + ": " + each);
	}
}

void ImageEffectPlugin::declareParams(ParamDeclarations& params)
{
	core_->lowered->declare(params, [blender = core_->blender.get()](const ParamDeclaration& param, const std::string& left, const std::string& right, double amount) {
		// Adobe names no time here.
		return blender->interpolateCustom(param, left, right, amount, 0);
	});
}

void ImageEffectPlugin::teardown()
{
	Core& core = *core_;
	core.objects.clear();
	if (std::exchange(core.loaded, false) && core.registration.onUnload) {
		core.registration.onUnload();
	}
}

// ---- the commands ---------------------------------------------------------------------------------------------

Error ImageEffectPlugin::sequenceCreated(Instance& instance) const
{
	core_->objects.started(instance.id());
	return Error::none();
}

Error ImageEffectPlugin::sequenceRestored(Instance& instance) const
{
	core_->objects.started(instance.id());
	return Error::none();
}

void ImageEffectPlugin::sequenceDestroyed(const Instance& instance) const
{
	core_->objects.ended(instance.id());
}

void ImageEffectPlugin::sequenceRenamed(const std::string& from, const Instance& instance) const
{
	core_->objects.renamed(from, instance.id());
}

Error ImageEffectPlugin::paramChanged(ParamChange& change) const
{
	Core& core = *core_;
	const LoweredParam* param = core.lowered->ownerOf(change.changed());
	const LoweredClip* clip = core.lowered->clipOf(change.changed());
	if (param == nullptr && clip == nullptr) {
		// A menu or the data of a feature.
		return Error::none();
	}
	const std::unique_ptr<NativeValues> values = adapters::valuesOf(change);
	Call call(change.profile());
	call.values = values.get();
	const CallScope scope(call);
	const std::shared_ptr<ImageEffect> object = core.object(change.instance().id());
	InstanceChangedArgs args;
	args.isClip = param == nullptr;
	args.name = param == nullptr ? clip->declared->name : param->declared->name;
	args.time = object->host().time().currentTime();
	return InstanceActions::changed(*object, args);
}

Error ImageEffectPlugin::updateParamsUI(ParamAppearance& params, const Instance& instance) const
{
	const std::unique_ptr<NativeValues> values = adapters::valuesOf(params);
	Call call(params.profile());
	call.values = values.get();
	const CallScope scope(call);
	InstanceActions::refresh(*core_->object(instance.id()));
	return Error::none();
}

std::unique_ptr<EffectControl> ImageEffectPlugin::createOverlay(UiParameters& params) const
{
	return makeOverlay(params, [core = core_.get()](const std::string& id) { return core->object(id); });
}

std::unique_ptr<EffectControl> ImageEffectPlugin::createControl(ParameterId parameter, UiParameters& params) const
{
	const LoweredParam* param = core_->lowered->ownerOf(parameter);
	return param == nullptr ? nullptr : makeRow(params, *param, [core = core_.get()](UiParameters& at, const LoweredParam& edited) {
		const std::unique_ptr<NativeValues> values = adapters::valuesOf(at);
		Call call(at.profile());
		call.values = values.get();
		const CallScope scope(call);
		const std::shared_ptr<ImageEffect> object = core->object(at.editInstance().id());
		InstanceChangedArgs args;
		args.name = edited.declared->name;
		args.time = object->host().time().currentTime();
		return InstanceActions::changed(*object, args);
	});
}

Error ImageEffectPlugin::preRender(PreRender& pre) const
{
	Core& core = *core_;
	const std::unique_ptr<NativeValues> values = adapters::valuesOf(pre);
	Call call(pre.profile());
	call.values = values.get();
	const CallScope scope(call);
	Planner planner(pre, core.object(pre.snapshot().instanceId()), *core.lowered);
	call.clipRegion = [&planner](std::string_view clip, Time time) { return planner.clipRegion(clip, time); };
	call.useComposition = [&pre](SceneSnapshot& scene) { useComposition(pre, scene); };
	planner.run();
	return Error::none();
}

Error ImageEffectPlugin::render(const aegrip::RenderFrame& native) const
{
	const RenderPlan& plan = native.kept<RenderPlan>();
	const aegrip::RenderInfo& info = native.info();
	const KernelImage output = native.output().forKernel(info.layerHeight, info);
	const RectI window = native.area().toRectI(info.layerHeight);
	const AlphaPass pass{false, &native.threading(), [&native] { return native.aborted(); }};
	if (plan.identity) {
		const LayerRequest source = plan.inputs.front().request;
		return native.isGpu() ? copyFrame(native.kernelImage(source), output, window, pass) : native.copy(source);
	}

	const RenderSnapshot snapshot = RenderSnapshotBuilder(plan.snapshot).setLicense(licenseOf(Licensing::statusOf(native.snapshot()))).build();
	Call call(native.profile());
	call.renders = Moment{info.time, info.frameRate, info.duration, {{static_cast<double>(info.layerWidth), static_cast<double>(info.layerHeight)}, info.downsample}, info.pixelAspect};
	call.snapshot = &snapshot;
	call.threading = &native.threading();
	call.aborted = pass.abort;
	call.clipRegion = [&](std::string_view clip, Time time) -> std::optional<RectD> {
		const auto found = std::find_if(plan.inputs.begin(), plan.inputs.end(), [&](const RenderPlan::Input& each) { return each.clip == clip && each.time == time; });
		if (found == plan.inputs.end() || !found->extent.connected) {
			return std::nullopt;
		}
		return adapters::regionOf(found->extent.largest, {info.downsample.x / info.pixelAspect, info.downsample.y}, info.layerHeight);
	};
	const CallScope scope(call);
	ImageEffect& effect = *plan.object;

	RenderArgs args;
	args.time = snapshot.info().time;
	args.renderScale = info.downsample;
	args.renderWindow = window;
	args.field = info.field;
	args.draft = info.draft;
	args.gpu = output.gpu.api;
	args.gpuQueue = output.gpu.queue;
	RenderFrame frame(snapshot, args, effect.host().threading(), effect.host().feedback());

	// The images own their pixels, so they outlive the frame's views.
	std::deque<KernelImage> images;
	std::vector<InputImage> others;
	for (const RenderPlan::Input& input : plan.inputs) {
		InputImage image;
		image.clip = input.clip;
		image.time = input.time;
		if (input.extent.connected) {
			KernelImage& pixels = images.emplace_back();
			if (Error error = premultipliedImage(native.kernelImage(input.request), pass, pixels)) {
				return error;
			}
			descOf(pixels).regionOfDefinition = input.extent.largest.toRectI(info.layerHeight);
			image.connected = pixels.connected;
			image.view = pixels.cpu;
			image.gpu = pixels.gpu;
		}
		(input.time == args.time ? frame.inputs : others).push_back(std::move(image));
	}
	frame.setFetcher([&others](std::string_view clip, Time time, InputImage& image) {
		const auto found = std::find_if(others.begin(), others.end(), [&](const InputImage& each) { return each.clip == clip && each.time == time; });
		if (found == others.end()) {
			return false;
		}
		image = *found;
		return image.connected;
	});
	KernelImage target;
	if (Error error = makePremultipliedImage(output, window, target)) {
		return error;
	}
	descOf(target).regionOfDefinition = native.snapshot().largestResult().toRectI(info.layerHeight);
	frame.output = target.cpu;
	frame.outputGpu = target.gpu;

	if (Error error = InstanceActions::render(effect, frame)) {
		return error;
	}
	if (Error error = writePremultiplied(target, output, window, pass)) {
		return error;
	}
	for (const WatermarkConfiguration& mark : InstanceActions::watermarks(effect, snapshot)) {
		if (Error error = native.draw(Watermark(mark))) {
			return error;
		}
	}
	return Error::none();
}

AEGRIP_OFXGRIP_NAMESPACE_END
