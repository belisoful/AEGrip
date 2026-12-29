// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/bridge/EntryPoint.hpp>

#include "ArbitraryData.hpp"
#include "Events.hpp"
#include "Flags.hpp"
#include "GpuFilter.hpp"
#include "Host.hpp"
#include "Params.hpp"
#include "SequenceData.hpp"
#include "SmartRender.hpp"
#include "SoftwareRender.hpp"

#include <aegrip/core/NativeWindow.hpp>
#include <aegrip/raw/EntryArguments.hpp>
#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalKernelBackend.hpp>
#include <aegrip/gpu/MetalLiveImage.hpp>
#include <aegrip/gpu/MetalWatermark.hpp>
#endif

#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

// The author's header passes Adobe's types through as these.
static_assert(sizeof(PF_Cmd) == sizeof(std::int32_t) && sizeof(PF_Err) == sizeof(std::int32_t) && sizeof(A_Err) == sizeof(std::int32_t));

namespace {

using bridge::caught;
using bridge::hostError;

Command commandOf(PF_Cmd selector) noexcept
{
	switch (selector) {
	case PF_Cmd_ABOUT:
		return Command::About;
	case PF_Cmd_GLOBAL_SETUP:
		return Command::GlobalSetup;
	case PF_Cmd_GLOBAL_SETDOWN:
		return Command::GlobalSetdown;
	case PF_Cmd_PARAMS_SETUP:
		return Command::ParamsSetup;
	case PF_Cmd_SEQUENCE_SETUP:
		return Command::SequenceSetup;
	case PF_Cmd_SEQUENCE_RESETUP:
		return Command::SequenceResetup;
	case PF_Cmd_SEQUENCE_FLATTEN:
		return Command::SequenceFlatten;
	case PF_Cmd_GET_FLATTENED_SEQUENCE_DATA:
		return Command::GetFlattenedSequenceData;
	case PF_Cmd_SEQUENCE_SETDOWN:
		return Command::SequenceSetdown;
	case PF_Cmd_DO_DIALOG:
		return Command::Options;
	case PF_Cmd_RENDER:
		return Command::Render;
	case PF_Cmd_SMART_PRE_RENDER:
		return Command::SmartPreRender;
	case PF_Cmd_SMART_RENDER:
		return Command::SmartRender;
	case PF_Cmd_SMART_RENDER_GPU:
		return Command::SmartRenderGpu;
	case PF_Cmd_GPU_DEVICE_SETUP:
		return Command::GpuDeviceSetup;
	case PF_Cmd_GPU_DEVICE_SETDOWN:
		return Command::GpuDeviceSetdown;
	case PF_Cmd_USER_CHANGED_PARAM:
		return Command::UserChangedParam;
	case PF_Cmd_UPDATE_PARAMS_UI:
		return Command::UpdateParamsUI;
	case PF_Cmd_EVENT:
		return Command::Event;
	case PF_Cmd_ARBITRARY_CALLBACK:
		return Command::ArbitraryCallback;
	case PF_Cmd_GET_EXTERNAL_DEPENDENCIES:
		return Command::GetExternalDependencies;
	case PF_Cmd_QUERY_DYNAMIC_FLAGS:
		return Command::QueryDynamicFlags;
	case PF_Cmd_COMPLETELY_GENERAL:
		return Command::CompletelyGeneral;
	default:
		return Command::Unknown;
	}
}

std::string versionText(const EffectVersion& version)
{
	std::string text = std::to_string(version.major) + "." + std::to_string(version.minor);
	return version.bugfix == 0 ? text : text + "." + std::to_string(version.bugfix);
}

void registerGpuBackends()
{
#if defined(AEGRIP_HAS_METAL)
	MetalKernelBackend::registerWithEngine();
	metal::registerMetalLivePublisher();
	registerGpuWatermark(GpuApi::Metal, [](const GpuImage& image, const RectI& window, Point2D frameSize, const Watermark& mark) {
		return metal::metalWatermark(image, window, frameSize, {}, mark, false);
	});
#endif
}

/*! The data another plug-in or the host attached to a command, or an error for none. */
template <typename T>
T& extraOf(const raw::EntryArguments& call)
{
	if (call.extra == nullptr) {
		throw AEGripException(Error::make(ErrorCode::HostCall, "The application sent an incomplete request.", "the command has no extra data"));
	}
	return *static_cast<T*>(call.extra);
}

}  // namespace

