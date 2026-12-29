// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "AdobeServices.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! The framework's own entries of the keyed data start with this. */
constexpr std::string_view kFrameworkPrefix = "aegrip.";

Error unsupported(std::string_view what)
{
	return Error::make(ErrorCode::Unsupported, "Adobe's hosts do not let an effect change " + std::string(what));
}

}  // namespace

Bytes AppearanceChanges::encode() const
{
	Bytes bytes;
	ByteWriter writer(bytes);
	writer.u16(1);
	writer.u32(static_cast<std::uint32_t>(changes.size()));
	for (const auto& [id, change] : changes) {
		writer.u32(id);
		writer.u8(static_cast<std::uint8_t>((change.flags ? 1 : 0) | (change.label ? 2 : 0)));
		writer.u32(change.flags ? change.flags->bits() : 0);
		writer.str(change.label.value_or(std::string()));
	}
	return bytes;
}

AppearanceChanges AppearanceChanges::decode(const Bytes* bytes)
{
	AppearanceChanges out;
	if (bytes == nullptr) {
		return out;
	}
	ByteReader reader(*bytes);
	std::uint16_t version = 0;
	std::uint32_t count = 0;
	if (!reader.u16(version) || version != 1 || !reader.u32(count)) {
		return out;
	}
	for (std::uint32_t i = 0; i < count; ++i) {
		std::uint32_t id = 0;
		std::uint8_t parts = 0;
		std::uint32_t flags = 0;
		std::string label;
		if (!reader.u32(id) || !reader.u8(parts) || !reader.u32(flags) || !reader.str(label)) {
			return {};
		}
		Change& change = out.changes[id];
		if ((parts & 1) != 0) {
			change.flags = HostFlags(flags);
		}
		if ((parts & 2) != 0) {
			change.label = std::move(label);
		}
	}
	return out;
}

AdobeServices::AdobeServices(ServiceContext context, EventBus& bus) : context_(std::move(context)), bus_(bus)
{
	EditScope::setHooks(*this, {[this](std::string_view) { return canWrite() ? Error::none() : wrongPhase("An edit opens"); }, [] { return Error::none(); }, [this] {
		                            PlainEvent flush(EventId::Flush);
		                            bus_.post(flush);
	                            }});
}

AdobeServices::~AdobeServices()
{
	EditScope::setHooks(*this, {});
}

ThreadingService& AdobeServices::threading()
{
	return context_.threading == nullptr ? static_cast<ThreadingService&>(*this) : *context_.threading;
}

Error AdobeServices::wrongPhase(std::string why) const
{
	return Error::make(ErrorCode::WrongPhase, std::move(why) + " only while the host reports a change").with("phase", std::string(toString(phase_)));
}

Moment AdobeServices::moment() const
{
	if (context_.values != nullptr) {
		return context_.values->moment();
	}
	return context_.moment.value_or(Moment{});
}

HostTime AdobeServices::hostTime(Time frames) const
{
	return adapters::hostTime(frames, moment());
}

const LoweredParameter* AdobeServices::known(ParameterId id, Error& problem) const
{
	const LoweredParameter* parameter = context_.lowered.find(id);
	if (parameter == nullptr) {
		problem = Error::make(ErrorCode::NotFound, "The effect has no such parameter").with("parameter", std::to_string(id));
	} else if (context_.values == nullptr) {
		problem = Error::make(ErrorCode::WrongPhase, "The host gives no parameters here").with("phase", std::string(toString(phase_)));
	}
	return problem ? nullptr : parameter;
}

Error AdobeServices::readNative(const LoweredParameter& parameter, std::optional<HostTime> time, Value& out)
{
	const auto read = [&](ParameterId id) { return time ? context_.values->readAt(id, *time) : context_.values->read(id); };
	try {
		NativeValue native{read(parameter.spec.id), std::nullopt};
		// A host that keeps no written value (Q-PPRO-001) never gets a picked family's name. The menu's row names it.
		const bool isLost = parameter.spec.type == ParameterType::FontMenu && !context_.profile.supports(Capability::ParameterWrites);
		if (parameter.companion != kParameterIdNone && parameter.type != ParamType::TopicStart && !isLost) {
			native.companion = read(parameter.companion);
		}
		out = context_.lowered.fromNative(parameter, native, moment().space);
	} catch (const AEGripException& failure) {
		return failure.error();
	}
	return Error::none();
}

