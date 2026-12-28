// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/core/StringTable.hpp>

#include "../TestEnvironment.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>

using namespace aegrip;

namespace {

void write(const std::filesystem::path& file, std::string_view text)
{
	std::filesystem::create_directories(file.parent_path());
	std::ofstream(file, std::ios::binary) << text;
}

std::filesystem::path testFolder()
{
	return std::filesystem::path(AEGRIP_TEST_ROOT) / "test-tmp" / aegrip::testing::currentTestTag();
}

}  // namespace

TEST(StringTable, ReadsKeysCommentsAndEscapes)
{
	StringTable table;
	ASSERT_TRUE(StringTable::parseStrings("\xEF\xBB\xBF/* block */ \"a\" = \"A\\n\\\"B\\\"\"; // line\nbare.key = \"C\";", table).ok());
	EXPECT_EQ(table.size(), 2u);
	EXPECT_EQ(table.localize("a"), "A\n\"B\"");
	EXPECT_EQ(table.localize("bare.key"), "C");
	EXPECT_EQ(table.delocalize("C"), "bare.key");
	EXPECT_EQ(table.localize("missing"), "missing");
}

TEST(StringTable, RejectsBrokenTextAndKeepsTheTable)
{
	StringTable table;
	table.set("kept", "yes");
	for (const char* text : {"\"a\"", "\"a\" \"b\";", "\"a\" = b;", "\"a\" = \"b\"", "\"a", "= \"b\";"}) {
		EXPECT_FALSE(StringTable::parseStrings(text, table).ok()) << text;
	}
	EXPECT_TRUE(table.has("kept"));
}

TEST(StringTable, FindsTheTableOfAPluginBundleFromItsBinary)
{
	const std::filesystem::path bundle = testFolder() / "Glow.plugin";
	write(bundle / "Contents/Resources/fr.lproj/Localizable.strings", "\"glow\" = \"Lueur\";");
	write(bundle / "Contents/Resources/en.lproj/Localizable.strings", "\"glow\" = \"Glow\";");
	const std::filesystem::path binary = bundle / "Contents/MacOS/Glow";

	const std::optional<StringTable> french = findStringTable(binary, {"fr", "en"});
	ASSERT_TRUE(french.has_value());
	EXPECT_EQ(french->localize("glow"), "Lueur");
	const std::optional<StringTable> fallback = findStringTable(binary, {"de", "en"});
	ASSERT_TRUE(fallback.has_value());
	EXPECT_EQ(fallback->localize("glow"), "Glow");
	EXPECT_FALSE(findStringTable(binary, {"de"}).has_value());
	EXPECT_FALSE(findStringTable({}, {"en"}).has_value());
}

TEST(StringTable, ThePreferredLanguagesEndWithEnglish)
{
	aegrip::testing::setTestEnv("AEGRIP_LANGUAGE", "fr_CA.UTF-8");
	const std::vector<std::string> languages = preferredLanguages();
	aegrip::testing::unsetTestEnv("AEGRIP_LANGUAGE");
	ASSERT_FALSE(languages.empty());
	EXPECT_EQ(languages.front(), "fr");
	EXPECT_NE(std::find(languages.begin(), languages.end(), "en"), languages.end());
}

TEST(StringTable, ATextKeepsAKeyWhileOneHasIt)
{
	StringTable table;
	table.set("ok", "OK");
	table.set("confirm", "OK");
	table.set("ok", "Fine");
	EXPECT_EQ(table.delocalize("OK"), "confirm");
	EXPECT_EQ(table.delocalize("Fine"), "ok");
	table.set("ok", "OK");
	table.set("ok", "Good");
	EXPECT_EQ(table.delocalize("OK"), "confirm");
	table.set("confirm", "Yes");
	EXPECT_EQ(table.delocalize("OK"), "OK");
	EXPECT_EQ(table.localize("ok"), "Good");
}
