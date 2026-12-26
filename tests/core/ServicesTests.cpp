// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/core/Services.hpp>

#include <gtest/gtest.h>

using namespace aegrip;

namespace {

class RecordingLog final : public LogService {
public:
	void log(LogLevel level, std::string_view message) override { lines.emplace_back(level, message); }
	std::vector<std::pair<LogLevel, std::string>> lines;
};

class PlainPaths final : public PathService {
public:
	std::filesystem::path cacheDirectory() override { return "/caches/Glow"; }
	std::filesystem::path userSupportDirectory() override { return "/support/Glow"; }
	std::filesystem::path logDirectory() override { return "/logs"; }
};

}  // namespace

TEST(Services, TheLogShortcutsNameTheirLevel)
{
	RecordingLog log;
	log.debug("a");
	log.info("b");
	log.warning("c");
	log.error("d");
	const std::vector<std::pair<LogLevel, std::string>> expected{
		{LogLevel::Debug, "a"}, {LogLevel::Info, "b"}, {LogLevel::Warning, "c"}, {LogLevel::Error, "d"}};
	EXPECT_EQ(log.lines, expected);
}

TEST(Services, EveryEffectSharesTheDefaultChannelFolder)
{
	PlainPaths paths;
	EXPECT_EQ(paths.channelDirectory(), std::filesystem::path("/support/Channel"));
	EXPECT_FALSE(paths.openUrl("https://example.com"));
	EXPECT_FALSE(paths.reveal("/support"));
}