Error AdobeServices::get(ParameterId id, Time time, Value& out)
{
	Error problem;
	const LoweredParameter* parameter = known(id, problem);
	if (parameter == nullptr) {
		return problem;
	}
	const Moment at = moment();
	const bool now = time == at.now.frames(at.rate);
	if (Error error = readNative(*parameter, now ? std::nullopt : std::optional<HostTime>(hostTime(time)), out)) {
		return error;
	}
	ApiEvent event(EventId::ApiGetValue, id);
	event.time = time;
	event.value = out;
	if (Error error = bus_.post(event)) {
		return error;
	}
	out = event.value;
	return Error::none();
}

Error AdobeServices::getCurrent(ParameterId id, Value& out)
{
	return get(id, currentTime(), out);
}

namespace {

/*! Adobe's parameters whose keyframes a parameter of the manifest shows: itself, and the alpha of a color. */
std::vector<ParameterId> partsOf(const LoweredParameter& parameter)
{
	return parameter.spec.type == ParameterType::RGBA && parameter.companion != kParameterIdNone ? std::vector<ParameterId>{parameter.spec.id, parameter.companion} : std::vector<ParameterId>{parameter.spec.id};
}

}  // namespace

Error AdobeServices::set(ParameterId id, Time time, const Value& value)
{
	Error problem;
	const LoweredParameter* parameter = known(id, problem);
	if (parameter == nullptr) {
		return problem;
	}
	if (time != currentTime()) {
		for (const ParameterId part : partsOf(*parameter)) {
			const Result<std::vector<HostTime>> keys = context_.values->keyTimes(part);
			if (!keys) {
				return keys.error();
			}
			if (!keys.value().empty()) {
				return writeKeyframes(id, {{time, value}}, false);
			}
		}
	}
	return setCurrent(id, value);
}

Error AdobeServices::writeKeyframes(ParameterId id, const std::vector<std::pair<Time, Value>>& keys, bool replaces)
{
	Error problem;
	const LoweredParameter* parameter = known(id, problem);
	if (parameter == nullptr) {
		return problem;
	}
	if (!canWrite()) {
		return wrongPhase("A keyframe changes");
	}
	ParamKeyEdit edit{replaces, {}, {}};
	std::vector<ApiEvent> posted;
	for (const auto& [time, value] : keys) {
		ApiEvent pre(EventId::ApiSetValuePre, id);
		pre.time = time;
		pre.value = value;
		if (Error error = bus_.post(pre)) {
			return error;
		}
		if (pre.result) {
			continue;
		}
		Result<NativeValue> native = context_.lowered.toNative(*parameter, pre.value, moment().space);
		if (!native) {
			return native.error();
		}
		if (native.value().companion) {
			return unsupported("a keyframe of a value that two of Adobe's parameters hold");
		}
		edit.written.push_back({hostTime(time), std::move(native.value().main)});
		ApiEvent post(EventId::ApiSetValue, id);
		post.time = time;
		post.value = pre.value;
		posted.push_back(std::move(post));
	}
	if (!replaces && edit.written.empty()) {
		return Error::none();
	}
	const bool removesOnly = edit.written.empty();
	try {
		if (Error error = context_.values->editKeys(id, std::move(edit))) {
			return error;
		}
		for (const ParameterId part : partsOf(*parameter)) {
			if (removesOnly && part != id) {
				if (Error error = context_.values->editKeys(part, {true, {}, {}})) {
					return error;
				}
			}
		}
	} catch (const AEGripException& failure) {
		return failure.error();
	}
	for (ApiEvent& post : posted) {
		if (Error error = bus_.post(post)) {
			return error;
		}
	}
	return Error::none();
}