/*! Written at the first call, at global setup, and at global setdown, which the host sends on the main
    thread beside no other command. Every other command only reads it. The GPU filter keeps the
    declaration it got at its own start. */
struct EffectModule::State {
	Make make;
	std::shared_ptr<const EffectDeclaration> declaration;
	std::vector<Error> problems;
	HostProfile profile;
	AEGP_PluginID plugin{0};
	bridge::PanelControls panels;
	bridge::FlattenedSequences flattened;

	/*! Two of the host's entry points can be the first call, and only one makes the effect. */
	std::mutex making;

	std::shared_ptr<const EffectDeclaration> declared();
	Error dispatch(const raw::EntryArguments& call);

	Error about(const raw::EntryArguments& call);
	Error globalSetup(const raw::EntryArguments& call);
	Error globalSetdown();
	Error sequence(Command command, const raw::EntryArguments& call);
	/*! Sets up the data of a new effect, of a stored one, or of one whose data was flattened. */
	Error setUpSequence(const raw::EntryArguments& call);
	/*! The same where the copies of an effect share their data. */
	Error setUpSharedSequence(Command command, const raw::EntryArguments& call, const bridge::SharedSequence& shared);
	void storeSetUp(const raw::EntryArguments& call, const Instance& instance, bridge::Identity identity, const bridge::Holding& holding) const;
	void flattenSequence(const raw::EntryArguments& call, const bridge::SharedSequence& shared);
	Error setDownSequence(const raw::EntryArguments& call, const bridge::SharedSequence& shared);
	Instance instanceOf(const PF_InData& in) const;
	/*! Runs a hook that may change the sequence data, and stores the change. */
	template <typename Hook>
	Error editSequence(const raw::EntryArguments& call, const Hook& hook);
	void storeEdited(const raw::EntryArguments& call, const bridge::SharedSequence& shared, const Instance& instance) const;
	Error event(const raw::EntryArguments& call);
	Error userChangedParam(const raw::EntryArguments& call);
	Error options(const raw::EntryArguments& call);
	Error updateParamsUI(const raw::EntryArguments& call);
	Error externalDependencies(const raw::EntryArguments& call);
	Error queryDynamicFlags(const raw::EntryArguments& call);
	void report(PF_OutData* out, const Error& error) const noexcept;
};

EffectModule::EffectModule(Make make) : state_(std::make_unique<State>())
{
	state_->make = make;
}

EffectModule::~EffectModule() = default;

std::int32_t EffectModule::handle(std::int32_t command, void* inData, void* outData, void** params, void* output, void* extra) noexcept
{
	Error error;
	const raw::EntryArguments call{static_cast<PF_Cmd>(command), static_cast<PF_InData*>(inData), static_cast<PF_OutData*>(outData),
	                               reinterpret_cast<PF_ParamDef**>(params), static_cast<PF_LayerDef*>(output), extra};
	if (call.in == nullptr || call.out == nullptr) {
		return PF_Err_BAD_CALLBACK_PARAM;
	}
	try {
		error = state_->dispatch(call);
	} catch (...) {
		error = caught();
	}
	if (error && !error.isCancellation()) {
		state_->report(call.out, error);
	}
	return bridge::codeOf(error);
}

std::int32_t EffectModule::registerWith(void* data, void* callback) noexcept
{
	try {
		const auto text = [](const std::string& value) { return reinterpret_cast<const A_u_char*>(value.c_str()); };
		const std::shared_ptr<const EffectDeclaration> declared = state_->declared();
		const EffectDescriptor& effect = declared->descriptor();
		const std::string entry = kEntryName;
		return reinterpret_cast<PF_PluginDataCB2>(callback)(static_cast<PF_PluginDataPtr>(data), text(effect.name), text(effect.matchName), text(effect.category), text(entry),
		                                                    'eFKT', kOldestAfterEffectsApi.major, kOldestAfterEffectsApi.minor, bridge::kReservedInfo, text(effect.supportUrl));
	} catch (...) {
		const Error error = caught();
		state_->report(nullptr, error);
		return bridge::codeOf(error);
	}
}

