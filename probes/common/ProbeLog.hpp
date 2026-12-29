// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeLog.hpp
	@brief What a probe saw, one JSON object a line.

	Each process writes one file for each probe, in `Probes/` of AEGrip's log folder. A line reaches the
	file before the call that wrote it returns, so a crash of the host loses nothing.
	`scripts/probe-report.py` reads the files.
*/
#pragma once

#include <aegrip/core/Types.hpp>

#include <concepts>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <string_view>
#include <type_traits>

namespace probe {

/*! A JSON object in the making. */
class Fields {
public:
	Fields& add(std::string_view key, std::string_view value);
	Fields& add(std::string_view key, const char* value) { return add(key, std::string_view(value == nullptr ? "" : value)); }
	Fields& add(std::string_view key, const std::string& value) { return add(key, std::string_view(value)); }
	Fields& add(std::string_view key, bool value);
	Fields& add(std::string_view key, double value);
	template <std::integral T>
	Fields& add(std::string_view key, T value)
	{
		return addNumber(key, std::to_string(value));
	}
	/*! An address, for a comparison with other lines only. */
	Fields& add(std::string_view key, const void* value);
	Fields& add(std::string_view key, const Fields& value) { return addNumber(key, value.text()); }
	Fields& add(std::string_view key, std::initializer_list<double> values);

	std::string text() const { return "{" + body_ + "}"; }
	const std::string& body() const noexcept { return body_; }

private:
	Fields& addNumber(std::string_view key, const std::string& text);
	std::string body_;
};

/*! Takes the running thread as the host's main one, for the field `main`. Windows names none, so global setup's
    counts. */
void noteMainThread() noexcept;

/*! Opens the file. The first caller's name counts. */
void openLog(const char* probe);
/*! Writes a line: the event, the time in milliseconds since the start, the thread, and the fields. Any
    thread. The lock covers the write only. */
void write(std::string_view event, const Fields& fields = {});
/*! The file, for the tests. Empty before the first line. */
std::filesystem::path logFile();

/*! Milliseconds since the log opened. */
double now() noexcept;
/*! The memory the process takes, in bytes. 0 where the system does not tell. On Apple silicon it
    includes the memory of the GPU. */
std::uint64_t footprint() noexcept;

}  // namespace probe
