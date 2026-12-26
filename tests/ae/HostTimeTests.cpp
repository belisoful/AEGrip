// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/effect/HostTime.hpp>

#include <gtest/gtest.h>

#include <limits>

using namespace aegrip;

namespace {
constexpr std::int64_t kTicks = 254016000000;  // Premiere Pro's ticks per second.
constexpr Rational kNtsc{30000, 1001};
constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
}  // namespace

TEST(HostTime, EqualTimesOverDifferentScalesAreEqual)
{
	EXPECT_EQ(HostTime(1, 2), HostTime(2, 4));
	EXPECT_EQ(HostTime(-3, 6), HostTime(-1, 2));
	EXPECT_LT(HostTime(1, 3), HostTime(1, 2));
	EXPECT_LT(HostTime(-1, 2), HostTime(-1, 3));
	EXPECT_LT(HostTime(-1, 2), HostTime(0, 5));
}

TEST(HostTime, ComparisonIsExactAtTheIntegerLimits)
{
	EXPECT_LT(HostTime(kMax - 1, kMax), HostTime(1, 1));
	EXPECT_LT(HostTime(kMax - 2, kMax - 1), HostTime(kMax - 1, kMax));
	EXPECT_LT(HostTime(kMin, 1), HostTime(kMin + 1, 1));
	EXPECT_EQ(HostTime(kMin, 2), HostTime(kMin / 2, 1));
}

TEST(HostTime, FramesAreExactAtNtscRates)
{
	for (const std::int64_t frame : {0L, 1L, 107892L, 2589407L, -1L, -30L}) {
		const auto start = HostTime::ofFrame(frame, kNtsc);
		ASSERT_TRUE(start);
		EXPECT_EQ(start->frameIndex(kNtsc), frame);
		const auto ticks = start->atScale(kTicks);
		ASSERT_TRUE(ticks) << frame;
		EXPECT_EQ(*ticks, *start);
		EXPECT_EQ(ticks->frameIndex(kNtsc), frame);
		EXPECT_EQ(HostTime(ticks->value() - 1, kTicks).frameIndex(kNtsc), frame - 1);
	}
}

TEST(HostTime, AScaleThatCannotHoldTheTimeGivesNothing)
{
	EXPECT_FALSE(HostTime(1, 3).atScale(100));
	EXPECT_EQ(HostTime(1, 4).atScale(100)->value(), 25);
	EXPECT_FALSE(HostTime(kMax, 1).atScale(2));
	EXPECT_FALSE(HostTime(1, 1).atScale(0));
	EXPECT_EQ(HostTime(kMin, 2).atScale(1)->value(), kMin / 2);
}

TEST(HostTime, BadRatesAndExtremeTimesReturn)
{
	EXPECT_FALSE(HostTime::ofFrame(5, {0, 1}));
	EXPECT_FALSE(HostTime::ofFrame(kMax, kNtsc));
	EXPECT_EQ(HostTime(5, 1).frameIndex({0, 1}), 0);
	EXPECT_GT(HostTime(kMax, 1).frameIndex({60, 1}), 0);
	EXPECT_LT(HostTime(kMin, 1).frameIndex({60, 1}), 0);
	EXPECT_EQ(HostTime(7, 0).scale(), 1);
}

TEST(HostTime, FramesHoldAFraction)
{
	EXPECT_DOUBLE_EQ(HostTime(1, 48).frames({24, 1}), 0.5);
	EXPECT_EQ(HostTime(1, 48).frameIndex({24, 1}), 0);
	EXPECT_EQ(HostTime(-1, 48).frameIndex({24, 1}), -1);
}
