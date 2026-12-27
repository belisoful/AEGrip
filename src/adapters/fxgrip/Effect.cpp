// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/Effect.hpp>

#include "AdobeServices.hpp"
#include "Lowering.hpp"

#include <aegrip/adapters/fxgrip/Regression.hpp>
#include <aegrip/adapters/fxgrip/Telemetry.hpp>
#include <aegrip/ae/features/About.hpp>
#include <aegrip/ae/features/Debug.hpp>
#include <aegrip/ae/features/InstanceTracker.hpp>
#include <aegrip/ae/features/Localization.hpp>
#include <aegrip/ae/features/Versioning.hpp>
#include <aegrip/core/CustomInterpolation.hpp>
#include <aegrip/gpu/AlphaConversion.hpp>

#include <algorithm>
#include <cmath>
#include <exception>
#include <random>
#include <set>
#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! The most frames of one clip a render reads. A wrong range would fill the memory. */
constexpr double kMostFrames = 1000;
/*! The requests that ask for a layer's extent and no pixels count from here. */
constexpr int kFirstProbe = 100000;

void throwIf(const Error& error)
{
	if (error) {
		throw AEGripException(error);
	}
}

/*! The smallest whole pixels that cover a region in full-size pixels with y up. */
PixelRect pixelsOf(const RectD& region, Point2D scale, int layerHeight)
{
	if (region.empty()) {
		return {};
	}
	const auto whole = [](double side) { return static_cast<int>(std::clamp<double>(side, -PixelRect::kFar, PixelRect::kFar)); };
	// A side that lies on a pixel's edge stays there, whatever the division left behind it.
	constexpr double kEdge = 1e-6;
	const RectI pixels{whole(std::floor(region.x1 * scale.x + kEdge)), whole(std::floor(region.y1 * scale.y + kEdge)), whole(std::ceil(region.x2 * scale.x - kEdge)), whole(std::ceil(region.y2 * scale.y - kEdge))};
	return PixelRect::fromRectI(pixels, layerHeight);
}

RectD regionOf(const PixelRect& pixels, Point2D scale, int layerHeight)
{
	if (pixels.empty()) {
		return {};
	}
	const RectI r = pixels.toRectI(layerHeight);
	return {r.x1 / scale.x, r.y1 / scale.y, r.x2 / scale.x, r.y2 / scale.y};
}

/*! What the pre-render leaves for the render. */
struct RenderPlan {
	struct Input {
		std::string clip;
		Time time{0};
		LayerRequest request;
		LayerExtent extent;
	};
	RenderSnapshot snapshot;
	/*! The output is the first input as it is. */
	bool identity{false};
	std::vector<Input> inputs;
};

/*! The profile of a command that names no host: an effect starts or ends. */
const HostProfile& unnamedHost()
{
	static const HostProfile profile = HostProfile::forHost(0, {});
	return profile;
}

bool isButton(ParameterType type) noexcept
{
	return type == ParameterType::PushButton || type == ParameterType::Analyzer || type == ParameterType::Help;
}

}  // namespace

// ---- RenderContext ------------------------------------------------------------------------------------

const InputImage* RenderContext::inputAt(std::string_view clip, Time at) const noexcept
{
	for (const InputImage& image : inputs) {
		if (image.clip == clip && image.time == at) {
			return &image;
		}
	}
	return nullptr;
}

Error RenderContext::forEachBand(const std::function<void(const RectI& band)>& work, unsigned bandCount) const
{
	const int height = renderWindow.height();
	if (height <= 0 || renderWindow.width() <= 0) {
		return Error::none();
	}
	ThreadingService& threads = services.threading();
	const unsigned wanted = bandCount == 0 ? threads.cpuCount() * 4 : bandCount;
	const unsigned count = std::clamp(wanted, 1u, static_cast<unsigned>(height));
	const Error error = threads.parallelFor(count, [&](unsigned index, unsigned total) {
		if (abortRequested()) {
			return;
		}
		RectI band = renderWindow;
		band.y1 = renderWindow.y1 + static_cast<int>(static_cast<std::int64_t>(height) * index / total);
		band.y2 = renderWindow.y1 + static_cast<int>(static_cast<std::int64_t>(height) * (index + 1) / total);
		work(band);
	});
	if (error) {
		return error;
	}
	return abortRequested() ? Error::cancelled() : Error::none();
}

// ---- Effect -------------------------------------------------------------------------------------------

Effect::Effect() : bus_(std::make_unique<EventBus>()), extensions_(std::make_unique<ExtensionSystem>(*this)) {}
Effect::~Effect() = default;

HostServices& Effect::services()
{
	if (!services_) {
		throw AEGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
	}
	return *services_;
}