Error AdobeServices::setCurrent(ParameterId id, const Value& value)
{
	Error problem;
	const LoweredParameter* parameter = known(id, problem);
	if (parameter == nullptr) {
		return problem;
	}
	if (!canWrite()) {
		return wrongPhase("A parameter takes a value");
	}
	ApiEvent pre(EventId::ApiSetValuePre, id);
	pre.time = currentTime();
	pre.value = value;
	if (Error error = bus_.post(pre)) {
		return error;
	}
	if (pre.result) {
		return Error::none();
	}
	Result<NativeValue> native = context_.lowered.toNative(*parameter, pre.value, moment().space);
	if (!native) {
		return native.error();
	}
	try {
		if (Error error = context_.values->write(id, std::move(native.value().main))) {
			return error;
		}
		if (native.value().companion) {
			if (Error error = context_.values->write(parameter->companion, std::move(*native.value().companion))) {
				return error;
			}
		}
	} catch (const AEGripException& failure) {
		return failure.error();
	}
	ApiEvent post(EventId::ApiSetValue, id);
	post.time = pre.time;
	post.value = pre.value;
	return bus_.post(post);
}

Result<AnalysisInput> AdobeServices::analysisInput()
{
	if (context_.values == nullptr || phase_ != Phase::InstanceChanged) {
		return wrongPhase("An analysis runs");
	}
	return adapters::analysisInput(*context_.values);
}

Error AdobeServices::progressStart(std::string_view label)
{
	cancelled_ = false;
	progress_ = context_.values == nullptr ? nullptr : context_.values->startProgress(std::string(label));
	return Error::none();
}

Error AdobeServices::progressUpdate(double fraction)
{
	cancelled_ = cancelled_ || (progress_ != nullptr && !progress_->update(fraction));
	return cancelled_ ? Error::cancelled() : Error::none();
}

Error AdobeServices::progressEnd()
{
	progress_.reset();
	return Error::none();
}

void AdobeServices::recordFontFamily(const LoweredParameter& parameter)
{
	if (parameter.spec.type != ParameterType::FontMenu || context_.values == nullptr) {
		return;
	}
	const int index = context_.values->read(parameter.spec.id).value.toInt(1) - 1;
	const Result<NativeValue> native = context_.lowered.toNative(parameter, Value(index), {});
	if (native && native.value().companion) {
		// A host that keeps no written value keeps the menu's row, and the row names the family.
		static_cast<void>(context_.values->write(parameter.companion, *native.value().companion));
	}
}

InstanceState& AdobeServices::state()
{
	if (!state_) {
		state_ = context_.values == nullptr ? std::nullopt : context_.values->state();
	}
	if (!state_) {
		state_.emplace();
	}
	return *state_;
}

AppearanceChanges& AdobeServices::appearance()
{
	if (!appearance_) {
		appearance_ = AppearanceChanges::decode(state().find(AppearanceChanges::kStateKey));
	}
	return *appearance_;
}

HostFlags AdobeServices::flagsOf(const LoweredParameter& parameter)
{
	const auto found = appearance().changes.find(parameter.spec.id);
	return found != appearance().changes.end() && found->second.flags ? *found->second.flags : parameter.spec.hostFlags;
}

Error AdobeServices::getFlags(ParameterId id, HostFlags& out)
{
	Error problem;
	const LoweredParameter* parameter = known(id, problem);
	if (parameter == nullptr) {
		return problem;
	}
	ApiEvent event(EventId::ApiGetFlags, id);
	event.hostFlags = flagsOf(*parameter);
	if (Error error = bus_.post(event)) {
		return error;
	}
	out = event.hostFlags;
	return Error::none();
}

Error AdobeServices::setFlags(ParameterId id, HostFlags flags)
{
	Error problem;
	if (known(id, problem) == nullptr) {
		return problem;
	}
	if (!canWrite()) {
		return wrongPhase("A parameter's flags change");
	}
	ApiEvent pre(EventId::ApiSetFlagsPre, id);
	pre.hostFlags = flags;
	if (Error error = bus_.post(pre)) {
		return error;
	}
	if (pre.result) {
		return Error::none();
	}
	// A change that equals the declaration stays recorded, so the panel goes back to it.
	appearance().changes[id].flags = pre.hostFlags;
	dirty_ = true;
	ApiEvent post(EventId::ApiSetFlags, id);
	post.hostFlags = pre.hostFlags;
	return bus_.post(post);
}

