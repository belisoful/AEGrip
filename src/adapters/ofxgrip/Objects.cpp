// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Objects.hpp"

#include <algorithm>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

std::shared_ptr<ImageEffect> Objects::find(const std::string& id)
{
	const std::lock_guard<std::mutex> lock(mutex_);
	const auto found = entries_.find(id);
	if (found == entries_.end()) {
		return nullptr;
	}
	found->second.used = ++clock_;
	return found->second.object;
}

std::shared_ptr<ImageEffect> Objects::keep(const std::string& id, std::shared_ptr<ImageEffect> object)
{
	// It ends after the lock is free.
	std::shared_ptr<ImageEffect> leaving;
	const std::lock_guard<std::mutex> lock(mutex_);
	Entry& entry = entries_[id];
	entry.used = ++clock_;
	if (entry.object == nullptr) {
		entry.object = std::move(object);
	}
	std::shared_ptr<ImageEffect> kept = entry.object;
	if (entries_.size() > kMost) {
		const auto oldest = std::min_element(entries_.begin(), entries_.end(), [](const auto& a, const auto& b) { return a.second.used < b.second.used; });
		leaving = std::move(oldest->second.object);
		entries_.erase(oldest);
	}
	return kept;
}

void Objects::started(const std::string& id)
{
	const std::lock_guard<std::mutex> lock(mutex_);
	if (const auto found = entries_.find(id); found != entries_.end()) {
		++found->second.copies;
		return;
	}
	Entry& entry = entries_[id];
	entry.copies = 1;
	entry.used = ++clock_;
}

void Objects::ended(const std::string& id)
{
	std::shared_ptr<ImageEffect> leaving;
	const std::lock_guard<std::mutex> lock(mutex_);
	const auto found = entries_.find(id);
	if (found == entries_.end() || --found->second.copies > 0) {
		return;
	}
	leaving = std::move(found->second.object);
	entries_.erase(found);
}

void Objects::renamed(const std::string& from, const std::string& to)
{
	const std::lock_guard<std::mutex> lock(mutex_);
	const auto found = entries_.find(from);
	if (found == entries_.end() || --found->second.copies > 0) {
		Entry& entry = entries_[to];
		++entry.copies;
		entry.used = ++clock_;
		return;
	}
	Entry entry = std::move(found->second);
	entries_.erase(found);
	entry.copies = 1;
	entries_.insert_or_assign(to, std::move(entry));
}

void Objects::clear()
{
	std::map<std::string, Entry> leaving;
	const std::lock_guard<std::mutex> lock(mutex_);
	leaving.swap(entries_);
}

std::size_t Objects::size() const
{
	const std::lock_guard<std::mutex> lock(mutex_);
	return static_cast<std::size_t>(std::count_if(entries_.begin(), entries_.end(), [](const auto& each) { return each.second.object != nullptr; }));
}

AEGRIP_OFXGRIP_NAMESPACE_END