const EffectManifest& Effect::manifest() const
{
	if (manifest_ == nullptr) {
		throw AEGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
	}
	return *manifest_;
}

ParameterModel& Effect::parameters()
{
	if (!parameters_) {
		throw AEGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
	}
	return *parameters_;
}

PresetManager& Effect::presets()
{
	if (!presets_) {
		throw AEGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
	}
	return *presets_;
}

Parameter* Effect::param(ParameterId id)
{
	return parameters_ ? parameters_->find(id) : nullptr;
}

Parameter* Effect::param(std::string_view key)
{
	return parameters_ ? parameters_->find(key) : nullptr;
}

Error Effect::rerollRandom(std::string_view key)
{
	ParameterService& params = services().parameters();
	const ParameterSpec* spec = params.spec(params.idForKey(key));
	if (spec == nullptr || spec->type != ParameterType::Random) {
		return Error::make(ErrorCode::BadIndex, "No Random parameter has the key " + std::string(key));
	}
	const double low = spec->minimum.empty() ? 0.0 : spec->minimum[0];
	const double high = spec->maximum.empty() ? kMostInteger : spec->maximum[0];
	const auto lowest = static_cast<std::int64_t>(std::ceil(std::max(std::min(low, high), -kMostInteger)));
	const auto highest = static_cast<std::int64_t>(std::floor(std::min(std::max(low, high), kMostInteger)));
	std::random_device seed;
	std::mt19937_64 engine(seed());
	std::uniform_int_distribution<std::int64_t> draw(lowest, std::max(lowest, highest));
	return params.setCurrent(spec->id, Value(static_cast<int>(draw(engine))));
}

void Effect::setClickAction(std::string name, ClickAction action)
{
	if (action) {
		clickActions_.insert_or_assign(std::move(name), std::move(action));
	} else {
		clickActions_.erase(name);
	}
}

const Effect::ClickAction* Effect::clickAction(std::string_view name) const
{
	const auto found = clickActions_.find(name);
	return found == clickActions_.end() ? nullptr : &found->second;
}

void Effect::setChangeAction(std::string name, ChangeAction action)
{
	if (action) {
		changeActions_.insert_or_assign(std::move(name), std::move(action));
	} else {
		changeActions_.erase(name);
	}
}

const Effect::ChangeAction* Effect::changeAction(std::string_view name) const
{
	const auto found = changeActions_.find(name);
	return found == changeActions_.end() ? nullptr : &found->second;
}

void Effect::loadExtensions(ExtensionSystem&) {}

Error Effect::onCreate()
{
	return Error::none();
}

Error Effect::onMigrate(unsigned, unsigned, Version)
{
	return Error::none();
}

Error Effect::onInstanceChanged(const ChangeEvent&)
{
	return Error::none();
}

Error Effect::onParameterClicked(ParameterId)
{
	return Error::none();
}

Error Effect::onBuildSnapshot(RenderSnapshotBuilder&, const RenderInfo&)
{
	return Error::none();
}

Error Effect::onRegionOfDefinition(const RegionArgs&, const RenderSnapshot&, RectD&, bool&)
{
	return Error::none();
}

Error Effect::onRegionsOfInterest(const RegionArgs&, const RenderSnapshot&, std::map<std::string, RectD>&, bool&)
{
	return Error::none();
}

Error Effect::onFramesNeeded(Time, const RenderSnapshot&, std::map<std::string, std::vector<FrameRange>>&, bool&)
{
	return Error::none();
}

Error Effect::onIsIdentity(const RegionArgs&, const RenderSnapshot&, std::string&, Time&, bool&)
{
	return Error::none();
}

std::string Effect::interpolateCustom(const ParameterSpec&, std::string_view left, std::string_view right, double amount) const
{
	return interpolateCustomText(left, right, amount);
}

// ---- The core and a command's session -------------------------------------------------------------------

/*! What the process keeps for an effect. Constant after `declareParams`. */
struct ManifestEffect::Core {
	std::unique_ptr<EffectFactory> factory;
	std::filesystem::path plugin;
	std::shared_ptr<SystemPaths> paths;
	std::unique_ptr<LoweredManifest> lowered;
	Identity identity;
	const Licensing* licensing{nullptr};
	const StringTable* strings{nullptr};
	std::vector<PanelRule> rules;

	const EffectManifest& manifest() const { return lowered->manifest(); }
	EffectManifest prepared();
	void addFeatures(EffectDescriptor& descriptor);
	std::vector<SchemaMoves> moves() const;
	void parseRules();
	ServiceContext context(const HostProfile& profile, NativeValues* values) const { return {*lowered, identity, profile, *paths, values, nullptr, {}, std::nullopt}; }
};