Error AdobeServices::getLabel(ParameterId id, std::string& out)
{
	Error problem;
	const LoweredParameter* parameter = known(id, problem);
	if (parameter == nullptr) {
		return problem;
	}
	const auto found = appearance().changes.find(id);
	ApiEvent event(EventId::ApiGetLabel, id);
	event.label = found != appearance().changes.end() && found->second.label ? *found->second.label : labelIn(parameter->spec, hostNameOf(context_.profile));
	if (Error error = bus_.post(event)) {
		return error;
	}
	out = event.label;
	return Error::none();
}

Error AdobeServices::setLabel(ParameterId id, std::string_view label)
{
	Error problem;
	if (known(id, problem) == nullptr) {
		return problem;
	}
	if (!canWrite()) {
		return wrongPhase("A parameter's label changes");
	}
	ApiEvent pre(EventId::ApiSetLabelPre, id);
	pre.label = std::string(label);
	if (Error error = bus_.post(pre)) {
		return error;
	}
	if (pre.result) {
		return Error::none();
	}
	appearance().changes[id].label = pre.label;
	dirty_ = true;
	ApiEvent post(EventId::ApiSetLabel, id);
	post.label = pre.label;
	return bus_.post(post);
}

Error AdobeServices::setHint(ParameterId, std::string_view)
{
	return unsupported("a parameter's hint");
}

Error AdobeServices::setOptions(ParameterId, const std::vector<ChoiceOption>&)
{
	return unsupported("the entries of a menu");
}

Error AdobeServices::setRange(ParameterId, const std::vector<double>&, const std::vector<double>&)
{
	return unsupported("a parameter's range");
}

Error AdobeServices::setDisplayRange(ParameterId, const std::vector<double>&, const std::vector<double>&)
{
	return unsupported("a slider's range");
}

Error AdobeServices::keyframeCount(ParameterId id, int& out)
{
	Error problem;
	if (known(id, problem) == nullptr) {
		return problem;
	}
	const Result<std::vector<HostTime>> keys = context_.values->keyTimes(id);
	out = keys ? static_cast<int>(keys.value().size()) : 0;
	return keys.error();
}

Error AdobeServices::keyframeTime(ParameterId id, int index, Time& out)
{
	Error problem;
	if (known(id, problem) == nullptr) {
		return problem;
	}
	const Result<std::vector<HostTime>> keys = context_.values->keyTimes(id);
	if (!keys) {
		return keys.error();
	}
	if (index < 0 || static_cast<std::size_t>(index) >= keys.value().size()) {
		return Error::make(ErrorCode::BadIndex, "The parameter has no such keyframe");
	}
	out = keys.value()[static_cast<std::size_t>(index)].frames(moment().rate);
	return Error::none();
}

Error AdobeServices::deleteAllKeyframes(ParameterId id)
{
	return writeKeyframes(id, {}, true);
}

Error AdobeServices::replaceKeyframes(ParameterId id, const std::vector<std::pair<Time, Value>>& keys)
{
	return writeKeyframes(id, keys, true);
}

bool AdobeServices::canWrite() const
{
	return phase_ != Phase::CreateInstance && context_.values != nullptr && context_.values->writes();
}

const ParameterSpec* AdobeServices::spec(ParameterId id) const
{
	const LoweredParameter* parameter = context_.lowered.find(id);
	return parameter == nullptr ? nullptr : &parameter->spec;
}

Value AdobeServices::defaultValue(const ParameterSpec& spec) const
{
	const PointSpace space = moment().space;
	return context_.lowered.initialValue(spec, {space.layerSize.x / space.downsample.x, space.layerSize.y / space.downsample.y});
}

ParameterId AdobeServices::idForKey(std::string_view key) const
{
	const LoweredParameter* parameter = context_.lowered.find(key);
	return parameter == nullptr ? kParameterIdNone : parameter->spec.id;
}

