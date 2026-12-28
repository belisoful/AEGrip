// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeNote.hpp
	@brief A small value for the sequence data and the arbitrary parameters of the probes.
*/
#pragma once

#include <aegrip/ae/effect/Effect.hpp>

#include <cstdio>
#include <string>
#include <string_view>

namespace probe {

struct Note {
	static constexpr std::uint16_t kVersion = 1;
	double value{0};

	bool operator==(const Note&) const = default;
	void encode(aegrip::ByteWriter& writer) const { writer.f64(value); }
	static bool decode(aegrip::ByteReader& reader, std::uint16_t, Note& out) { return reader.f64(out.value); }
	static Note interpolate(const Note& a, const Note& b, double t) { return {a.value + (b.value - a.value) * t}; }
	std::string toText() const
	{
		char text[32];
		std::snprintf(text, sizeof text, "%.17g", value);
		return text;
	}
	static bool fromText(std::string_view text, Note& out) { return std::sscanf(std::string(text).c_str(), "%lf", &out.value) == 1; }
};

}  // namespace probe