/*! An author's object for one command. */
class Session {
public:
	Session(const EffectFactory& factory, const Licensing* licensing, const StringTable* strings, ServiceContext context, Phase phase);
	~Session() { effect_->extensions().unloadAll(); }
	Session(const Session&) = delete;
	Session& operator=(const Session&) = delete;

	Effect& effect() noexcept { return *effect_; }
	AdobeServices& services() noexcept { return *services_; }
	Error post(EventId id, bool reverse = false)
	{
		PlainEvent event(id);
		return effect_->bus().post(event, reverse);
	}
	Error changed(const LoweredParameter* parameter, const std::string& name);

private:
	void loadExtensions(Phase phase);
	Error clicked(const ParameterSpec& spec, const ChangeEvent& change);
	std::unique_ptr<Effect> effect_;
	AdobeServices* services_{nullptr};
};

Session::Session(const EffectFactory& factory, const Licensing* licensing, const StringTable* strings, ServiceContext context, Phase phase) : effect_(factory.create())
{
	if (!effect_) {
		throw AEGripException(Error::make(ErrorCode::Failed, "The effect's factory made no object"));
	}
	Effect& effect = *effect_;
	effect.manifest_ = &context.lowered.manifest();
	effect.licensing_ = licensing;
	effect.strings_ = strings;
	auto services = std::make_unique<AdobeServices>(std::move(context), *effect.bus_);
	services_ = services.get();
	effect.services_ = std::move(services);
	services_->setPhase(Phase::CreateInstance);
	effect.parameters_ = std::make_unique<ParameterModel>(services_->parameters());
	loadExtensions(phase);
	effect.loadExtensions(*effect.extensions_);
	post(EventId::CreateInstance);
	throwIf(effect.onCreate());
	services_->setPhase(phase);
}

void Session::loadExtensions(Phase phase)
{
	Effect& effect = *effect_;
	const EffectManifest& manifest = effect.manifest();
	// The render reads the snapshot alone, and an effect that starts or ends has no parameters.
	const bool reads = phase == Phase::InstanceChanged || phase == Phase::BuildSnapshot;
	if (reads && manifest.property("manageMeta", true)) {
		effect.metaExtension_ = static_cast<MetaExtension*>(effect.extensions_->load(std::make_unique<MetaExtension>()));
		if (effect.metaExtension_ != nullptr) {
			effect.parameters_->setMetaManager(&effect.metaExtension_->manager());
		}
	}
	effect.presets_ = std::make_unique<PresetManager>(effect, effect.meta());
	const std::vector<Parameter*>& all = effect.parameters_->all();
	if (phase == Phase::InstanceChanged && std::any_of(all.begin(), all.end(), [](const Parameter* each) { return each->type() == ParameterType::Presets; })) {
		effect.extensions_->load(std::make_unique<PresetsExtension>(effect.meta()));
	}
	if (const auto declared = manifest.properties.find(std::string(kTelemetryProperty)); phase != Phase::Render && declared != manifest.properties.end() && declared->second.is<std::string>()) {
		const std::string& measurementId = declared->second.as<std::string>();
		if (!measurementId.empty() && measurementId.front() != '-') {
			effect.extensions_->load(std::make_unique<TelemetryExtension>(measurementId));
		}
	}
	if (phase == Phase::CreateInstance && manifest.property("regression", false)) {
		effect.extensions_->load(std::make_unique<RegressionExtension>());
	}
}

Error Session::changed(const LoweredParameter* parameter, const std::string& name)
{
	const ParameterId id = parameter == nullptr ? kParameterIdNone : parameter->spec.id;
	const Time now = services_->time().currentTime();
	ChangeEvent event(EventId::InstanceChanged, id, name, now, ChangeReason::UserEdited);
	if (Error error = effect_->bus().post(event)) {
		return error;
	}
	if (Error error = effect_->onInstanceChanged(event)) {
		return error;
	}
	if (parameter == nullptr) {
		return Error::none();
	}
	if (isButton(parameter->spec.type)) {
		return clicked(parameter->spec, event);
	}
	const Effect::ChangeAction* action = effect_->changeAction(parameter->spec.selector);
	if (action == nullptr) {
		return Error::none();
	}
	// The action can replace its own entry.
	const Effect::ChangeAction run = *action;
	return run(id, now);
}

Error Session::clicked(const ParameterSpec& spec, const ChangeEvent& change)
{
	// A selector that names a registered action replaces the button's default action.
	const Effect::ClickAction* found = spec.selector.empty() ? nullptr : effect_->clickAction(spec.selector);
	const Effect::ClickAction action = found == nullptr ? Effect::ClickAction{} : *found;
	if (const auto link = spec.meta.find("reroll"); !action && link != spec.meta.end() && link->second.is<std::string>()) {
		if (Error error = effect_->rerollRandom(link->second.as<std::string>())) {
			systemLog().warning("Reroll failed: " + error.describe());
		}
	}
	ChangeEvent event(EventId::ParameterClicked, spec.id, spec.key, change.time, change.reason);
	if (Error error = effect_->bus().post(event)) {
		return error;
	}
	if (Error error = effect_->onParameterClicked(spec.id)) {
		return error;
	}
	return action ? action(spec.id, change.time) : Error::none();
}

