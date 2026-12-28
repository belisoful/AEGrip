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
#include <utility>

namespace minihost {

/*! The properties of a PiPL resource by their four-character keys. */
class Pipl {
public:
	/*! Reads the resource 16000 of a plug-in: from a flat resource file on the Mac, and from the binary on
	    Windows. Throws `std::runtime_error` for a broken one. */
	static Pipl read(const std::filesystem::path& file);
	/*! Reads the bytes of a resource for Windows, on any system. */
	static Pipl fromWindows(const std::string& data);

	bool has(const std::string& key) const { return properties_.count(key) != 0; }
	std::uint32_t number(const std::string& key) const;
	/*! Two 16-bit numbers. */
	std::pair<std::uint32_t, std::uint32_t> pair(const std::string& key) const;
	/*! A Pascal string without its length byte. */
	std::string text(const std::string& key) const;
	/*! The name of the function a host of this system and processor calls. */
	std::string entryPoint() const;

private:
	std::map<std::string, std::string> properties_;
	bool littleEndian_{false};
};

}  // namespace minihost
