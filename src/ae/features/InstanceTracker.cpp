// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/features/InstanceTracker.hpp>


AEGRIP_NAMESPACE_BEGIN

Error InstanceTracker::add(const Instance& instance) const
{
	const std::lock_guard lock(mutex_);
	++copies_[instance.id()];
	return Error::none();
}

void InstanceTracker::sequenceDestroyed(const Instance& instance) const
{
	const std::lock_guard lock(mutex_);
	const auto found = copies_.find(instance.id());
	if (found != copies_.end() && --found->second == 0) {
		copies_.erase(found);
	}
}

std::vector<std::string> InstanceTracker::instances() const
{
	const std::lock_guard lock(mutex_);
	std::vector<std::string> ids;
	for (const auto& [id, copies] : copies_) {
		ids.push_back(id);
	}
	return ids;
}

AEGRIP_NAMESPACE_END