// ---- ManifestEffect: the declaration ---------------------------------------------------------------------

namespace {

/*! Leaves out the parameters an observer of the describe bus vetoes. */
void removeVetoed(std::vector<ParameterSpec>& parameters, EventBus& bus)
{
	std::erase_if(parameters, [&bus](const ParameterSpec& spec) {
		ApiEvent event(EventId::ApiParameterAddPre, spec.id);
		event.spec = &spec;
		return static_cast<bool>(bus.post(event));
	});
	for (ParameterSpec& spec : parameters) {
		removeVetoed(spec.children, bus);
	}
}

}  // namespace

EffectManifest ManifestEffect::Core::prepared()
{
	EventBus& bus = factory->describeBus();
	factory->onLoad(systemLog());
	PlainEvent load(EventId::Load);
	throwIf(bus.post(load));
	EffectManifest manifest = factory->manifest();
	factory->augmentManifest(manifest);
	ManifestEvent parameters(EventId::AddParameters, manifest.parameters);
	throwIf(bus.post(parameters));
	removeVetoed(manifest.parameters, bus);
	manifest.applyTargetPresetDefaults();
	return manifest;
}

std::vector<SchemaMoves> ManifestEffect::Core::moves() const
{
	std::vector<SchemaMoves> steps;
	for (const Migration& migration : manifest().migrations) {
		SchemaMoves step;
		step.fromSchema = migration.fromSchemaVersion;
		for (const auto& [oldKey, newKey] : migration.renames) {
			const LoweredParameter* from = lowered->find(oldKey);
			const LoweredParameter* to = lowered->find(newKey);
			if (from == nullptr || to == nullptr) {
				continue;
			}
			const auto stored = [](const LoweredParameter& each) { return LoweredManifest::storedForm(each.spec.type); };
			if (stored(*from) != stored(*to)) {
				throwIf(Error::make(ErrorCode::InvalidManifest, "A rename needs two parameters of one type").with("from", oldKey).with("to", newKey));
			}
			step.moves[from->spec.id] = to->spec.id;
			if (from->companion != kParameterIdNone && from->type != ParamType::TopicStart) {
				step.moves[from->companion] = to->companion;
			}
		}
		steps.push_back(std::move(step));
	}
	return steps;
}

void ManifestEffect::Core::parseRules()
{
	if (!manifest().property("manageVisibility", true)) {
		return;
	}
	for (const LoweredParameter& parameter : lowered->parameters()) {
		PanelRule rule;
		rule.param = parameter.spec.id;
		for (const auto& [text, out] : {std::pair{&parameter.spec.visibleWhen, &rule.visible}, std::pair{&parameter.spec.enabledWhen, &rule.enabled}}) {
			if (Error error = Rule::parse(*text, *out)) {
				systemLog().error("A rule of " + parameter.spec.key + " does not read: " + error.describe());
			}
		}
		if (!rule.visible.empty() || !rule.enabled.empty()) {
			rules.push_back(std::move(rule));
		}
	}
}

void ManifestEffect::Core::addFeatures(EffectDescriptor& descriptor)
{
	const EffectManifest& m = manifest();
	if (m.property("trackInstances", false)) {
		descriptor.add<InstanceTracker>();
	}
	descriptor.add<Versioning>(StoredVersion{m.schemaVersion, m.version}, moves(), [this](const StoredVersion& from, const StoredVersion& to, MigrationValues& values) {
		const std::unique_ptr<NativeValues> native = valuesOf(values);
		Session session(*factory, licensing, strings, context(values.profile(), native.get()), Phase::None);
		return session.effect().onMigrate(from.schema, to.schema, from.plugin);
	});
	Licensing* made = nullptr;
	if (!m.licensing.empty()) {
		const EffectIdentity& who = m.identity;
		made = &descriptor.add<Licensing>(m.licensing, LicensedProduct{who.productId.empty() ? who.pluginId : who.productId, who.name, m.version}, paths, factory->licensingProvider(), plugin);
		licensing = made;
	}
	if (!m.about.empty()) {
		descriptor.add<About>(m.about, paths);
	}
	if (m.property("debugMenu", false) && factory->allowsDebugFeatures()) {
		std::set<ParameterId> keepHidden;
		for (const LoweredParameter& parameter : lowered->parameters()) {
			if (parameter.spec.appFlags.has(AppFlag::NoDebug)) {
				keepHidden.insert(parameter.spec.id);
			}
			if (parameter.spec.type == ParameterType::FontMenu) {
				keepHidden.insert(parameter.companion);
			}
		}
		descriptor.add<Debug>(std::move(keepHidden), made);
	}
	if (m.property("internationalize", false)) {
		if (std::optional<StringTable> table = findStringTable(plugin, preferredLanguages())) {
			strings = &descriptor.add<Localization>(std::move(*table)).table();
		}
	}
}

