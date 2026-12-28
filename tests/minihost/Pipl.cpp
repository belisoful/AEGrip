// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Pipl.hpp"

#if defined(_WIN32)
#include <windows.h>
#endif

#include <fstream>
#include <iterator>
#include <stdexcept>

namespace minihost {

namespace {

std::string cut(const std::string& bytes, std::size_t at, std::size_t size)
{
	if (at > bytes.size() || size > bytes.size() - at) {
		throw std::runtime_error("the resource file ends early");
	}
	return bytes.substr(at, size);
}

std::uint32_t bigEndian(const std::string& bytes, std::size_t at, std::size_t size)
{
	std::uint32_t value = 0;
	for (const char c : cut(bytes, at, size)) {
		value = value << 8 | static_cast<unsigned char>(c);
	}
	return value;
}

std::uint32_t littleEndian(const std::string& bytes, std::size_t at, std::size_t size)
{
	std::string turned = cut(bytes, at, size);
	return bigEndian({turned.rbegin(), turned.rend()}, 0, size);
}

#if defined(_WIN32)
/*! The bytes of the resource in a binary, which is not run. */
std::string resourceOf(const std::filesystem::path& file)
{
	const HMODULE module = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	if (module == nullptr) {
		throw std::runtime_error("the plug-in cannot be read");
	}
	const HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(16000), L"PiPL");
	const HGLOBAL loaded = found == nullptr ? nullptr : LoadResource(module, found);
	const auto* bytes = loaded == nullptr ? nullptr : static_cast<const char*>(LockResource(loaded));
	const std::string out = bytes == nullptr ? std::string() : std::string(bytes, SizeofResource(module, found));
	FreeLibrary(module);
	return out;
}
#else
/*! The data of a resource: a header, the data, and a map of types, each with its list of resources. */
std::string resource(const std::string& file, const std::string& type, std::uint32_t id)
{
	const std::size_t data = bigEndian(file, 0, 4);
	const std::size_t map = bigEndian(file, 4, 4);
	const std::size_t types = map + bigEndian(file, map + 24, 2);
	const std::uint32_t typeCount = bigEndian(file, types, 2) + 1;
	for (std::uint32_t i = 0; i < typeCount; ++i) {
		const std::size_t entry = types + 2 + i * 8;
		if (cut(file, entry, 4) != type) {
			continue;
		}
		const std::uint32_t count = bigEndian(file, entry + 4, 2) + 1;
		const std::size_t list = types + bigEndian(file, entry + 6, 2);
		for (std::uint32_t j = 0; j < count; ++j) {
			const std::size_t reference = list + j * 12;
			if (bigEndian(file, reference, 2) == id) {
				const std::size_t place = data + bigEndian(file, reference + 5, 3);
				return cut(file, place + 4, bigEndian(file, place, 4));
			}
		}
	}
	throw std::runtime_error("the file has no such resource");
}
#endif

}  // namespace

Pipl Pipl::read(const std::filesystem::path& file)
{
#if defined(_WIN32)
	return fromWindows(resourceOf(file));
#else
	std::ifstream stream(file, std::ios::binary);
	const std::string bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
	// The version of the form, the number of properties, and the properties.
	const std::string data = resource(bytes, "PiPL", 16000);
	const std::uint32_t count = bigEndian(data, 4, 4);
	std::size_t at = 8;
	Pipl out;
	for (std::uint32_t i = 0; i < count; ++i) {
		if (cut(data, at, 4) != "8BIM") {
			throw std::runtime_error("a property has another owner");
		}
		const std::uint32_t size = bigEndian(data, at + 12, 4);
		out.properties_[cut(data, at + 4, 4)] = cut(data, at + 16, size);
		at += 16 + (size + 3) / 4 * 4;
	}
	return out;
#endif
}

Pipl Pipl::fromWindows(const std::string& data)
{
	if (littleEndian(data, 0, 2) != 1 || littleEndian(data, 2, 4) != 0) {
		throw std::runtime_error("the resource has another form");
	}
	const std::uint32_t count = littleEndian(data, 6, 4);
	std::size_t at = 10;
	Pipl out;
	out.littleEndian_ = true;
	for (std::uint32_t i = 0; i < count; ++i) {
		if (cut(data, at, 4) != "MIB8") {
			throw std::runtime_error("a property has another owner");
		}
		const std::string key = cut(data, at + 4, 4);
		const std::uint32_t size = littleEndian(data, at + 12, 4);
		// Adobe's tool leaves the padding out of one length, that of the info flags.
		if (size % 4 != 0 && !(key == "FNIe" && size == 2)) {
			throw std::runtime_error("a property is not padded");
		}
		out.properties_[{key.rbegin(), key.rend()}] = cut(data, at + 16, size);
		at += 16 + (size + 3) / 4 * 4;
	}
	if (at != data.size()) {
		throw std::runtime_error("the resource has bytes after its last property");
	}
	return out;
}

std::uint32_t Pipl::number(const std::string& key) const
{
	const std::string& bytes = properties_.at(key);
	return littleEndian_ ? littleEndian(bytes, 0, bytes.size()) : bigEndian(bytes, 0, bytes.size());
}

std::pair<std::uint32_t, std::uint32_t> Pipl::pair(const std::string& key) const
{
	const std::string& bytes = properties_.at(key);
	return littleEndian_ ? std::pair(littleEndian(bytes, 0, 2), littleEndian(bytes, 2, 2)) : std::pair(bigEndian(bytes, 0, 2), bigEndian(bytes, 2, 2));
}

std::string Pipl::text(const std::string& key) const
{
	const std::string& bytes = properties_.at(key);
	return cut(bytes, 1, static_cast<unsigned char>(bytes.at(0)));
}

std::string Pipl::entryPoint() const
{
	if (!littleEndian_) {
		return text("ma64");
	}
#if defined(_M_ARM64) || defined(__aarch64__)
	const std::string& bytes = properties_.at("wa64");
#else
	const std::string& bytes = properties_.at("8664");
#endif
	return bytes.substr(0, bytes.find('\0'));
}

}  // namespace minihost
