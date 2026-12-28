// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Sample.hpp"

#include <gtest/gtest.h>

using namespace sample;

TEST(ParamEdit, AChangeReadsAndWritesByHandle)
{
	const Declared sample = declare();
	const Everything& effect = *sample.effect;
	TableHost host(afterEffects());
	Instance instance = Instance::create(sample.declaration->descriptor().sequenceType);
	ParamChange change(effect.mode.id, instance, sample.declaration->params(), host);
	EXPECT_TRUE(change.is(effect.mode));
	EXPECT_FALSE(change.is(effect.radius));
	EXPECT_EQ(&change.instance(), &instance);
	EXPECT_EQ(change.entry(effect.mode), "hard");
	EXPECT_TRUE(change.setEntry(effect.mode, "soft").ok());
	EXPECT_EQ(change.value(effect.mode), 1);
	EXPECT_EQ(host.changed, 4);
	EXPECT_FALSE(change.setEntry(effect.mode, "none").ok());
	EXPECT_TRUE(change.set(effect.radius, 9999).ok());
	EXPECT_EQ(change.value(effect.radius), 1000);
	EXPECT_TRUE(change.set(effect.gradient, Gradient{2, 3}).ok());
	EXPECT_EQ(change.value(effect.gradient), (Gradient{2, 3}));
	EXPECT_TRUE(change.set(effect.target, Point3D{1, 2, 3}).ok());
}

TEST(ParamEdit, AWriteIsRefusedWhereTheHostDropsIt)
{
	const Declared sample = declare();
	TableHost host(premiere());
	ParamWriter writer(sample.declaration->params(), host);
	const Error error = writer.set(sample.effect->radius, 5);
	EXPECT_EQ(error.code(), ErrorCode::MissingHostFeature);
	EXPECT_EQ(host.changed, -1);
	EXPECT_EQ(writer.value(sample.effect->radius), 10);
}

TEST(ParamEdit, AParameterTheHostLacksGivesItsDefault)
{
	const Declared sample = declare();
	TableHost host(premiere());
	const ParamReader reader(sample.declaration->params(), host);
	EXPECT_EQ(reader.value(sample.effect->target), (Point3D{100, 50, 0}));
	EXPECT_TRUE(host.reads.empty());
}

TEST(ParamEdit, APopupPlaceWithoutAnEntryReadsAsTheDefaultEntry)
{
	const Declared sample = declare();
	TableHost host(afterEffects());
	ParamWriter writer(sample.declaration->params(), host);
	for (const int place : {-1, 0, 100}) {
		host.values[sample.effect->mode.id] = {Value(place), nullptr};
		EXPECT_EQ(writer.entry(sample.effect->mode), "hard") << place;
		EXPECT_FALSE(writer.set(sample.effect->mode, place).ok()) << "a write still names the mistake";
	}
}

TEST(ParamEdit, AHostFailureAndAnUnknownHandleThrow)
{
	const Declared sample = declare();
	TableHost host(afterEffects());
	const ParamReader reader(sample.declaration->params(), host);
	EXPECT_THROW((void)reader.value(AngleParam{500}), AEGripException);
	host.readError = Error::make(ErrorCode::HostCall, "x", "y");
	EXPECT_THROW((void)reader.value(sample.effect->radius), AEGripException);
}

TEST(ParamEdit, AppearanceFollowsWhatTheHostShows)
{
	const Declared sample = declare();
	const Everything& effect = *sample.effect;
	TableHost ae(afterEffects());
	ParamAppearance full(sample.declaration->params(), ae);
	EXPECT_TRUE(full.setHidden(effect.radius, true).ok());
	EXPECT_TRUE(full.setEnabled(effect.count, false).ok());
	EXPECT_EQ(ae.changed, 2);
	EXPECT_TRUE(full.setName(effect.radius, "Size").ok());
	EXPECT_FALSE(full.setName(effect.radius, std::string(32, 'x')).ok());

	TableHost ppro(premiere());
	ParamAppearance less(sample.declaration->params(), ppro);
	EXPECT_TRUE(less.setHidden(effect.radius, true).ok());
	EXPECT_EQ(ppro.changed, 1);
	EXPECT_TRUE(less.setHidden(effect.target, false).ok());
	EXPECT_EQ(ppro.changed, 1) << "a placeholder stays hidden";
	EXPECT_FALSE(less.setEnabled(effect.radius, false).ok());
	EXPECT_FALSE(less.setName(effect.radius, "Size").ok());
}
