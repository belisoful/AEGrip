// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/Effect.hpp>

#include "AdobeServices.hpp"
#include "Controls.hpp"
#include "Lowering.hpp"
#include "Views.hpp"

#include <aegrip/adapters/fxgrip/ChannelPreset.hpp>
#include <aegrip/adapters/fxgrip/ObjectTrackerAnalysis.hpp>
#include <aegrip/adapters/fxgrip/Regression.hpp>
#include <aegrip/adapters/fxgrip/SceneParameters.hpp>
#include <aegrip/adapters/fxgrip/Telemetry.hpp>
#include <aegrip/ae/features/About.hpp>
#include <aegrip/ae/features/Channel.hpp>
#include <aegrip/ae/features/CompositionScene.hpp>
#include <aegrip/ae/features/Debug.hpp>
#include <aegrip/ae/features/EffectWindow.hpp>
#include <aegrip/ae/features/InstanceTracker.hpp>
#include <aegrip/ae/features/Localization.hpp>
#include <aegrip/ae/features/SimulationBake.hpp>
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
/*! Adobe counts time in 32 bits. */
constexpr double kLastFrame = 2147483648.0;
/*! The requests that ask for a layer's extent and no pixels count from here. */
constexpr int kFirstProbe = 100000;

void throwIf(const Error& error)
{
	if (error) {
		throw AEGripException(error);
	}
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
	std::shared_ptr<const FrameData> analysis;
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
	return type == ParameterType::PushButton || type == ParameterType::Analyzer || type == ParameterType::Help || isView(type);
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

const InputImage* RenderContext::source() const noexcept
{
	if (inputs.empty()) {
		return nullptr;
	}
	const InputImage* now = input(inputs.front().clip);
	return now == nullptr ? &inputs.front() : now;
}

FramePass RenderContext::pass() const
{
	return {renderWindow, &services.threading(), [this] { return abortRequested(); }};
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

ObjectSet& Effect::kept()
{
	if (!kept_) {
		throw AEGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to an applied effect"));
	}
	return *kept_;
}

InstanceWindow& Effect::window()
{
	if (!window_) {
		if (!makeWindow_) {
			throw AEGripException(Error::make(ErrorCode::BadHandle, "The effect is not attached to an applied effect"));
		}
		window_ = makeWindow_();
	}
	return *window_;
}

Result<std::vector<Time>> Effect::effectStarts()
{
	return effectStarts_ ? effectStarts_() : Result<std::vector<Time>>(Error::make(ErrorCode::BadHandle, "The effect is not attached to a host"));
}

std::shared_ptr<LiveImagePublisher> Effect::liveImage(std::string_view key)
{
	ParameterService& params = services().parameters();
	const ParameterSpec* spec = params.spec(params.idForKey(key));
	if (!kept_ || spec == nullptr || spec->type != ParameterType::LiveImage) {
		return nullptr;
	}
	return kept_->of<LiveImages>([] { return std::make_shared<LiveImages>(); })->of(*spec);
}

Error Effect::publishPreset(std::string_view name, bool keyframes, ChannelMessage* out)
{
	if (channel_ == nullptr) {
		return Error::make(ErrorCode::Unsupported, "The manifest declares no channel");
	}
	PresetCaptureOptions options;
	options.keyframes = keyframes;
	const Preset preset = presets().capture(name, "", options);
	return channel_->publish(services().identity().instanceId, preset.toPlist(), name, out);
}

namespace {

/*! Runs the manifest's object trackers and the effect's hook over each frame. */
class EffectPass final : public AnalysisPass {
public:
	explicit EffectPass(Effect& effect) : effect_(effect), trackers_(effect.services().parameters()) {}
	void began(Time first) override { trackers_.begin(first); }
	Error analyze(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store) override
	{
		const RectI& layer = frame.desc.regionOfDefinition;
		trackers_.analyze(frame, frameIndex, {static_cast<double>(layer.x1), static_cast<double>(layer.y1), static_cast<double>(layer.x2), static_cast<double>(layer.y2)});
		return effect_.onAnalyzeFrame(frame, time, frameIndex, record, store);
	}
	Error finish(FrameData& records) { return trackers_.end(records); }

private:
	Effect& effect_;
	ObjectTrackerAnalysis trackers_;
};

}  // namespace

std::shared_ptr<const FrameData> Effect::analysis()
{
	if (analysis_ == nullptr && analysisFrames_ != nullptr) {
		Bytes stored;
		if (services().persistence().load(analysisFrames_->key(), stored).ok()) {
			analysis_ = analysisFrames_->read(stored);
		}
	}
	return analysis_;
}

std::optional<Bytes> Effect::analysisRecordAt(Time time)
{
	const std::shared_ptr<const FrameData> records = analysis();
	return records == nullptr ? std::nullopt : records->latestAtOrBefore(static_cast<long>(std::floor(time + 1e-9)));
}

AnalysisResult Effect::runAnalysis(const AnalysisRequest& request)
{
	AnalysisResult result;
	if (analysisFrames_ == nullptr || !analysisInput_) {
		result.error = Error::make(ErrorCode::Unsupported, "The effect has no analysis store. Declare an Analyzer or set the property analysis");
		return result;
	}
	const Result<AnalysisInput> input = analysisInput_();
	if (!input) {
		result.error = input.error();
		return result;
	}
	const std::shared_ptr<const FrameData> before = request.clearFirst ? nullptr : analysis();
	FrameData data = before == nullptr ? analysisFrames_->make() : analysisFrames_->copy(*before);
	if (const double rate = services().time().frameRate(); rate > 0) {
		data.frameDuration = 1 / rate;
	}
	EffectPass pass(*this);
	result = aegrip::runAnalysis(input.value(), request, pass, data);
	if (result.error) {
		return result;
	}
	result.error = pass.finish(data);
	if (Error error = services().persistence().store(analysisFrames_->key(), StoredFrames::encode(data)); error && !result.error) {
		result.error = std::move(error);
	}
	analysis_ = std::make_shared<const FrameData>(std::move(data));
	return result;
}

Error Effect::setKeyframeValues(std::string_view key, const std::vector<double>& values, const std::vector<double>& fractions)
{
	const auto invalid = [&](const char* reason) { return Error::make(ErrorCode::InvalidParameter, reason).with("parameter", std::string(key)); };
	ParameterService& params = services().parameters();
	const ParameterId id = params.idForKey(key);
	const ParameterSpec* spec = params.spec(id);
	const bool isInteger = spec != nullptr && spec->type == ParameterType::Int;
	const bool isNumber = spec != nullptr && (isInteger || spec->type == ParameterType::Float || spec->type == ParameterType::Percent || spec->type == ParameterType::Angle);
	if (!isNumber || spec->hostFlags.has(HostFlag::NotAnimatable)) {
		return invalid("The parameter takes no keyframe values");
	}
	if (values.empty() || !std::all_of(values.begin(), values.end(), [](double value) { return std::isfinite(value); })) {
		return invalid("The keyframes need finite values");
	}
	if (!fractions.empty() && fractions.size() != values.size()) {
		return invalid("Each value needs a place");
	}
	const auto [first, last] = services().time().timeBounds();
	if (values.size() > 1 && !(last > first)) {
		return invalid("The effect has no duration to place keyframes in");
	}
	std::vector<std::pair<Time, Value>> keys;
	double previous = -1;
	for (std::size_t i = 0; i < values.size(); ++i) {
		const double even = values.size() > 1 ? static_cast<double>(i) / static_cast<double>(values.size() - 1) : 0.0;
		const double place = fractions.empty() ? even : fractions[i];
		if (!(place >= 0 && place <= 1 && place > previous)) {
			return invalid("The places of the keyframes must increase from 0 through 1");
		}
		previous = place;
		const Value value = isInteger ? Value(static_cast<int>(std::lround(std::clamp(values[i], -2147483648.0, 2147483647.0)))) : Value(values[i]);
		keys.emplace_back(first + (last - first) * place, value);
	}
	return params.replaceKeyframes(id, keys);
}

Error Effect::removeKeyframes(std::string_view key)
{
	ParameterService& params = services().parameters();
	const ParameterId id = params.idForKey(key);
	return id == kParameterIdNone ? Error::make(ErrorCode::NotFound, "No such parameter").with("parameter", std::string(key)) : params.deleteAllKeyframes(id);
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

Error Effect::onAnalyzeFrame(const ImageView&, Time, long, Bytes&, bool&)
{
	return Error::none();
}

Error Effect::onParameterClicked(ParameterId)
{
	return Error::none();
}

std::unique_ptr<OverlayControl> Effect::createOverlay(OverlayParameters&)
{
	return nullptr;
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

CustomView Effect::createCustomView(ParameterId, const CustomValue&)
{
	return {};
}

std::string Effect::interpolateCustom(const ParameterSpec&, std::string_view left, std::string_view right, double amount) const
{
	return interpolateCustomText(left, right, amount);
}

// ---- The core and a command's session -------------------------------------------------------------------

class Session;

/*! What every object of an effect gets. */
struct SharedParts {
	std::unique_ptr<EffectFactory> factory;
	const Licensing* licensing{nullptr};
	const StringTable* strings{nullptr};
	const InstanceObjects* objects{nullptr};
	const EffectWindow* windows{nullptr};
	const Channel* channel{nullptr};
	/*! Null without the property `physicsBake`. */
	const PhysicsBake* bakes{nullptr};
	/*! Null for an effect without an analysis. */
	std::unique_ptr<StoredFrames> analysis;
	std::shared_ptr<TelemetryLatch> telemetry{std::make_shared<TelemetryLatch>()};
};

/*! What the process keeps for an effect. Constant after `declareParams`. */
struct ManifestEffect::Core : SharedParts {
	std::filesystem::path plugin;
	std::shared_ptr<SystemPaths> paths;
	std::unique_ptr<LoweredManifest> lowered;
	Identity identity;
	ChannelOptions channelOptions;
	std::vector<PanelRule> rules;

	const EffectManifest& manifest() const { return lowered->manifest(); }
	EffectManifest prepared();
	void addFeatures(EffectDescriptor& descriptor);
	std::vector<SchemaMoves> moves() const;
	void parseRules();
	/*! The effect's identity with an applied effect's own identifier. */
	Identity identityOf(const std::string& instanceId) const
	{
		Identity out = identity;
		out.instanceId = instanceId;
		return out;
	}
	ServiceContext context(const Identity& who, const HostProfile& profile, NativeValues* values) const { return {*lowered, who, profile, *paths, values, nullptr, {}, std::nullopt}; }
	void receive(Session& session, ParamChange& change) const;
	/*! Runs the author's hooks for parameters that got a value, then stores what the hooks left.
	    `after` runs between the two. */
	using Changes = std::vector<std::pair<const LoweredParameter*, std::string>>;
	Error follow(const Identity& who, NativeValues& values, const Changes& changes, const std::function<void(Session&)>& after) const;
	/*! `follow` for a gesture in a row or over the layer. */
	Error gestureEnded(UiParameters& params, const std::set<ParameterId>& changed) const;
};

/*! An author's object for one command. */
class Session {
public:
	Session(const SharedParts& parts, ServiceContext context, Phase phase);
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
	/*! Gives a render the records its pre-render found. */
	void setAnalysis(std::shared_ptr<const FrameData> records) { effect_->analysis_ = std::move(records); }

private:
	void loadExtensions(Phase phase);
	Error clicked(const ParameterSpec& spec, const ChangeEvent& change);
	std::unique_ptr<Effect> effect_;
	std::shared_ptr<TelemetryLatch> latch_;
	AdobeServices* services_{nullptr};
};

Session::Session(const SharedParts& parts, ServiceContext context, Phase phase) : effect_(parts.factory->create()), latch_(parts.telemetry)
{
	if (!effect_) {
		throw AEGripException(Error::make(ErrorCode::Failed, "The effect's factory made no object"));
	}
	Effect& effect = *effect_;
	effect.manifest_ = &context.lowered.manifest();
	effect.licensing_ = parts.licensing;
	effect.strings_ = parts.strings;
	// The blending of keyframes and the values of an old project belong to no applied effect.
	if (const std::string& id = context.identity.instanceId; !id.empty()) {
		effect.kept_ = parts.objects->all(id);
		effect.makeWindow_ = [windows = parts.windows, id] { return windows->of(id); };
		effect.channel_ = parts.channel;
		effect.bake_ = parts.bakes == nullptr ? nullptr : parts.bakes->bake(id);
	}
	auto services = std::make_unique<AdobeServices>(std::move(context), *effect.bus_);
	services_ = services.get();
	effect.analysisFrames_ = parts.analysis.get();
	effect.analysisInput_ = [services = services_] { return services->analysisInput(); };
	effect.effectStarts_ = [services = services_] { return services->effectStarts(); };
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
			auto telemetry = std::make_unique<TelemetryExtension>(measurementId);
			telemetry->shareLatch(latch_, services_->identity().instanceId);
			effect.extensions_->load(std::move(telemetry));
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
	if (!action && isView(spec.type)) {
		return presentView(spec, effect_->window(), effect_->liveImage(spec.key));
	}
	if (!action && spec.type == ParameterType::Analyzer) {
		return effect_->runAnalysis().error;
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
	objects = &descriptor.add<InstanceObjects>();
	windows = &descriptor.add<EffectWindow>();
	if (m.property("channel", false)) {
		channelOptions = ChannelOptions::fromManifest(m);
		const EffectIdentity& who = m.identity;
		const ChannelIdentity self{who.uuid, who.pluginId, who.name, m.version.toString()};
		const std::filesystem::path folder = paths->channelDirectory();
		channel = &descriptor.add<Channel>(self, !folder.is_absolute() ? nullptr : std::make_shared<const ChannelMailbox>(folder), channelOptions.settings);
	}
	if (m.property("physicsBake", false)) {
		bakes = &descriptor.add<PhysicsBake>(paths);
	}
	if (m.property("trackInstances", false)) {
		descriptor.add<InstanceTracker>();
	}
	descriptor.add<Versioning>(StoredVersion{m.schemaVersion, m.version}, moves(), [this](const StoredVersion& from, const StoredVersion& to, MigrationValues& values) {
		const std::unique_ptr<NativeValues> native = valuesOf(values);
		Session session(*this, context(identity, values.profile(), native.get()), Phase::None);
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

/*! Applies the presets a companion sent. They join the user's change in one step of the undo history. */
void ManifestEffect::Core::receive(Session& session, ParamChange& change) const
{
	if (channel == nullptr) {
		return;
	}
	if (channelOptions.applyOnReceive) {
		PresetApplyOptions options;
		options.ignoreKeyframes = !channelOptions.keyframes;
		channel->receive(change, [&](const ChannelMessage& message, ParamChange&) {
			Preset preset;
			if (Error error = channelPreset(message, preset)) {
				return error;
			}
			return session.effect().presets().apply(preset, options);
		});
	}
	const LoweredParameter* shown = channelOptions.statusKey.empty() ? nullptr : lowered->find(channelOptions.statusKey);
	if (shown == nullptr || (shown->spec.type != ParameterType::Status && shown->spec.type != ParameterType::String)) {
		return;
	}
	ParameterService& params = session.effect().services().parameters();
	const std::string text = channel->statusText();
	Value current;
	if (params.getCurrent(shown->spec.id, current).ok() && current == Value(text)) {
		return;
	}
	if (Error error = params.setCurrent(shown->spec.id, Value(text))) {
		systemLog().warning("The channel's status was not written: " + error.describe());
	}
}

ManifestEffect::ManifestEffect(std::unique_ptr<EffectFactory> factory) : core_(std::make_unique<Core>())
{
	core_->factory = std::move(factory);
}

ManifestEffect::~ManifestEffect() = default;

const EffectManifest& ManifestEffect::declaredManifest() const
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
	core.plugin = resourceBundleOf(pluginFileOf(&kFirstProbe));
	core.paths = std::make_shared<SystemPaths>(manifest.identity.pluginId);
	core.identity = {manifest.identity.pluginId, manifest.identity.uuid, manifest.version, {}, core.plugin};
	const std::vector<ParameterSpec> all = manifest.flattenedParameters();
	const bool hasPresets = std::any_of(all.begin(), all.end(), [](const ParameterSpec& spec) { return spec.type == ParameterType::Presets; });
	core.lowered = std::make_unique<LoweredManifest>(std::move(manifest), core.plugin, hasPresets ? core.paths->userSupportDirectory() : std::filesystem::path());
	const bool analyzes = std::any_of(all.begin(), all.end(), [](const ParameterSpec& spec) { return spec.type == ParameterType::Analyzer || spec.type == ParameterType::ObjectTracker; });
	if (analyzes || core.manifest().property("analysis", false)) {
		core.analysis = std::make_unique<StoredFrames>(std::string(Analysis::kStateKey), core.paths, "analysis");
	}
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
	const Identity identity = core.identityOf(instance.id());
	ServiceContext context = core.context(identity, unnamedHost(), nullptr);
	Session session(core, std::move(context), Phase::CreateInstance);
	session.post(EventId::FinishSetup);
	session.post(EventId::AddedToDocument);
	return Error::none();
}

void ManifestEffect::sequenceDestroyed(const Instance& instance) const
{
	const Core& core = *core_;
	const Identity identity = core.identityOf(instance.id());
	ServiceContext context = core.context(identity, unnamedHost(), nullptr);
	// The instance ends whatever the author's code does, and the features still get their turn.
	try {
		Session session(core, std::move(context), Phase::Destroy);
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
	const std::unique_ptr<NativeValues> values = valuesOf(change);
	return core.follow(core.identityOf(change.instance().id()), *values, {{parameter, name}}, [&](Session& session) { core.receive(session, change); });
}

Error ManifestEffect::Core::follow(const Identity& who, NativeValues& values, const Changes& changes, const std::function<void(Session&)>& after) const
{
	Session session(*this, context(who, values.profile(), &values), Phase::InstanceChanged);
	session.post(EventId::BeginInstanceChanged);
	Error failed;
	for (const auto& [parameter, name] : changes) {
		if (parameter != nullptr) {
			session.services().recordFontFamily(*parameter);
		}
		if (!failed) {
			failed = session.changed(parameter, name);
		}
	}
	if (!failed && after) {
		after(session);
	}
	session.post(EventId::EndInstanceChanged);
	// What was stored before a failure belongs to values that were written before it.
	const Error flushed = session.post(EventId::Flush);
	const Error stored = session.services().commit();
	return failed ? failed : flushed ? flushed : stored;
}

Error ManifestEffect::Core::gestureEnded(UiParameters& params, const std::set<ParameterId>& changed) const
{
	Changes changes;
	for (const ParameterId id : changed) {
		if (const LoweredParameter* parameter = lowered->ownerOf(id)) {
			changes.emplace_back(parameter, parameter->spec.key);
		}
	}
	const std::unique_ptr<NativeValues> values = valuesOf(params);
	return follow(identityOf(params.editInstance().id()), *values, changes, {});
}

std::unique_ptr<EffectControl> ManifestEffect::createControl(ParameterId id, UiParameters& params) const
{
	const LoweredParameter* parameter = core_->lowered->find(id);
	const auto custom = [&](ParameterId of, const CustomValue& value) {
		const Identity identity = core_->identityOf(params.instance().id());
		const std::unique_ptr<NativeValues> native = valuesOf(params);
		Session session(*core_, core_->context(identity, params.profile(), native.get()), Phase::UpdateInterface);
		return session.effect().createCustomView(of, value);
	};
	return parameter == nullptr ? nullptr : makeRow(params, parameter->spec, custom, [core = core_.get()](UiParameters& at, const std::set<ParameterId>& changed) { return core->gestureEnded(at, changed); });
}

std::unique_ptr<EffectControl> ManifestEffect::createOverlay(UiParameters& params) const
{
	const Core& core = *core_;
	const OverlayMaker maker = [&](OverlayParameters& values) {
		const Identity identity = core.identityOf(params.instance().id());
		const std::unique_ptr<NativeValues> native = valuesOf(params);
		Session session(core, core.context(identity, params.profile(), native.get()), Phase::UpdateInterface);
		return session.effect().createOverlay(values);
	};
	return makeOverlay(params, *core.lowered, maker, [&core](UiParameters& at, const std::set<ParameterId>& changed) { return core.gestureEnded(at, changed); });
}

Error ManifestEffect::updateParamsUI(ParamAppearance& params, const Instance& instance) const
{
	const Core& core = *core_;
	const Identity identity = core.identityOf(instance.id());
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
	void followTrackers(RenderSnapshotBuilder& builder, Time now);
	void addScene(RenderSnapshotBuilder& builder, Time now);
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
	plan_.analysis = effect().analysis();
	followTrackers(builder, now);
	if (lowered_.manifest().property("scene", false)) {
		addScene(builder, now);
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

void Planner::followTrackers(RenderSnapshotBuilder& builder, Time now)
{
	ParameterService& params = session_.services().parameters();
	const auto current = [&params](ParameterId id) {
		Value value;
		throwIf(params.getCurrent(id, value));
		return value;
	};
	const RectD layer{0, 0, info_.layerWidth / info_.downsample.x, info_.layerHeight / info_.downsample.y};
	for (const LoweredParameter& parameter : lowered_.parameters()) {
		if (parameter.spec.type != ParameterType::ObjectTracker) {
			continue;
		}
		const Value text = current(parameter.spec.id);
		ObjectTrackerData data;
		if (!text.is<std::string>() || !ObjectTrackerData::fromText(text.as<std::string>(), data).ok()) {
			continue;
		}
		const auto linked = [this](ParameterId id) { return lowered_.find(id) != nullptr; };
		followTracker(parameter.spec.id, data, static_cast<long>(std::floor(now + 1e-9)), layer, plan_.analysis.get(), [&](ParameterId id) { return linked(id) ? current(id) : Value(); }, [&](ParameterId id, Value value) {
			if (linked(id)) {
				builder.set(id, std::move(value));
			}
		});
	}
}

void Planner::addScene(RenderSnapshotBuilder& builder, Time now)
{
	ParameterService& params = session_.services().parameters();
	SceneSnapshot scene;
	throwIf(captureScene(params, now, info_.frameRate.value(), scene));
	Value follows(false);
	const ParameterId toggle = params.idForKey(kSceneCompositionKey);
	if (toggle != kParameterIdNone) {
		throwIf(params.getCurrent(toggle, follows));
	}
	if (follows.toBool(false)) {
		useComposition(pre_, scene);
	}
	builder.setExtra(std::string(kSceneSnapshotKey), scene.encode());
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
			const bool tiles = lowered_.manifest().capabilities.supportsTiles;
			const RectD wanted = regionOf(result, info_.downsample, info_.layerHeight);
			const auto areas = regions(wanted);
			const auto times = frames();
			for (const LoweredClip& each : lowered_.clips()) {
				const auto area = areas.find(each.spec.name);
				const RectD standard = tiles ? wanted : clipRegion(each.spec.name).value_or(wanted);
				const PixelRect pixels = pixelsOf(area == areas.end() ? standard : area->second, info_.downsample, info_.layerHeight);
				const auto named = times.find(each.spec.name);
				if (named == times.end()) {
					addInput(each, plan_.snapshot.info().time, pixels);
					continue;
				}
				for (const FrameRange& range : named->second) {
					if (!(range.last - range.first < kMostFrames && std::abs(range.first) < kLastFrame)) {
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
	const Identity identity = core.identityOf(pre.snapshot().instanceId());
	Session session(core, core.context(identity, pre.profile(), values.get()), Phase::BuildSnapshot);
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
	const Identity identity = core.identityOf(frame.snapshot().instanceId());
	ServiceContext services = core.context(identity, frame.profile(), nullptr);
	services.threading = &frame.threading();
	services.aborted = pass.abort;
	services.moment = Moment{info.time, info.frameRate, info.duration, {{static_cast<double>(info.layerWidth), static_cast<double>(info.layerHeight)}, info.downsample}, info.pixelAspect};
	Session session(core, std::move(services), Phase::Render);
	session.setAnalysis(plan.analysis);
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