std::vector<ParameterId> AdobeServices::ids() const
{
	std::vector<ParameterId> ids;
	for (const LoweredParameter& parameter : context_.lowered.parameters()) {
		ids.push_back(parameter.spec.id);
	}
	return ids;
}

namespace {

/*! The values a rule reads, in the manifest's terms. */
class PanelRuleContext final : public RuleContext {
public:
	PanelRuleContext(ParameterService& params, const LoweredManifest& lowered) : params_(params), lowered_(lowered) {}
	std::optional<Value> value(std::string_view key) const override
	{
		const LoweredParameter* parameter = lowered_.find(key);
		Value value;
		return parameter != nullptr && params_.getCurrent(parameter->spec.id, value).ok() ? std::optional<Value>(std::move(value)) : std::nullopt;
	}
	std::optional<int> optionIndex(std::string_view key, std::string_view option) const override
	{
		const LoweredParameter* parameter = lowered_.find(key);
		const int index = parameter == nullptr || parameter->type != ParamType::Popup ? -1 : parameter->spec.optionIndex(option);
		return index < 0 ? std::nullopt : std::optional<int>(index);
	}

private:
	ParameterService& params_;
	const LoweredManifest& lowered_;
};

}  // namespace

void AdobeServices::showAppearance(const std::vector<PanelRule>& rules, const std::function<std::string(const std::string&)>& localize)
{
	NativeValues* values = context_.values;
	if (values == nullptr || !values->changesAppearance()) {
		return;
	}
	const std::string_view host = hostNameOf(context_.profile);
	const PanelRuleContext context(*this, context_.lowered);
	const auto note = [](const Error& error) {
		if (error && error.code() != ErrorCode::Unsupported && error.code() != ErrorCode::MissingHostFeature) {
			systemLog().warning("The panel did not take a change: " + error.describe());
		}
	};
	const auto answer = [&](const Rule& rule) -> std::optional<bool> {
		bool result = false;
		if (rule.empty()) {
			return std::nullopt;
		}
		if (Error error = rule.evaluate(context, result)) {
			systemLog().warning("A panel rule failed: " + error.describe());
			return std::nullopt;
		}
		return result;
	};
	for (const LoweredParameter& parameter : context_.lowered.parameters()) {
		const ParameterId id = parameter.spec.id;
		const auto found = appearance().changes.find(id);
		const AppearanceChanges::Change change = found == appearance().changes.end() ? AppearanceChanges::Change{} : found->second;
		const auto rule = std::find_if(rules.begin(), rules.end(), [id](const PanelRule& each) { return each.param == id; });
		const std::optional<bool> visible = rule == rules.end() ? std::nullopt : answer(rule->visible);
		const std::optional<bool> open = rule == rules.end() ? std::nullopt : answer(rule->enabled);
		const HostFlags flags = change.flags.value_or(parameter.spec.hostFlags);
		// Every row is written, because an undo takes a stored change away and leaves the panel as it was.
		const bool hidden = isExcludedBy(parameter.spec, host) || (visible ? !*visible : flags.has(HostFlag::Hidden) || parameter.spec.appFlags.has(AppFlag::InDebugMode));
		const bool enabled = !isDisplayOnly(parameter.spec.type) && (open ? *open : !flags.has(HostFlag::Disabled));
		note(values->hide(id, hidden));
		note(values->enable(id, enabled));
		// A topic's end and the family name of a font menu stay as they are.
		if (parameter.spec.type == ParameterType::RGBA) {
			note(values->hide(parameter.companion, hidden));
			note(values->enable(parameter.companion, enabled));
		}
		const std::string label = change.label.value_or(labelIn(parameter.spec, host));
		note(values->rename(id, nativeName(localize ? localize(label) : label)));
	}
}

Error AdobeServices::store(std::string_view key, const Bytes& data)
{
	if (!canWrite()) {
		return wrongPhase("The effect stores data");
	}
	state().entries.insert_or_assign(std::string(key), data);
	dirty_ = true;
	return Error::none();
}