std::int32_t EffectModule::gpuFilter(std::uint32_t hostVersion, std::int32_t* index, bool startup, void* suites, void* filter, void* info) noexcept
{
	return bridge::answerGpuFilterEntry({hostVersion, index, startup, suites, filter, info}, [this] {
		std::shared_ptr<const EffectDeclaration> declared = state_->declared();
		if (declared->flags().has(EffectFlag::GpuFloat)) {
			registerGpuBackends();
		}
		return declared;
	});
}

std::shared_ptr<const EffectDeclaration> EffectModule::State::declared()
{
	const std::lock_guard lock(making);
	if (declaration == nullptr) {
		declaration = EffectDeclaration::make(make(), problems);
		for (const Error& problem : problems) {
			systemLog().error(problem.describe());
		}
	}
	if (declaration == nullptr) {
		throw AEGripException(problems.front());
	}
	return declaration;
}

void EffectModule::State::report(PF_OutData* out, const Error& error) const noexcept
{
	try {
		systemLog().error(error.describe());
		if (out == nullptr || error.message().empty()) {
			return;
		}
		std::string text = declaration == nullptr ? std::string() : declaration->descriptor().name + ": ";
		text += error.message();
		if (!error.developerMessage().empty()) {
			text += " (" + error.developerMessage() + ")";
		}
		bridge::copyText(text, out->return_msg, sizeof out->return_msg);
		out->out_flags |= PF_OutFlag_DISPLAY_ERROR_MESSAGE;
	} catch (...) {
		// The host still gets the error's code.
		return;
	}
}

Error EffectModule::State::dispatch(const raw::EntryArguments& call)
{
	const Command command = commandOf(call.command);
	const std::shared_ptr<const EffectDeclaration> kept = declared();
	const EffectDeclaration& effect = *kept;
	effect.effect().command({command, static_cast<int>(call.command), &call});
	const bridge::RenderCall render{effect, profile, *call.in, *call.out};
	switch (command) {
	case Command::About:
		return about(call);
	case Command::GlobalSetup:
		return globalSetup(call);
	case Command::GlobalSetdown:
		return globalSetdown();
	case Command::ParamsSetup:
		bridge::addParams(*call.in, *call.out, effect.params(), profile);
		bridge::nameOptionsButton(*call.in, effect.descriptor().optionsName, profile);
		bridge::registerPanels(*call.in, effect, profile);
		return Error::none();
	case Command::SequenceSetup:
	case Command::SequenceResetup:
	case Command::SequenceFlatten:
	case Command::GetFlattenedSequenceData:
	case Command::SequenceSetdown:
		return sequence(command, call);
	case Command::Options:
		return options(call);
	case Command::SmartPreRender:
		return bridge::smartPreRender(render, extraOf<PF_PreRenderExtra>(call));
	case Command::SmartRender:
	case Command::SmartRenderGpu:
		return bridge::smartRender(render, extraOf<PF_SmartRenderExtra>(call));
	case Command::GpuDeviceSetup:
		return bridge::setUpGpuDevice(render, extraOf<PF_GPUDeviceSetupExtra>(call));
	case Command::GpuDeviceSetdown:
		bridge::tearDownGpuDevice(extraOf<PF_GPUDeviceSetdownExtra>(call));
		return Error::none();
	case Command::UserChangedParam:
		return userChangedParam(call);
	case Command::UpdateParamsUI:
		return updateParamsUI(call);
	case Command::Event:
		return event(call);
	case Command::ArbitraryCallback:
		return bridge::answerArbitrary(*call.in, effect.params(), extraOf<PF_ArbParamsExtra>(call));
	case Command::GetExternalDependencies:
		return externalDependencies(call);
	case Command::QueryDynamicFlags:
		return queryDynamicFlags(call);
	case Command::CompletelyGeneral:
		return editSequence(call, [&](Instance& instance) { return effect.effect().messageReceived(instance, call.extra); });
	case Command::Render:
		return bridge::softwareRender(render, call.params, call.output);
	default:
		// Adobe adds selectors, and a host expects success for one a plug-in does not know.
		return Error::none();
	}
}

Error EffectModule::State::about(const raw::EntryArguments& call)
{
	const EffectDescriptor& effect = declaration->descriptor();
	const std::string text = effect.name + " " + versionText(effect.version) + (effect.about.empty() ? "" : "\r" + effect.about);
	bridge::copyText(text, call.out->return_msg, sizeof call.out->return_msg);
	return Error::none();
}

