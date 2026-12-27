// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Pipl.hpp"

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

}  // namespace

Pipl Pipl::read(const std::filesystem::path& file)
{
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
}

std::uint32_t Pipl::number(const std::string& key) const
{
	return bigEndian(properties_.at(key), 0, properties_.at(key).size());
}

std::string Pipl::text(const std::string& key) const
{
	const std::string& bytes = properties_.at(key);
	return cut(bytes, 1, static_cast<unsigned char>(bytes.at(0)));
}

}  // namespace minihost
