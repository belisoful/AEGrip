// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/host/HostProfile.hpp>

#include <gtest/gtest.h>

#include <set>

using namespace aegrip;

namespace {

HostProfile afterEffects()
{
	return HostProfile::forHost(HostProfile::kAfterEffectsId, kOldestAfterEffectsApi);
}

HostProfile premiere()
{
	return HostProfile::forHost(HostProfile::kPremiereProId, {13, 4});
}

}  // namespace

TEST(Quirks, TheTableMatchesTheEnum)
{
	std::set<std::string_view> ids;
	std::size_t index = 0;
	for (const QuirkInfo& info : quirkRegistry()) {
		EXPECT_EQ(static_cast<std::size_t>(info.key), index++);
		EXPECT_TRUE(ids.insert(info.registryId).second) << info.registryId;
		EXPECT_EQ(info.registryId.substr(0, 5) == "Q-AE-", info.app == HostApp::AfterEffects) << info.registryId;
		EXPECT_EQ(info.registryId.substr(0, 7) == "Q-PPRO-", info.app == HostApp::PremierePro) << info.registryId;
		Quirk parsed{};
		ASSERT_TRUE(parseQuirk(info.name, parsed));
		EXPECT_EQ(parsed, info.key);
	}
	EXPECT_EQ(quirkInfo(Quirk::CannotWriteParams).registryId, "Q-PPRO-001");
	Quirk none{};
	EXPECT_FALSE(parseQuirk("NoSuchQuirk", none));
}

TEST(HostProfile, EachHostHasItsOwnQuirksAndTheSharedOnes)
{
	EXPECT_TRUE(afterEffects().has(Quirk::InvisibleNotDynamicInAE));
	EXPECT_FALSE(afterEffects().has(Quirk::InvisibleIsDynamic));
	EXPECT_TRUE(premiere().has(Quirk::InvisibleIsDynamic));
	EXPECT_FALSE(premiere().has(Quirk::InvisibleNotDynamicInAE));
	EXPECT_TRUE(afterEffects().has(Quirk::PopupOneBased));
	EXPECT_TRUE(premiere().has(Quirk::PopupOneBased));
}

TEST(HostProfile, PremiereOffersNoAfterEffectsOnlyCapability)
{
	const HostProfile profile = premiere();
	for (const Capability capability : {Capability::SmartRender, Capability::MultiFrameRendering, Capability::Aegp, Capability::Point3DParameter, Capability::ParameterWrites}) {
		EXPECT_FALSE(profile.supports(capability)) << toString(capability);
		EXPECT_TRUE(afterEffects().supports(capability)) << toString(capability);
	}
	EXPECT_TRUE(profile.supports(Capability::GpuFilter));
}

TEST(HostProfile, AProbedCapabilityDecidesTheQuirkThatStatesIt)
{
	HostProfile profile = premiere();
	EXPECT_TRUE(profile.has(Quirk::CannotWriteParams));
	profile.setCapability(Capability::ParameterWrites, true);
	EXPECT_FALSE(profile.has(Quirk::CannotWriteParams));

	HostProfile engine = afterEffects();
	EXPECT_FALSE(engine.has(Quirk::HeadlessRenderEngine));
	engine.setCapability(Capability::UserInterface, false);
	EXPECT_TRUE(engine.has(Quirk::HeadlessRenderEngine));
}

TEST(HostProfile, AnOverrideWins)
{
	HostProfile profile = afterEffects();
	profile.overrideQuirk(Quirk::CannotWriteParams, true);
	profile.overrideQuirk(Quirk::PopupOneBased, false);
	EXPECT_TRUE(profile.has(Quirk::CannotWriteParams));
	EXPECT_FALSE(profile.has(Quirk::PopupOneBased));
}

TEST(HostProfile, OldAndUnknownHostsAreRefused)
{
	EXPECT_TRUE(afterEffects().checkSupported().ok());
	EXPECT_TRUE(premiere().checkSupported().ok());
	const HostProfile old = HostProfile::forHost(HostProfile::kAfterEffectsId, {13, 26});
	EXPECT_FALSE(old.checkSupported().ok());
	EXPECT_FALSE(old.has(Quirk::MfrClonesSequenceData));
	const HostProfile unknown = HostProfile::forHost(0x01424344, {13, 27});
	EXPECT_FALSE(unknown.checkSupported().ok());
	EXPECT_TRUE(unknown.activeQuirks().empty());
	EXPECT_NE(unknown.describe().find(".BCD"), std::string::npos);
}

TEST(HostProfile, SuitesAreKnownByNameAndVersion)
{
	HostProfile profile = afterEffects();
	profile.addSuite("PF Iterate8 Suite", 2);
	EXPECT_TRUE(profile.hasSuite("PF Iterate8 Suite", 2));
	EXPECT_FALSE(profile.hasSuite("PF Iterate8 Suite", 1));
}

TEST(HostProfile, TheDescriptionNamesTheHostAndItsQuirks)
{
	const std::string text = premiere().describe();
	EXPECT_NE(text.find("Premiere Pro (PrMr)"), std::string::npos);
	EXPECT_NE(text.find("Q-PPRO-001 CannotWriteParams"), std::string::npos);
	EXPECT_EQ(text.find("Q-AE-"), std::string::npos);
}