Error EffectModule::State::globalSetup(const raw::EntryArguments& call)
{
	const PF_InData& in = *call.in;
	profile = HostProfile::forHost(static_cast<std::uint32_t>(in.appl_id), {in.version.major, in.version.minor});
	// After Effects ignores a refusal at registration (Q-AE-005), so this is the first place for one.
	if (Error error = profile.checkSupported()) {
		return error;
	}
	if (profile.supports(Capability::Aegp)) {
		const bridge::Suite<AEGP_UtilitySuite6> utility(in);
		if (utility) {
			bridge::require(utility->AEGP_RegisterWithAEGP(nullptr, declaration->descriptor().name.c_str(), &plugin), "AEGP_RegisterWithAEGP");
		}
	}
	EffectFlags flags = declaration->flags();
	if (flags.has(EffectFlag::GpuFloat)) {
		registerGpuBackends();
	}
	if (profile.supports(Capability::PixelFormatSuite)) {
		bridge::registerPixelFormats(in, declaration->descriptor());
	}
	// This flag stands for After Effects' GPU commands. The other path is a filter of its own.
	if (profile.supports(Capability::GpuFilter)) {
		flags.set(EffectFlag::GpuFloat, false);
	}
	if (!profile.supports(Capability::CustomUI)) {
		flags.set(EffectFlag::CustomUI, false);
	}
	const bridge::OutFlags words = bridge::outFlags(flags);
	call.out->my_version = bridge::packedVersion(declaration->descriptor().version);
	call.out->out_flags = words.first;
	call.out->out_flags2 = words.second;
	systemLog().info(declaration->descriptor().name + " runs in " + profile.describe());
	return Error::none();
}

Error EffectModule::State::globalSetdown()
{
	panels.clear();
	flattened.clear();
	declaration->tearDown();
	// The host can unload the binary after this command. Any effect can have used the window thread.
	releaseWindowPlatform();
	KernelEngine::shared().releaseDeviceState();
	const std::lock_guard lock(making);
	declaration.reset();
	return Error::none();
}

Instance EffectModule::State::instanceOf(const PF_InData& in) const
{
	return bridge::decodeSequence(in, bridge::SharedSequence(in, profile), declaration->descriptor().sequenceType);
}

void EffectModule::State::storeSetUp(const raw::EntryArguments& call, const Instance& instance, bridge::Identity identity, const bridge::Holding& holding) const
{
	const Bytes bytes = bridge::encodeSequence(instance, identity, holding);
	if (call.command == PF_Cmd_SEQUENCE_SETUP) {
		// The arguments hold no data yet.
		call.out->sequence_data = bridge::newHandle(*call.in, bytes.data(), bytes.size());
	} else {
		bridge::storeSequence(*call.in, *call.out, bytes);
	}
}

Error EffectModule::State::setUpSequence(const raw::EntryArguments& call)
{
	const PF_InData& in = *call.in;
	const bool isNew = call.command == PF_Cmd_SEQUENCE_SETUP || in.sequence_data == nullptr;
	const bridge::StoredSequence stored = isNew ? bridge::StoredSequence{} : bridge::storedSequence(in);
	if (stored.holding.isLive) {
		// The host can also send data that is set up already.
		call.out->sequence_data = in.sequence_data;
		return Error::none();
	}
	const std::shared_ptr<const FlatType>& type = declaration->descriptor().sequenceType;
	Instance instance = isNew ? Instance::create(type) : bridge::decodeSequence(in, type);
	const bool livesOn = !isNew && flattened.takeLife(stored.flat);
	if (!livesOn) {
		if (Error error = isNew ? declaration->sequenceCreated(instance) : declaration->sequenceRestored(instance)) {
			return error;
		}
	}
	try {
		// Restored data can be a duplicate of another effect's.
		storeSetUp(call, instance, isNew ? bridge::Identity::Kept : bridge::Identity::Shared, {.reference = {}, .isLive = true, .isCopy = false});
	} catch (...) {
		if (livesOn) {
			flattened.keepLife(stored.flat);
		} else {
			declaration->sequenceDestroyed(instance);
		}
		throw;
	}
	return Error::none();
}

