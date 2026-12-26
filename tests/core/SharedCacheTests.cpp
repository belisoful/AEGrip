// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/core/SharedCache.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace aegrip;

namespace {

Sha256Digest key(char c)
{
	return sha256(Bytes{static_cast<std::uint8_t>(c)});
}

/*! A computation that counts its runs. */
auto counted(std::atomic<int>& runs, int result, std::size_t bytes = 1)
{
	return [&runs, result, bytes]() -> Result<Computed<int>> {
		++runs;
		return Computed<int>{std::make_shared<const int>(result), bytes};
	};
}

}  // namespace

TEST(SharedCache, OneComputationServesEveryThread)
{
	SharedCache cache;
	std::atomic<int> runs{0};
	std::atomic<int> right{0};
	std::vector<std::thread> threads;
	for (int i = 0; i < 8; ++i) {
		threads.emplace_back([&] {
			const auto got = cache.get<int>("a", key('x'), [&]() -> Result<Computed<int>> {
				std::this_thread::sleep_for(std::chrono::milliseconds(20));
				return counted(runs, 7)();
			});
			right += got.ok() && *got.value() == 7 ? 1 : 0;
		});
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(runs, 1);
	EXPECT_EQ(right, 8);
}

TEST(SharedCache, OwnerInputsAndTypeSeparateEntries)
{
	SharedCache cache;
	std::atomic<int> runs{0};
	EXPECT_EQ(*cache.get<int>("a", key('x'), counted(runs, 1)).value(), 1);
	EXPECT_EQ(*cache.get<int>("b", key('x'), counted(runs, 2)).value(), 2);
	EXPECT_EQ(*cache.get<int>("a", key('y'), counted(runs, 3)).value(), 3);
	const auto text = cache.get<std::string>("a", key('x'), []() -> Result<Computed<std::string>> {
		return Computed<std::string>{std::make_shared<const std::string>("s"), 1};
	});
	EXPECT_EQ(*text.value(), "s");
	EXPECT_EQ(*cache.get<int>("a", key('x'), counted(runs, 9)).value(), 1);
	EXPECT_EQ(runs, 3);
	EXPECT_EQ(cache.bytes(), 4U);
}

TEST(SharedCache, AFailureIsNotStored)
{
	SharedCache cache;
	std::atomic<int> runs{0};
	const auto failed = cache.get<int>("a", key('x'), []() -> Result<Computed<int>> { return Error::cancelled(); });
	EXPECT_TRUE(failed.error().isCancellation());
	EXPECT_THROW((void)cache.get<int>("a", key('x'), []() -> Result<Computed<int>> { throw std::runtime_error("x"); }), std::runtime_error);
	EXPECT_EQ(*cache.get<int>("a", key('x'), counted(runs, 4)).value(), 4);
}

TEST(SharedCache, AWaitingThreadComputesWhenTheFirstIsCancelled)
{
	SharedCache cache;
	std::atomic<int> runs{0};
	std::atomic<bool> started{false};
	std::thread first([&] {
		(void)cache.get<int>("a", key('x'), [&]() -> Result<Computed<int>> {
			started = true;
			std::this_thread::sleep_for(std::chrono::milliseconds(30));
			return Error::cancelled();
		});
	});
	while (!started) {
		std::this_thread::yield();
	}
	const auto second = cache.get<int>("a", key('x'), counted(runs, 5));
	first.join();
	ASSERT_TRUE(second.ok());
	EXPECT_EQ(*second.value(), 5);
}

TEST(SharedCache, TheBudgetDropsTheLeastRecentlyUsed)
{
	SharedCache cache(100);
	std::atomic<int> runs{0};
	const auto a = cache.get<int>("a", key('a'), counted(runs, 1, 40)).value();
	(void)cache.get<int>("a", key('b'), counted(runs, 2, 40));
	(void)cache.get<int>("a", key('a'), counted(runs, 1, 40));
	(void)cache.get<int>("a", key('c'), counted(runs, 3, 40));
	EXPECT_EQ(cache.bytes(), 80U);
	EXPECT_EQ(runs, 3);
	(void)cache.get<int>("a", key('a'), counted(runs, 1, 40));
	EXPECT_EQ(runs, 3);
	(void)cache.get<int>("a", key('b'), counted(runs, 2, 40));
	EXPECT_EQ(runs, 4);
	cache.setBudget(0);
	EXPECT_EQ(cache.bytes(), 0U);
	EXPECT_EQ(*a, 1);
}

TEST(SharedCache, ThreadsShareAResultAboveTheBudget)
{
	SharedCache cache(10);
	std::atomic<int> runs{0};
	std::atomic<int> right{0};
	std::vector<std::thread> threads;
	for (int i = 0; i < 4; ++i) {
		threads.emplace_back([&] { right += *cache.get<int>("a", key('x'), counted(runs, 7, 50)).value() == 7 ? 1 : 0; });
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(right, 4);
	EXPECT_EQ(cache.bytes(), 0U);
}

TEST(SharedCache, PurgeDropsOneOwner)
{
	SharedCache cache;
	std::atomic<int> runs{0};
	(void)cache.get<int>("a", key('x'), counted(runs, 1));
	(void)cache.get<int>("b", key('x'), counted(runs, 2));
	cache.purge("a");
	EXPECT_EQ(cache.bytes(), 1U);
	(void)cache.get<int>("b", key('x'), counted(runs, 2));
	EXPECT_EQ(runs, 2);
	cache.clear();
	EXPECT_EQ(cache.bytes(), 0U);
}