Error AdobeServices::load(std::string_view key, Bytes& out)
{
	const Bytes* found = state().find(key);
	if (found == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect stores nothing under this key").with("key", std::string(key));
	}
	out = *found;
	return Error::none();
}

Error AdobeServices::remove(std::string_view key)
{
	if (!canWrite()) {
		return wrongPhase("The effect removes data");
	}
	const auto found = state().entries.find(key);
	if (found != state().entries.end()) {
		state().entries.erase(found);
		dirty_ = true;
	}
	return Error::none();
}

std::vector<std::string> AdobeServices::keys()
{
	std::vector<std::string> keys;
	for (const auto& [key, bytes] : state().entries) {
		if (key.rfind(kFrameworkPrefix, 0) != 0) {
			keys.push_back(key);
		}
	}
	return keys;
}

Error AdobeServices::commit()
{
	if (!dirty_) {
		return Error::none();
	}
	if (!canWrite()) {
		return wrongPhase("The effect stores data");
	}
	if (appearance_) {
		state().entries.insert_or_assign(std::string(AppearanceChanges::kStateKey), appearance_->encode());
	}
	if (Error error = context_.values->write(kParameterIdInstanceState, {{}, std::make_shared<const InstanceState>(state())})) {
		return error;
	}
	dirty_ = false;
	return Error::none();
}

Error AdobeServices::message(MessageKind kind, std::string_view id, std::string_view text)
{
	if (kind == MessageKind::Question) {
		return Error::make(ErrorCode::Unsupported, "Adobe's hosts show no question for an effect");
	}
	const std::string line(text);
	if (kind != MessageKind::Log && canWrite()) {
		context_.values->showMessage(line);
		return Error::none();
	}
	const LogLevel level = kind == MessageKind::Error ? LogLevel::Error : kind == MessageKind::Warning ? LogLevel::Warning : LogLevel::Info;
	systemLog().log(level, std::string(id) + ": " + line);
	return Error::none();
}

Error AdobeServices::parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work)
{
	for (unsigned index = 0; index < count; ++index) {
		work(index, count);
	}
	return Error::none();
}

Time AdobeServices::currentTime()
{
	const Moment at = moment();
	return at.now.frames(at.rate);
}

std::pair<Time, Time> AdobeServices::timeBounds()
{
	const Moment at = moment();
	return {0, std::max<Time>(0, at.duration.frames(at.rate) - 1)};
}

ClipTiming AdobeServices::clipTiming(std::string_view clip)
{
	const std::vector<LoweredClip>& clips = context_.lowered.clips();
	ClipTiming timing;
	timing.name = std::string(clip);
	timing.connected = std::any_of(clips.begin(), clips.end(), [&](const LoweredClip& each) { return each.spec.name == clip; });
	std::tie(timing.first, timing.last) = timeBounds();
	timing.frameRate = frameRate();
	timing.unmappedFirst = timing.first;
	timing.unmappedLast = timing.last;
	timing.unmappedFrameRate = timing.frameRate;
	return timing;
}

double AdobeServices::frameRate()
{
	return moment().rate.value();
}

Point2D AdobeServices::projectSize()
{
	const PointSpace space = moment().space;
	return {space.layerSize.x / space.downsample.x, space.layerSize.y / space.downsample.y};
}

double AdobeServices::projectPixelAspect()
{
	return moment().pixelAspect;
}

Error AdobeServices::movePlayhead(Time time)
{
	return context_.values == nullptr ? wrongPhase("The time marker cannot move here") : context_.values->movePlayhead(hostTime(time));
}

Result<std::vector<Time>> AdobeServices::effectStarts()
{
	if (context_.values == nullptr) {
		return wrongPhase("The other effects are not known here");
	}
	const Result<std::vector<HostTime>> starts = context_.values->effectStarts();
	if (!starts) {
		return starts.error();
	}
	std::vector<Time> frames;
	for (const HostTime& start : starts.value()) {
		frames.push_back(start.frames(moment().rate));
	}
	return frames;
}

AEGRIP_FXGRIP_NAMESPACE_END
