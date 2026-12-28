// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PathText.hpp
	@brief Paths from UTF-8 text and back.

	Introduced in AEGrip 0.1.0. On Windows a path converts to and from a `std::string` in the system's code
	page. A character that the page lacks then changes, or `string()` throws. AEGrip's text is UTF-8 on
	every system.
*/
#pragma once

#include <aegrip/core/Types.hpp>

#include <filesystem>
#include <string>
#include <string_view>

AEGRIP_NAMESPACE_BEGIN

/*! A path as UTF-8 text. Introduced in AEGrip 0.1.0. */
inline std::string pathText(const std::filesystem::path& path)
{
	const std::u8string text = path.u8string();
	return {text.begin(), text.end()};
}

/*! The path that UTF-8 text names. Introduced in AEGrip 0.1.0. */
inline std::filesystem::path pathFromText(std::string_view text)
{
	return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

AEGRIP_NAMESPACE_END