Error EffectModule::State::setUpSharedSequence(Command command, const raw::EntryArguments& call, const bridge::SharedSequence& shared)
{
	const PF_InData& in = *call.in;
	const bridge::EffectNumber number = shared.number().value();
	const std::shared_ptr<const FlatType>& type = declaration->descriptor().sequenceType;
	const bool isNew = command == Command::SequenceSetup;
	const bridge::StoredSequence stored = isNew || in.sequence_data == nullptr ? bridge::StoredSequence{} : bridge::storedSequence(in);

	// Without data this is a copy for a render thread. It takes the data of the effect it copies, whose
	// hooks ran there. A copy that comes first registers nothing, so the effect's own data still does.
	const bool isCopy = !isNew && (in.sequence_data == nullptr || stored.holding.isCopy);
	const bool isHeld = stored.holding.reference == number;
	if (isCopy && isHeld) {
		call.out->sequence_data = in.sequence_data;
		return Error::none();
	}
	const bool wasFlattened = !isNew && !isCopy && !isHeld && flattened.takeReference(number);
	const bool hasOwned = isHeld || wasFlattened;
	const bridge::SharedBytes live = hasOwned ? shared.read() : shared.join();
	bool owns = hasOwned || live != nullptr;
	std::optional<Instance> own;
	std::optional<Instance> former;
	bool startedLife = false;
	const auto giveBack = [&] {
		if (wasFlattened) {
			flattened.keepReference(number);
		} else if (owns && !isHeld) {
			shared.leave();
		}
		if (startedLife) {
			declaration->sequenceDestroyed(*own);
		}
	};
	try {
		if (isCopy || (isNew && live != nullptr)) {
			storeSetUp(call, live != nullptr ? bridge::decodeSequence(*live, type) : Instance::create(type), bridge::Identity::Kept,
			           {.reference = owns ? std::optional(number) : std::nullopt, .isLive = false, .isCopy = isCopy});
			return Error::none();
		}
		Instance& instance = own.emplace(isNew ? Instance::create(type) : bridge::decodeSequence(in, type));
		// Restored data can be a duplicate of another effect's.
		const bridge::Identity identity = isNew || isHeld ? bridge::Identity::Kept : bridge::Identity::Shared;
		if (live != nullptr) {
			former.emplace(bridge::decodeSequence(*live, type));
		}
		// The host can bring other data back, as of an earlier state. That data then takes the life over.
		if (!former || former->flatten() != stored.flat) {
			if (Error error = isNew ? declaration->sequenceCreated(instance) : declaration->sequenceRestored(instance)) {
				giveBack();
				return error;
			}
			startedLife = true;
		}
		const auto bytes = std::make_shared<const Bytes>(bridge::encodeSequence(instance, identity));
		if (!owns) {
			if (const bridge::SharedBytes others = shared.offer(bytes)) {
				former.emplace(bridge::decodeSequence(*others, type));
			}
			owns = true;
		}
		storeSetUp(call, instance, identity, {.reference = number, .isLive = false, .isCopy = false});
		// The data of the host counts for every copy.
		shared.publish(bytes);
	} catch (...) {
		giveBack();
		throw;
	}
	if (startedLife && former) {
		declaration->sequenceDestroyed(*former);
	}
	return Error::none();
}

void EffectModule::State::flattenSequence(const raw::EntryArguments& call, const bridge::SharedSequence& shared)
{
	const PF_InData& in = *call.in;
	const bridge::Holding holding = bridge::storedSequence(in).holding;
	const Bytes bytes = bridge::encodeSequence(bridge::decodeSequence(in, shared, declaration->descriptor().sequenceType), bridge::Identity::Shared);
	// The effect lives on, and its copies still render. The next setup or setdown takes this over.
	Bytes flat = holding.isLive ? bridge::storedSequence(bytes).flat : Bytes{};
	bridge::storeSequence(in, *call.out, bytes);
	if (holding.reference && holding.reference == shared.number()) {
		flattened.keepReference(*holding.reference);
	} else if (holding.isLive) {
		flattened.keepLife(std::move(flat));
	}
}

