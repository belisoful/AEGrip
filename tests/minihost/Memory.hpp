// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Memory.hpp
	@brief The mini host's handles and its list of broken rules.

	Adobe's handle functions take no context, so both live for the whole process.
*/
#pragma once

#include <aegrip/raw/Adobe.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace minihost {

/*! Records a rule of the host that the plug-in broke. Safe on any thread. */
void broken(const std::string& rule);
/*! The rules broken since the last call. */
std::vector<std::string> takeBrokenRules();

/*! The handle functions a plug-in gets. Memory moves each time its last lock ends, and the old place is
    overwritten, so a pointer kept past the lock fails. */
const _PF_UtilCallbacks& handleFunctions();

/*! A new handle with a copy of some bytes, `spare` bytes larger than they are. */
PF_Handle newHandle(const std::vector<std::uint8_t>& bytes, std::size_t spare = 0);
/*! The bytes of a handle. */
std::vector<std::uint8_t> bytesOf(PF_Handle handle);
void dispose(PF_Handle handle);
/*! The number of handles that exist. */
std::size_t liveHandles();

}  // namespace minihost
