// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/core/Uuid.hpp>

#include <gtest/gtest.h>

#include <mutex>
#include <set>
#include <thread>
#include <vector>

using namespace aegrip;

TEST(Uuid, HasTheVersion4Form)
{
	const std::string uuid = makeUuid();
	ASSERT_EQ(uuid.size(), 36u);
	for (std::size_t i = 0; i < uuid.size(); ++i) {
		if (i == 8 || i == 13 || i == 18 || i == 23) {
			EXPECT_EQ(uuid[i], '-');
		} else {
			EXPECT_NE(std::string("0123456789ABCDEF").find(uuid[i]), std::string::npos) << uuid;
		}
	}
	EXPECT_EQ(uuid[14], '4');
	EXPECT_NE(std::string("89AB").find(uuid[19]), std::string::npos) << uuid;
}

TEST(Uuid, DiffersAcrossThreads)
{
	std::mutex mutex;
	std::set<std::string> seen;
	std::vector<std::thread> threads;
	for (int t = 0; t < 8; ++t) {
		threads.emplace_back([&] {
			for (int i = 0; i < 200; ++i) {
				const std::string uuid = makeUuid();
				const std::lock_guard<std::mutex> lock(mutex);
				seen.insert(uuid);
			}
		});
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(seen.size(), 1600u);
}