ManifestEffect::ManifestEffect(std::unique_ptr<EffectFactory> factory) : core_(std::make_unique<Core>())
{
	core_->factory = std::move(factory);
}

ManifestEffect::~ManifestEffect() = default;

const EffectManifest& ManifestEffect::manifest() const
{
	if (!core_->lowered) {
		throw AEGripException(Error::make(ErrorCode::WrongPhase, "The manifest is ready after setup"));
	}
	return core_->manifest();
}

const std::vector<std::string>& ManifestEffect::omittedParameters() const
{
	static const std::vector<std::string> none;
	return core_->lowered ? core_->lowered->omitted() : none;
}

void ManifestEffect::setup(EffectDescriptor& descriptor)
{
	Core& core = *core_;
	if (!core.factory) {
		throwIf(Error::make(ErrorCode::InvalidManifest, "The effect has no factory"));
	}
	EffectManifest manifest = core.prepared();
	core.plugin = pluginFileOf(&kFirstProbe);
	core.paths = std::make_shared<SystemPaths>(manifest.identity.pluginId);
	core.identity = {manifest.identity.pluginId, manifest.identity.uuid, manifest.version, {}, core.plugin};
	const std::vector<ParameterSpec> all = manifest.flattenedParameters();
	const bool hasPresets = std::any_of(all.begin(), all.end(), [](const ParameterSpec& spec) { return spec.type == ParameterType::Presets; });
	core.lowered = std::make_unique<LoweredManifest>(std::move(manifest), core.plugin, hasPresets ? core.paths->userSupportDirectory() : std::filesystem::path());
	core.lowered->describe(descriptor);
	core.addFeatures(descriptor);
	core.parseRules();
	EventBus& bus = core.factory->describeBus();
	for (const EventId id : {EventId::Describe, EventId::DescribeInContext}) {
		DescribeEvent event(id, core.manifest().identity.kind);
		throwIf(bus.post(event));
	}
	for (const std::string& each : core.lowered->omitted()) {
		systemLog().warning("A parameter is left out: " + each);
	}
	if (core.manifest().capabilities.colorManagement) {
		systemLog().warning("Adobe's hosts convert the colors themselves, so the effect's color management has no part there");
	}
}

void ManifestEffect::declareParams(ParamDeclarations& params)
{
	const Core& core = *core_;
	core.lowered->declare(params, [factory = core.factory.get()](const ParameterSpec& spec, std::string_view left, std::string_view right, double amount) {
		const std::unique_ptr<fxgrip::Effect> effect = factory->create();
		return effect ? effect->interpolateCustom(spec, left, right, amount) : std::string(amount < 1.0 ? left : right);
	});
	for (const LoweredParameter& parameter : core.lowered->parameters()) {
		ApiEvent event(EventId::ApiParameterAdd, parameter.spec.id);
		event.spec = &parameter.spec;
		core.factory->describeBus().post(event);
	}
}

void ManifestEffect::teardown()
{
	if (!core_->factory) {
		return;
	}
	PlainEvent unload(EventId::Unload);
	core_->factory->describeBus().post(unload);
	core_->factory->onUnload();
}

// ---- ManifestEffect: the commands -------------------------------------------------------------------------

Error ManifestEffect::sequenceCreated(Instance& instance) const
{
	const Core& core = *core_;
	Identity identity = core.identity;
	identity.instanceId = instance.id();
	ServiceContext context{*core.lowered, identity, unnamedHost(), *core.paths, nullptr, nullptr, {}, std::nullopt};
	Session session(*core.factory, core.licensing, core.strings, std::move(context), Phase::CreateInstance);
	session.post(EventId::FinishSetup);
	session.post(EventId::AddedToDocument);
	return Error::none();
}

void ManifestEffect::sequenceDestroyed(const Instance& instance) const
{
	const Core& core = *core_;
	Identity identity = core.identity;
	identity.instanceId = instance.id();
	ServiceContext context{*core.lowered, identity, unnamedHost(), *core.paths, nullptr, nullptr, {}, std::nullopt};
	// The instance ends whatever the author's code does, and the features still get their turn.
	try {
		Session session(*core.factory, core.licensing, core.strings, std::move(context), Phase::Destroy);
		session.post(EventId::DestroyInstance, true);
	} catch (const std::exception& failure) {
		systemLog().error(std::string("The effect failed while an instance ended: ") + failure.what());
	}
}

