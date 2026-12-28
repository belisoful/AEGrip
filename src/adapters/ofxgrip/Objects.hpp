// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Objects.hpp
	@brief The effect objects of the process, by the identifier of the applied effect.

	Introduced in AEGrip 0.1.0. A command keeps the object it works on, so an object that leaves the table
	ends with its last command. No lock is held while an object is made or ends.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class Objects {
public:
	/*! The most objects kept. The one used longest ago leaves first, and a command that needs it makes
	    another. */
	static constexpr std::size_t kMost = 256;

	/*! The object of an applied effect, or null. */
	std::shared_ptr<ImageEffect> find(const std::string& id);
	/*! Keeps an object, unless another thread kept one first. Returns the one that stays. */
	std::shared_ptr<ImageEffect> keep(const std::string& id, std::shared_ptr<ImageEffect> object);
	/*! A copy of the applied effect starts, or ends. The object leaves with the last copy. */
	void started(const std::string& id);
	void ended(const std::string& id);
	/*! A copy has another identifier. The object goes with it, unless other copies keep the old one. */
	void renamed(const std::string& from, const std::string& to);
	void clear();
	std::size_t size() const;

private:
	struct Entry {
		std::shared_ptr<ImageEffect> object;
		int copies{0};
		std::uint64_t used{0};
	};
	mutable std::mutex mutex_;
	std::map<std::string, Entry> entries_;
	std::uint64_t clock_{0};
};

AEGRIP_OFXGRIP_NAMESPACE_END
