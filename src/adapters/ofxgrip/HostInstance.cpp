// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/HostInstance.hpp>

#include "Call.hpp"

#include <aegrip/adapters/ofxgrip/Actions.hpp>
#include <aegrip/adapters/ofxgrip/ClipInstance.hpp>
#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/ae/host/SystemServices.hpp>

#include <algorithm>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

thread_local Call* currentCall = nullptr;

Error wrongPhase(const char* what)
{
	return Error::make(ErrorCode::WrongPhase, std::string(what) + " only in a change of a parameter or an overlay gesture");
}

/*! The keyed data of the thread's command. Nothing where the command has none. */
InstanceState* stateOf(Call* call)
{
	if (call == nullptr || call->values == nullptr) {
		return nullptr;
	}
	if (!call->state) {
		call->state = call->values->state().value_or(InstanceState{});
	}
	return &*call->state;
}

}  // namespace

// ---- the call -----------------------------------------------------------------------------------------------

Call* Call::current() noexcept
{
	return currentCall;
}

CallScope::CallScope(Call& call) noexcept : before_(std::exchange(currentCall, &call)) {}

CallScope::~CallScope()
{
	currentCall = before_;
}

const HostProfile& unnamedHost()
{
	static const HostProfile profile = HostProfile::forHost(0, {});
	return profile;
}

const char* requiredParameterName(EffectKind context) noexcept
{
	return context == EffectKind::Transition ? kParamTransition : context == EffectKind::Retimer ? kParamSourceTime : nullptr;
}

// ---- the host ------------------------------------------------------------------------------------------------

const HostProfile& HostInstance::profile() const noexcept
{
	const Call* call = Call::current();
	return call == nullptr ? unnamedHost() : call->profile;
}

LogService& HostInstance::log() noexcept
{
	return systemLog();
}

ThreadingService& HostInstance::threading() noexcept
{
	const Call* call = Call::current();
	return call == nullptr || call->threading == nullptr ? static_cast<ThreadingService&>(*this) : *call->threading;
}

bool HostInstance::canWrite() const noexcept
{
	const Call* call = Call::current();
	return call != nullptr && call->values != nullptr && call->values->writes();
}

RenderInfo HostInstance::renderInfo(const RenderMoment& moment, EffectKind context, const std::vector<std::string>& inputs)
{
	(void)context;
	const Call* call = Call::current();
	const Moment at = call == nullptr ? Moment{} : call->moment();
	RenderInfo info;
	info.time = moment.time;
	info.frameRate = at.rate.value();
	info.renderScale = moment.renderScale;
	info.field = moment.field;
	info.draft = moment.draft;
	info.interactive = moment.interactive;
	info.renderWindow = moment.window;
	info.projectSize = Call::layerSize(at);
	info.pixelAspect = at.pixelAspect;
	info.effectDuration = at.duration.frames(at.rate);
	for (const std::string& name : inputs) {
		info.clips.push_back(clipTiming(name));
	}
	info.clips.push_back(clipTiming(kClipOutput));
	return info;
}

// ---- keyed data ------------------------------------------------------------------------------------------------

Error HostInstance::store(std::string_view key, const Bytes& data)
{
	if (!canWrite()) {
		return wrongPhase("The effect stores data");
	}
	Call& call = *Call::current();
	stateOf(&call)->entries.insert_or_assign(std::string(key), data);
	call.stateChanged = true;
	return Error::none();
}

Error HostInstance::load(std::string_view key, Bytes& out)
{
	const InstanceState* state = stateOf(Call::current());
	if (state == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The host gives no stored data here");
	}
	const Bytes* found = state->find(key);
	if (found == nullptr) {
		return Error::make(ErrorCode::NotFound, "The effect stores nothing under this key").with("key", std::string(key));
	}
	out = *found;
	return Error::none();
}

Error HostInstance::remove(std::string_view key)
{
	if (!canWrite()) {
		return wrongPhase("The effect removes data");
	}
	Call& call = *Call::current();
	InstanceState& state = *stateOf(&call);
	if (const auto found = state.entries.find(key); found != state.entries.end()) {
		state.entries.erase(found);
		call.stateChanged = true;
	}
	return Error::none();
}

std::vector<std::string> HostInstance::keys()
{
	std::vector<std::string> keys;
	if (const InstanceState* state = stateOf(Call::current())) {
		for (const auto& [key, bytes] : state->entries) {
			keys.push_back(key);
		}
	}
	return keys;
}

