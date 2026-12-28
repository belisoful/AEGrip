// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/core/PathText.hpp>

#include <gtest/gtest.h>

using namespace aegrip;

TEST(PathText, KeepsCharactersOfEveryLanguage)
{
	const std::string text = "Pr\xC3\xA9sets/\xD0\x9A\xD0\xB8\xD0\xBD\xD0\xBE/\xE6\x98\xA0\xE7\x94\xBB.fxpreset";
	const std::filesystem::path path = pathFromText(text);
	EXPECT_EQ(pathText(path), text);
	EXPECT_EQ(pathText(path.stem()), "\xE6\x98\xA0\xE7\x94\xBB");
	EXPECT_EQ(path.filename().u8string(), u8"映画.fxpreset");
	EXPECT_EQ(pathText({}), "");
	EXPECT_TRUE(pathFromText("").empty());
}

TEST(PathText, TextThatIsNotUtf8StillGivesAPath)
{
	const std::filesystem::path path = pathFromText("a\xFF" "b\xE6\x98");
	EXPECT_FALSE(path.empty());
	EXPECT_FALSE(std::filesystem::exists(path));
#if defined(_WIN32)
	EXPECT_EQ(path.native().substr(0, 3), (std::wstring{L'a', wchar_t{0xFFFD}, L'b'}));
#else
	EXPECT_EQ(pathText(path), "a\xFF" "b\xE6\x98") << "the system takes every byte";
#endif
}

#if defined(_WIN32)
TEST(PathText, ANameThatIsNotUnicodeStillHasAText)
{
	// Windows accepts half of a surrogate pair in a file name.
	EXPECT_EQ(pathText(std::filesystem::path(std::wstring{L'a', wchar_t{0xD800}, L'b'})), "a\xEF\xBF\xBD" "b");
}
#endif