Error ManifestEffect::paramChanged(ParamChange& change) const
{
	const Core& core = *core_;
	const LoweredParameter* parameter = core.lowered->ownerOf(change.changed());
	std::string name = parameter == nullptr ? std::string() : parameter->spec.key;
	if (parameter == nullptr) {
		const std::vector<LoweredClip>& clips = core.lowered->clips();
		const auto clip = std::find_if(clips.begin(), clips.end(), [&](const LoweredClip& each) { return each.layer != kParameterIdRoot && each.layer == change.changed(); });
		if (clip == clips.end()) {
			// A menu or the data of a feature.
			return Error::none();
		}
		name = clip->spec.name;
	}
	Identity identity = core.identity;
	identity.instanceId = change.instance().id();
	const std::unique_ptr<NativeValues> values = valuesOf(change);
	ServiceContext context{*core.lowered, identity, change.profile(), *core.paths, values.get(), nullptr, {}, std::nullopt};
	Session session(*core.factory, core.licensing, core.strings, std::move(context), Phase::InstanceChanged);
	if (parameter != nullptr) {
		session.services().recordFontFamily(*parameter);
	}
	session.post(EventId::BeginInstanceChanged);
	const Error failed = session.changed(parameter, name);
	session.post(EventId::EndInstanceChanged);
	// What was stored before a failure belongs to values that were written before it.
	const Error flushed = session.post(EventId::Flush);
	const Error stored = session.services().commit();
	return failed ? failed : flushed ? flushed : stored;
}

Error ManifestEffect::updateParamsUI(ParamAppearance& params, const Instance& instance) const
{
	const Core& core = *core_;
	Identity identity = core.identity;
	identity.instanceId = instance.id();
	const std::unique_ptr<NativeValues> values = valuesOf(params);
	EventBus bus;
	AdobeServices services({*core.lowered, identity, params.profile(), *core.paths, values.get(), nullptr, {}, std::nullopt}, bus);
	services.setPhase(Phase::UpdateInterface);
	services.showAppearance(core.rules, core.strings == nullptr ? std::function<std::string(const std::string&)>{} : [table = core.strings](const std::string& text) { return table->localize(text); });
	return Error::none();
}

namespace {

/*! Works out a render: the snapshot, the output, and the inputs. */
class Planner {
public:
	Planner(PreRender& pre, Session& session, const LoweredManifest& lowered) : pre_(pre), session_(session), lowered_(lowered), info_(pre.info()) {}
	void run();

private:
	struct Answers {
		std::map<std::string, std::vector<FrameRange>> frames;
		std::map<std::string, RectD> regions;
		bool hasRegions{false};
	};
	void buildSnapshot();
	bool passThrough();
	RectD outputRegion();
	std::map<std::string, std::vector<FrameRange>> frames();
	std::map<std::string, RectD> regions(const RectD& wanted);
	RegionArgs args(const RectD& wanted);
	std::optional<RectD> clipRegion(std::string_view clip);
	void addInput(const LoweredClip& clip, Time time, const PixelRect& area);
	const LoweredClip* clip(std::string_view name) const;
	LayerExtent request(LayerRequest name, const LoweredClip& clip, const PixelRect& area, HostTime time);
	Effect& effect() { return session_.effect(); }