Error HostInstance::commit()
{
	Call* call = Call::current();
	if (call == nullptr || !call->stateChanged) {
		return Error::none();
	}
	if (Error error = call->values->write(kParameterIdInstanceState, {{}, std::make_shared<const InstanceState>(*call->state)})) {
		return error;
	}
	call->stateChanged = false;
	return Error::none();
}

// ---- messages, threads, and time -----------------------------------------------------------------------------------

Error HostInstance::message(MessageKind kind, std::string_view id, std::string_view text)
{
	if (kind == MessageKind::Question) {
		return Error::make(ErrorCode::Unsupported, "Adobe's hosts show no question for an effect");
	}
	std::string line(text);
	if (kind != MessageKind::Log && canWrite()) {
		Call::current()->values->showMessage(std::move(line));
		return Error::none();
	}
	const LogLevel level = kind == MessageKind::Error ? LogLevel::Error : kind == MessageKind::Warning ? LogLevel::Warning : LogLevel::Info;
	log().log(level, std::string(id) + ": " + line);
	return Error::none();
}

bool HostInstance::abortRequested()
{
	const Call* call = Call::current();
	return call != nullptr && (call->cancelled || (call->aborted && call->aborted()));
}

Error HostInstance::progressStart(std::string_view label)
{
	if (Call* call = Call::current(); call != nullptr && call->values != nullptr) {
		call->cancelled = false;
		call->progress = call->values->startProgress(std::string(label));
	}
	return Error::none();
}

Error HostInstance::progressUpdate(double fraction)
{
	Call* call = Call::current();
	if (call == nullptr || call->progress == nullptr) {
		return Error::none();
	}
	call->cancelled = call->cancelled || !call->progress->update(fraction);
	return call->cancelled ? Error::cancelled() : Error::none();
}

Error HostInstance::progressEnd()
{
	if (Call* call = Call::current()) {
		call->progress.reset();
	}
	return Error::none();
}

Result<AnalysisInput> HostInstance::analysisInput()
{
	if (!canWrite()) {
		return wrongPhase("An analysis runs");
	}
	return adapters::analysisInput(*Call::current()->values);
}

Error HostInstance::parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work)
{
	for (unsigned index = 0; index < count; ++index) {
		work(index, count);
	}
	return Error::none();
}

Time HostInstance::currentTime()
{
	const Call* call = Call::current();
	const Moment at = call == nullptr ? Moment{} : call->moment();
	return at.now.frames(at.rate);
}

std::pair<Time, Time> HostInstance::timeBounds()
{
	const Call* call = Call::current();
	const Moment at = call == nullptr ? Moment{} : call->moment();
	return {0, std::max<Time>(0, at.duration.frames(at.rate) - 1)};
}

/*! After Effects takes it while it reports a user's change. The user can undo it. */
Error HostInstance::movePlayhead(Time time)
{
	const Call* call = Call::current();
	if (call == nullptr || call->values == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The time marker cannot move here");
	}
	return call->values->movePlayhead(adapters::hostTime(time, call->moment()));
}

double HostInstance::frameRate()
{
	const Call* call = Call::current();
	return call == nullptr ? Moment{}.rate.value() : call->moment().rate.value();
}

Point2D HostInstance::projectSize()
{
	const Call* call = Call::current();
	return call == nullptr ? Point2D{} : Call::layerSize(call->moment());
}

double HostInstance::projectPixelAspect()
{
	const Call* call = Call::current();
	return call == nullptr ? 1.0 : call->moment().pixelAspect;
}

ClipTiming HostInstance::clipTiming(std::string_view clip)
{
	ClipTiming timing;
	timing.name = std::string(clip);
	timing.connected = clip == kClipOutput || ClipInstance(*this, timing.name, true).connected();
	std::tie(timing.first, timing.last) = timeBounds();
	timing.frameRate = frameRate();
	timing.unmappedFirst = timing.first;
	timing.unmappedLast = timing.last;
	timing.unmappedFrameRate = timing.frameRate;
	return timing;
}

// ---- clips ------------------------------------------------------------------------------------------------------

bool ClipInstance::connected() const
{
	const Call* call = Call::current();
	if (!exists_ || call == nullptr || !call->clipRegion || name_ == kClipOutput) {
		return exists_;
	}
	return call->clipRegion(name_, host_.time().currentTime()).has_value();
}

std::optional<RectD> ClipInstance::regionOfDefinition(Time time) const
{
	const Call* call = Call::current();
	return exists_ && call != nullptr && call->clipRegion && name_ != kClipOutput ? call->clipRegion(name_, time) : std::nullopt;
}

AEGRIP_OFXGRIP_NAMESPACE_END
