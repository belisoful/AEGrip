// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Pipl.hpp
	@brief Reads the PiPL resource of a built plug-in, as a host does before it loads the code.
*/
#pragma once

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>

namespace minihost {

/*! The properties of a PiPL resource by their four-character keys, as raw big-endian bytes. */
class Pipl {
public:
	/*! Reads the resource 16000 of a flat resource file. Throws `std::runtime_error` for a broken one. */
	static Pipl read(const std::filesystem::path& file);

	bool has(const std::string& key) const { return properties_.count(key) != 0; }
	std::uint32_t number(const std::string& key) const;
	/*! A Pascal string without its length byte. */
	std::string text(const std::string& key) const;

private:
	std::map<std::string, std::string> properties_;
};

}  // namespace minihost