	PreRender& pre_;
	Session& session_;
	const LoweredManifest& lowered_;
	const aegrip::RenderInfo& info_;
	RenderPlan plan_;
	int next_{1};
	int probe_{kFirstProbe};
	std::map<std::string, LayerExtent, std::less<>> probed_;
};

const LoweredClip* Planner::clip(std::string_view name) const
{
	const std::vector<LoweredClip>& clips = lowered_.clips();
	if (name.empty()) {
		return clips.empty() ? nullptr : &clips.front();
	}
	const auto found = std::find_if(clips.begin(), clips.end(), [&](const LoweredClip& each) { return each.spec.name == name; });
	return found == clips.end() ? nullptr : &*found;
}

LayerExtent Planner::request(LayerRequest name, const LoweredClip& clip, const PixelRect& area, HostTime time)
{
	return clip.layer == kParameterIdRoot ? pre_.request(name, area, time) : pre_.request(name, LayerParam{clip.layer}, area, time);
}

std::optional<RectD> Planner::clipRegion(std::string_view name)
{
	const LoweredClip* asked = clip(name);
	if (asked == nullptr) {
		return std::nullopt;
	}
	auto found = probed_.find(asked->spec.name);
	if (found == probed_.end()) {
		found = probed_.emplace(asked->spec.name, request({probe_++}, *asked, {}, info_.time)).first;
	}
	return found->second.connected ? std::optional<RectD>(regionOf(found->second.largest, info_.downsample, info_.layerHeight)) : std::nullopt;
}

void Planner::buildSnapshot()
{
	AdobeServices& services = session_.services();
	ParameterService& params = services.parameters();
	const Time now = services.time().currentTime();
	RenderInfo info;
	info.time = now;
	info.frameRate = info_.frameRate.value();
	info.renderScale = info_.downsample;
	info.field = info_.field;
	info.draft = info_.draft;
	info.gpu = info_.gpu;
	info.renderWindow = pre_.requested().toRectI(info_.layerHeight);
	info.projectSize = services.time().projectSize();
	info.pixelAspect = info_.pixelAspect;
	info.effectDuration = info_.duration.frames(info_.frameRate);
	RenderSnapshotBuilder builder;
	builder.setInfo(info);
	for (const LoweredParameter& parameter : lowered_.parameters()) {
		const ParameterSpec& spec = parameter.spec;
		Value value;
		if (!spec.hasState() || parameter.type == ParamType::Layer) {
			continue;
		}
		throwIf(params.getCurrent(spec.id, value));
		if (const RGB* color = value.tryAs<RGB>(); color != nullptr && (spec.alphaParameter != kParameterIdNone || spec.alpha != 1.0)) {
			Value source;
			const bool bound = spec.alphaParameter != kParameterIdNone && params.getCurrent(spec.alphaParameter, source).ok();
			value = RGBA{color->r, color->g, color->b, bound ? source.toDouble(spec.alpha) : spec.alpha};
		}
		builder.set(spec.id, std::move(value));
	}
	throwIf(effect().onBuildSnapshot(builder, info));
	SnapshotEvent event(builder);
	throwIf(effect().bus().post(event));
	plan_.snapshot = builder.build();
	if (!plan_.snapshot.extras().empty()) {
		pre_.dependsOn([this](ByteWriter& writer) {
			for (const auto& [key, bytes] : plan_.snapshot.extras()) {
				writer.str(key);
				writer.bytes(bytes);
			}
		});
	}
}

RegionArgs Planner::args(const RectD& wanted)
{
	RegionArgs args;
	args.time = plan_.snapshot.info().time;
	args.renderScale = info_.downsample;
	args.regionOfInterest = wanted;
	args.project = {0, 0, info_.layerWidth / info_.downsample.x, info_.layerHeight / info_.downsample.y};
	args.clipRegion = [this](std::string_view name) { return clipRegion(name); };
	return args;
}

bool Planner::passThrough()
{
	const RegionArgs asked = args(regionOf(pre_.requested(), info_.downsample, info_.layerHeight));
	IdentityEvent event(asked.time, asked.renderScale);
	throwIf(effect().onIsIdentity(asked, plan_.snapshot, event.clip, event.sourceTime, event.identity));
	throwIf(effect().bus().post(event));
	const LoweredClip* source = event.identity ? clip(event.clip) : nullptr;
	if (source == nullptr) {
		return false;
	}
	addInput(*source, event.sourceTime, pre_.requested());
	const LayerExtent& extent = plan_.inputs.front().extent;
	pre_.setResult(extent.connected ? extent.available : PixelRect{}, extent.connected ? extent.largest : PixelRect{});
	plan_.identity = true;
	return true;
}

RectD Planner::outputRegion()
{
	const RegionArgs asked = args(regionOf(pre_.requested(), info_.downsample, info_.layerHeight));
	RegionEvent event(EventId::RegionOfDefinition, asked.time, asked.renderScale);
	event.regionOfInterest = asked.regionOfInterest;
	throwIf(effect().onRegionOfDefinition(asked, plan_.snapshot, event.regionOfDefinition, event.handled));
	throwIf(effect().bus().post(event));
	const RectD region = event.handled ? event.regionOfDefinition : clipRegion({}).value_or(asked.project);
	return lowered_.manifest().capabilities.noSpatialAwareness ? region.intersect(asked.project) : region;
}

std::map<std::string, std::vector<FrameRange>> Planner::frames()
{
	FramesEvent event(plan_.snapshot.info().time);
	throwIf(effect().onFramesNeeded(event.time, plan_.snapshot, event.frames, event.handled));
	throwIf(effect().bus().post(event));
	return event.handled ? std::move(event.frames) : std::map<std::string, std::vector<FrameRange>>{};
}

std::map<std::string, RectD> Planner::regions(const RectD& wanted)
{
	const RegionArgs asked = args(wanted);
	RegionEvent event(EventId::RegionsOfInterest, asked.time, asked.renderScale);
	event.regionOfInterest = wanted;
	throwIf(effect().onRegionsOfInterest(asked, plan_.snapshot, event.regions, event.handled));
	throwIf(effect().bus().post(event));
	return event.handled ? std::move(event.regions) : std::map<std::string, RectD>{};
}

void Planner::addInput(const LoweredClip& clip, Time time, const PixelRect& area)
{
	const bool taken = std::any_of(plan_.inputs.begin(), plan_.inputs.end(), [&](const RenderPlan::Input& each) { return each.clip == clip.spec.name && each.time == time; });
	if (taken) {
		return;
	}
	const LayerRequest name{next_++};
	plan_.inputs.push_back({clip.spec.name, time, name, request(name, clip, area, session_.services().hostTime(time))});
}

void Planner::run()
{
	buildSnapshot();
	if (!passThrough()) {
		const PixelRect largest = pixelsOf(outputRegion(), info_.downsample, info_.layerHeight);
		const PixelRect result = pre_.requested().intersect(largest);
		pre_.setResult(result, largest);
		if (!result.empty()) {
			const RectD wanted = regionOf(result, info_.downsample, info_.layerHeight);
			const auto areas = regions(wanted);
			const auto times = frames();
			for (const LoweredClip& each : lowered_.clips()) {
				const auto area = areas.find(each.spec.name);
				const PixelRect pixels = pixelsOf(area == areas.end() ? wanted : area->second, info_.downsample, info_.layerHeight);
				const auto named = times.find(each.spec.name);
				if (named == times.end()) {
					addInput(each, plan_.snapshot.info().time, pixels);
					continue;
				}
				for (const FrameRange& range : named->second) {
					if (!(range.last - range.first < kMostFrames)) {
						throwIf(Error::make(ErrorCode::Value, "A render reads too many frames").with("clip", each.spec.name));
					}
					for (Time time = range.first; time <= range.last; time += 1) {
						addInput(each, time, pixels);
					}
				}
			}
		}
	}
	pre_.keep(std::move(plan_));
}

}  // namespace

