// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// What belongs to one applied effect between commands: its name, its objects, its window, and its channel.
#include "FxModel.hpp"
#include "Scripted.hpp"

#include <aegrip/ae/effect/EffectFeature.hpp>
#include <aegrip/ae/features/Channel.hpp>

using namespace fxmodel;

namespace {

struct Counter {
	std::atomic<int> count{0};
};

/*! Notes the names its effects get, and fails when a test says so. */
struct Names final : aegrip::EffectFeature {
	static inline std::vector<std::pair<std::string, std::string>> renamed;
	static inline bool throws;
	void sequenceRenamed(const std::string& from, const aegrip::Instance& instance) const override
	{
		if (throws) {
			throw std::runtime_error("no memory");
		}
		renamed.emplace_back(from, instance.id());
	}
};

class InstanceNames : public scripted::Bridge {};

}  // namespace

TEST_F(InstanceNames, AReopenedEffectTakesItsOwnNameAtTheUsersFirstChange)
{
	Names::renamed.clear();
	Names::throws = false;
	scripted::script.describe = [](aegrip::EffectDescriptor& descriptor) { descriptor.add<Names>(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, scripted::layer());
	ASSERT_EQ(effect.change(scripted::kReset), PF_Err_NONE);
	EXPECT_TRUE(Names::renamed.empty()) << "a new effect has its own name";
	AppliedEffect opened(*plugin, scripted::layer(), effect.save());
	EXPECT_TRUE(Names::renamed.empty());
	Names::throws = true;
	EXPECT_NE(opened.change(scripted::kReset), PF_Err_NONE);
	Names::throws = false;
	ASSERT_EQ(opened.change(scripted::kReset), PF_Err_NONE);
	ASSERT_EQ(Names::renamed.size(), 1u) << "the change that failed left the old name";
	EXPECT_NE(Names::renamed[0].first, Names::renamed[0].second);
	ASSERT_EQ(opened.change(scripted::kReset), PF_Err_NONE);
	EXPECT_EQ(Names::renamed.size(), 1u);
}

TEST_F(FxGripEffect, KeptObjectsOutliveTheCommandAndBelongToOneEffect)
{
	std::vector<Counter*> found;
	script.render = [&](RenderContext& context) { return scale(context); };
	script.snapshot = [&](Effect& effect, RenderSnapshotBuilder&) {
		const auto counter = effect.kept().of<Counter>([] { return std::make_shared<Counter>(); });
		++counter->count;
		found.push_back(counter.get());
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect first(*plugin, layer());
	AppliedEffect second(*plugin, layer());
	ASSERT_EQ(first.render().error, PF_Err_NONE);
	ASSERT_EQ(first.render().error, PF_Err_NONE);
	ASSERT_EQ(second.render().error, PF_Err_NONE);
	ASSERT_EQ(found.size(), 3u);
	EXPECT_EQ(found[0], found[1]);
	EXPECT_NE(found[0], found[2]);
	EXPECT_EQ(found[0]->count, 2);
}

TEST_F(FxGripEffect, TheChannelIsThereForTheEffectThatDeclaresIt)
{
	std::vector<bool> has;
	std::vector<bool> window;
	script.changed = [&](Effect& effect, const ChangeEvent&) {
		has.push_back(effect.channel() != nullptr);
		window.push_back(effect.window().presented());
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(choose(effect, 2), PF_Err_NONE);
	}
	script.manifest.properties["channel"] = Value(true);
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(choose(effect, 2), PF_Err_NONE);
	ASSERT_GE(has.size(), 2u);
	EXPECT_FALSE(has.front());
	EXPECT_TRUE(has.back());
	EXPECT_FALSE(window.back());
}
