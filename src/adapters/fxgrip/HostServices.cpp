// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/HostServices.hpp>

#include <map>
#include <mutex>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

std::mutex& hooksMutex()
{
	static std::mutex m;
	return m;
}

std::map<HostServices*, EditScope::Hooks>& hooksTable()
{
	static std::map<HostServices*, EditScope::Hooks> table;
	return table;
}

EditScope::Hooks hooksFor(HostServices& services)
{
	std::lock_guard<std::mutex> lock(hooksMutex());
	auto it = hooksTable().find(&services);
	return it == hooksTable().end() ? EditScope::Hooks{} : it->second;
}

}  // namespace

Error ParameterService::replaceKeyframes(ParameterId id, const std::vector<std::pair<Time, Value>>& keys)
{
	if (Error error = deleteAllKeyframes(id)) {
		return error;
	}
	for (const auto& [time, value] : keys) {
		if (Error error = set(id, time, value)) {
			return error;
		}
	}
	return Error::none();
}

std::string_view toString(Phase phase) noexcept
{
	switch (phase) {
	case Phase::CreateInstance:
		return "CreateInstance";
	case Phase::InstanceChanged:
		return "InstanceChanged";
	case Phase::UpdateInterface:
		return "UpdateInterface";
	case Phase::Interact:
		return "Interact";
	case Phase::BuildSnapshot:
		return "BuildSnapshot";
	case Phase::Render:
		return "Render";
	case Phase::Destroy:
		return "Destroy";
	default:
		return "None";
	}
}

void EditScope::setHooks(HostServices& services, Hooks hooks)
{
	std::lock_guard<std::mutex> lock(hooksMutex());
	if (!hooks.begin && !hooks.end && !hooks.flush) {
		hooksTable().erase(&services);
	} else {
		hooksTable()[&services] = std::move(hooks);
	}
}

EditScope::EditScope(HostServices& services, std::string_view name, bool flushOnClose)
: services_(services), flush_(flushOnClose)
{
	const Hooks hooks = hooksFor(services_);
	if (hooks.begin) {
		open_ = hooks.begin(name).ok();
	} else {
		open_ = true;
	}
}

EditScope::~EditScope()
{
	close();
}

void EditScope::close()
{
	if (!open_) {
		return;
	}
	open_ = false;
	const Hooks hooks = hooksFor(services_);
	if (flush_ && hooks.flush) {
		hooks.flush();
	}
	if (hooks.end) {
		hooks.end();
	}
}

AEGRIP_FXGRIP_NAMESPACE_END
