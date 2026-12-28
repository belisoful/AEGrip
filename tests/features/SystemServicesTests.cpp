// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/host/SystemServices.hpp>

#include <gtest/gtest.h>

#include <filesystem>

using namespace aegrip;

TEST(SystemPaths, KeepEachPluginInItsOwnFolder)
{
	SystemPaths a("com.example.a");
	SystemPaths b("com.example.b");
	EXPECT_NE(a.userSupportDirectory(), b.userSupportDirectory());
	EXPECT_TRUE(std::filesystem::is_directory(a.cacheDirectory()));
	EXPECT_EQ(a.logDirectory(), b.logDirectory());
	EXPECT_EQ(a.userSupportDirectory().string().rfind(AEGRIP_TEST_ROOT, 0), 0u) << a.userSupportDirectory();
}

TEST(SystemPaths, AnIdentifierNamesNoOtherFolder)
{
	const auto parent = SystemPaths("plain").userSupportDirectory().parent_path();
	for (const char* id : {"..", ".", "../../x", "a/b", ""}) {
		EXPECT_EQ(SystemPaths(id).userSupportDirectory().parent_path(), parent) << id;
		EXPECT_NE(SystemPaths(id).userSupportDirectory().filename(), "..") << id;
	}
}

TEST(SystemPaths, RefuseLinksThatOpenNoPage)
{
	SystemPaths paths("com.example.a");
	EXPECT_FALSE(paths.openUrl("file:///etc/passwd"));
	EXPECT_FALSE(paths.openUrl("-a Calculator"));
	EXPECT_FALSE(paths.openUrl("javascript:alert(1)"));
	EXPECT_FALSE(paths.openUrl(""));
	EXPECT_FALSE(paths.reveal("/no/such/file/here"));
}

TEST(PluginFile, NamesTheFileThatHoldsTheCode)
{
	const std::filesystem::path file = pluginFileOf(reinterpret_cast<const void*>(&systemLog));
	EXPECT_NE(file.filename().string().find("aegrip_features_tests"), std::string::npos) << file;
	EXPECT_TRUE(pluginFileOf(nullptr).empty());
}

TEST(PluginFile, ResourcesOfAWindowsPluginLieBesideIt)
{
	namespace fs = std::filesystem;
	const fs::path folder = SystemPaths("com.example.resources").cacheDirectory();
	const fs::path file = folder / "Glow.aex";
	fs::remove(folder / "Glow.plugin");
	EXPECT_EQ(resourceBundleOf(file), file);
	fs::create_directory(folder / "Glow.plugin");
	EXPECT_EQ(resourceBundleOf(file), folder / "Glow.plugin");
	EXPECT_EQ(resourceBundleOf(folder / "Glow.plugin"), folder / "Glow.plugin");
	EXPECT_TRUE(resourceBundleOf({}).empty());
}