Error ManifestEffect::preRender(PreRender& pre) const
{
	const Core& core = *core_;
	const std::unique_ptr<NativeValues> values = valuesOf(pre);
	Session session(*core.factory, core.licensing, core.strings, core.context(pre.profile(), values.get()), Phase::BuildSnapshot);
	Planner(pre, session, *core.lowered).run();
	return Error::none();
}

Error ManifestEffect::render(const aegrip::RenderFrame& frame) const
{
	const Core& core = *core_;
	const RenderPlan& plan = frame.kept<RenderPlan>();
	const aegrip::RenderInfo& info = frame.info();
	const KernelImage output = frame.output().forKernel(info.layerHeight, info);
	const RectI window = frame.area().toRectI(info.layerHeight);
	const AlphaPass pass{false, &frame.threading(), [&frame] { return frame.aborted(); }};
	if (plan.identity) {
		const LayerRequest source = plan.inputs.front().request;
		return frame.isGpu() ? copyFrame(frame.kernelImage(source), output, window, pass) : frame.copy(source);
	}

	const RenderSnapshot snapshot = RenderSnapshotBuilder(plan.snapshot).setLicense(Licensing::statusOf(frame.snapshot())).build();
	ServiceContext services = core.context(frame.profile(), nullptr);
	services.threading = &frame.threading();
	services.aborted = pass.abort;
	services.moment = Moment{info.time, info.frameRate, info.duration, {{static_cast<double>(info.layerWidth), static_cast<double>(info.layerHeight)}, info.downsample}, info.pixelAspect};
	Session session(*core.factory, core.licensing, core.strings, std::move(services), Phase::Render);
	RenderContext context(snapshot, frame, session.services());
	context.renderWindow = window;
	for (const RenderPlan::Input& input : plan.inputs) {
		InputImage image{input.clip, input.time, {}};
		if (Error error = premultipliedImage(frame.kernelImage(input.request), pass, image.image)) {
			return error;
		}
		ImageDesc& desc = image.image.isGpu() ? image.image.gpu.desc : image.image.cpu.desc;
		desc.regionOfDefinition = input.extent.largest.toRectI(info.layerHeight);
		context.inputs.push_back(std::move(image));
	}
	if (Error error = makePremultipliedImage(output, window, context.target)) {
		return error;
	}
	(context.target.isGpu() ? context.target.gpu.desc : context.target.cpu.desc).regionOfDefinition = frame.snapshot().largestResult().toRectI(info.layerHeight);
	if (Error error = session.effect().render(context)) {
		return error;
	}
	session.post(EventId::Render);
	return writePremultiplied(context.target, output, window, pass);
}

AEGRIP_FXGRIP_NAMESPACE_END