Error EffectModule::State::setDownSequence(const raw::EntryArguments& call, const bridge::SharedSequence& shared)
{
	const PF_InData& in = *call.in;
	call.out->sequence_data = nullptr;
	if (in.sequence_data == nullptr) {
		return Error::none();
	}
	// The host has no further use for the data, so it all goes back whatever the author's code does.
	bridge::StoredSequence stored;
	std::optional<Instance> instance;
	Error failure;
	try {
		stored = bridge::storedSequence(in);
		instance.emplace(bridge::decodeSequence(in, shared, declaration->descriptor().sequenceType));
	} catch (...) {
		failure = caught();
	}
	bridge::disposeHandle(in, in.sequence_data);
	const std::optional<bridge::EffectNumber> number = shared.number();
	bool isLast = false;
	if (number) {
		const bool owns = stored.holding.reference == number || (!stored.holding.isCopy && flattened.takeReference(number));
		// The effect lives on in its other copies.
		isLast = owns && shared.leave();
	} else {
		isLast = stored.holding.isLive || flattened.takeLife(stored.flat);
	}
	if (isLast && instance) {
		declaration->sequenceDestroyed(*instance);
	}
	return failure;
}

Error EffectModule::State::sequence(Command command, const raw::EntryArguments& call)
{
	const PF_InData& in = *call.in;
	const bridge::SharedSequence shared(in, profile);
	switch (command) {
	case Command::SequenceSetup:
	case Command::SequenceResetup:
		return shared.number() ? setUpSharedSequence(command, call, shared) : setUpSequence(call);
	case Command::SequenceFlatten:
		if (in.sequence_data != nullptr) {
			flattenSequence(call, shared);
		}
		return Error::none();
	case Command::GetFlattenedSequenceData: {
		// After Effects crashes when this place keeps an old pointer (Q-AE-004).
		call.out->sequence_data = nullptr;
		if (in.sequence_data != nullptr) {
			const Bytes bytes = bridge::encodeSequence(bridge::decodeSequence(in, shared, declaration->descriptor().sequenceType), bridge::Identity::Shared);
			call.out->sequence_data = bridge::newHandle(in, bytes.data(), bytes.size());
		}
		return Error::none();
	}
	default:
		return setDownSequence(call, shared);
	}
}

template <typename Hook>
Error EffectModule::State::editSequence(const raw::EntryArguments& call, const Hook& hook)
{
	const bridge::SharedSequence shared(*call.in, profile);
	const auto decoded = [&] { return bridge::decodeSequence(*call.in, shared, declaration->descriptor().sequenceType); };
	Instance instance = decoded();
	const std::string former = instance.id();
	// The first change makes a duplicated effect its own.
	instance.takeOwnId();
	const bool isRenamed = instance.id() != former;
	if (isRenamed) {
		declaration->sequenceRenamed(former, instance);
	}
	Error error;
	try {
		error = hook(instance);
	} catch (...) {
		error = caught();
	}
	if (error) {
		if (isRenamed) {
			// Nothing is stored, so the data keeps its old identifier.
			declaration->sequenceRenamed(instance.id(), decoded());
		}
		return error;
	}
	storeEdited(call, shared, instance);
	return Error::none();
}

void EffectModule::State::storeEdited(const raw::EntryArguments& call, const bridge::SharedSequence& shared, const Instance& instance) const
{
	const bridge::Holding holding = call.in->sequence_data == nullptr ? bridge::Holding{} : bridge::storedSequence(*call.in).holding;
	auto bytes = std::make_shared<const Bytes>(bridge::encodeSequence(instance));
	if (bridge::storeSequence(*call.in, *call.out, bridge::encodeSequence(instance, bridge::Identity::Kept, holding))) {
		shared.publish(std::move(bytes));
		// After Effects copies the data to its render threads for this flag only.
		call.out->out_flags |= PF_OutFlag_FORCE_RERENDER;
	}
}

Error EffectModule::State::event(const raw::EntryArguments& call)
{
	if (!profile.supports(Capability::CustomUI) || !declaration->flags().has(EffectFlag::CustomUI)) {
		return Error::none();
	}
	const bridge::SharedSequence shared(*call.in, profile);
	std::optional<Instance> instance;
	const auto decoded = [&] { return bridge::decodeSequence(*call.in, shared, declaration->descriptor().sequenceType); };
	const auto read = [&]() -> Instance& {
		if (!instance) {
			instance.emplace(decoded());
		}
		return *instance;
	};
	bool isRenamed = false;
	const auto renamed = [&](const std::string& former) {
		isRenamed = true;
		declaration->sequenceRenamed(former, *instance);
	};
	bridge::CommandParams host(*call.in, call.params, profile, plugin);
	bool edited = false;
	const Error error = panels.answer({*declaration, *call.in, host, read, renamed}, extraOf<PF_EventExtra>(call), edited);
	if (!error && edited) {
		storeEdited(call, shared, read());
	} else if (isRenamed) {
		// Nothing is stored, so the data keeps its old identifier.
		declaration->sequenceRenamed(instance->id(), decoded());
	}
	return error;
}

Error EffectModule::State::userChangedParam(const raw::EntryArguments& call)
{
	const auto& extra = extraOf<const PF_UserChangedParamExtra>(call);
	const ParamSpec* spec = declaration->params().at(extra.param_index);
	if (spec == nullptr) {
		return hostError(PF_Err_INVALID_INDEX, "USER_CHANGED_PARAM");
	}
	bridge::CommandParams host(*call.in, call.params, profile, plugin);
	const Error error = editSequence(call, [&](Instance& instance) {
		ParamChange change(spec->id, instance, declaration->params(), host);
		return declaration->paramChanged(change);
	});
	if (!error && !host.message().empty()) {
		// Without the error flag the host shows it as plain information.
		bridge::copyText(host.message(), call.out->return_msg, sizeof call.out->return_msg);
	}
	return error;
}

Error EffectModule::State::options(const raw::EntryArguments& call)
{
	std::string message;
	const Error error = editSequence(call, [&](Instance& instance) { return declaration->effect().options(instance, message); });
	if (!error && !message.empty()) {
		bridge::copyText(message, call.out->return_msg, sizeof call.out->return_msg);
	}
	return error;
}

Error EffectModule::State::updateParamsUI(const raw::EntryArguments& call)
{
	if (!declaration->descriptor().updatesParameterUI || call.params == nullptr) {
		return Error::none();
	}
	bridge::CommandParams host(*call.in, call.params, profile, plugin);
	ParamAppearance appearance(declaration->params(), host);
	const Instance instance = instanceOf(*call.in);
	return declaration->updateParamsUI(appearance, instance);
}

Error EffectModule::State::externalDependencies(const raw::EntryArguments& call)
{
	auto& extra = extraOf<PF_ExtDependenciesExtra>(call);
	extra.dependencies_strH = nullptr;
	if (extra.check_type == PF_DepCheckType_NONE) {
		return Error::none();
	}
	const Instance instance = instanceOf(*call.in);
	const std::string names = declaration->effect().externalDependencies(instance, extra.check_type == PF_DepCheckType_MISSING_DEPENDENCIES);
	if (!names.empty()) {
		extra.dependencies_strH = bridge::newHandle(*call.in, names.c_str(), names.size() + 1);
	}
	return Error::none();
}

Error EffectModule::State::queryDynamicFlags(const raw::EntryArguments& call)
{
	const EffectDescriptor& effect = declaration->descriptor();
	// The host passes no usable parameter array here, so the values come from checkouts.
	bridge::CommandParams host(*call.in, nullptr, profile, plugin);
	const DynamicFlags declared{effect.readsOtherTimes, effect.variesOverTime, effect.everyPixelIndependent, effect.readsTransparentPixels};
	DynamicFlags now = declared;
	if (Error error = declaration->effect().dynamicFlags(ParamReader(declaration->params(), host), now)) {
		return error;
	}
	if ((now.readsOtherTimes && !declared.readsOtherTimes) || (now.variesOverTime && !declared.variesOverTime) || (now.everyPixelIndependent && !declared.everyPixelIndependent) ||
	    (now.readsTransparentPixels && !declared.readsTransparentPixels)) {
		return Error::make(ErrorCode::Failed, "The effect failed.", "dynamicFlags turns on a flag that the descriptor does not state");
	}
	EffectFlags flags = declaration->flags();
	flags.set(EffectFlag::OtherTimes, now.readsOtherTimes);
	flags.set(EffectFlag::VariesWithoutParameters, now.variesOverTime);
	flags.set(EffectFlag::EveryPixelIndependent, now.everyPixelIndependent);
	flags.set(EffectFlag::ReadsTransparentPixels, now.readsTransparentPixels);
	const bridge::OutFlags words = bridge::outFlags(flags);
	call.out->out_flags = words.first;
	call.out->out_flags2 = words.second;
	return Error::none();
}

AEGRIP_NAMESPACE_END
