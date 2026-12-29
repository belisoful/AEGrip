// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The native features against a host that answers from a table.
#include "Panel.hpp"

#include <aegrip/ae/features/About.hpp>
#include <aegrip/ae/features/Debug.hpp>
#include <aegrip/ae/features/FontMenu.hpp>
#include <aegrip/ae/features/InstanceTracker.hpp>
#include <aegrip/ae/features/Licensing.hpp>
#include <aegrip/ae/features/Localization.hpp>
#include <aegrip/ae/features/Versioning.hpp>
#include <aegrip/ae/features/Visibility.hpp>
#include <aegrip/core/FontCatalog.hpp>
#include <aegrip/core/LicensingProviders.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <future>
#include <thread>

using namespace sample;

namespace {

std::shared_ptr<const RenderSnapshot> snapshotOf(const EffectDeclaration& effect, PreRenderHost& host)
{
	RenderInfo info;
	info.time = *HostTime::ofFrame(12, info.frameRate);
	info.requested = {0, 0, 200, 100};
	info.layerWidth = 200;
	info.layerHeight = 100;
	const auto made = PreRender::run(effect, Instance::create(nullptr), info, host);
	EXPECT_TRUE(made.ok());
	return made.ok() ? made.value() : nullptr;
}

/*! Remembers the links it was asked to open. */
class Links final : public PathService {
public:
	std::filesystem::path cacheDirectory() override { return {}; }
	std::filesystem::path userSupportDirectory() override { return {}; }
	std::filesystem::path logDirectory() override { return {}; }
	bool openUrl(std::string_view url) override
	{
		asked.emplace_back(url);
		return url == works;
	}
	bool reveal(const std::filesystem::path& path) override
	{
		revealed = path;
		return true;
	}
	std::vector<std::string> asked;
	std::filesystem::path revealed;
	std::string works;
};

ParamValue number(double value)
{
	return {Value(value), nullptr};
}

ParamValue stateValue(InstanceState state)
{
	return {{}, std::make_shared<const InstanceState>(std::move(state))};
}

InstanceState stateIn(TableHost& host)
{
	return *static_cast<const InstanceState*>(host.values.at(kInstanceState.id).arbitrary.get());
}

}  // namespace

// ---- order ------------------------------------------------------------------------------------------

TEST(Features, RunByPriorityAroundTheEffect)
{
	struct Named final : EffectFeature {
		Named(int priority, std::string name, std::vector<std::string>& log) : order(priority), label(std::move(name)), calls(log) {}
		int priority() const noexcept override { return order; }
		Error sequenceCreated(Instance&) const override
		{
			calls.push_back(label);
			return Error::none();
		}
		void sequenceDestroyed(const Instance&) const override { calls.push_back("-" + label); }
		int order;
		std::string label;
		std::vector<std::string>& calls;
	};
	std::vector<std::string> log;
	const auto effect = plain([&](EffectDescriptor& descriptor) {
		descriptor.add<Named>(20, "last", log);
		descriptor.add<Named>(-20, "first", log);
		descriptor.add<Named>(20, "after last", log);
	});
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	effect->sequenceDestroyed(instance);
	EXPECT_EQ(log, (std::vector<std::string>{"first", "last", "after last", "-after last", "-last", "-first"}));
}

// ---- menus ------------------------------------------------------------------------------------------

TEST(AboutFeature, OpensTheFirstLinkThatWorksAndReturnsToItsTitle)
{
	auto links = std::make_shared<Links>();
	links->works = "https://b.example";
	AboutMenu menu;
	menu.mainText = "Plain 1.0";
	menu.entries.push_back({AboutEntry::Kind::Link, "Help", "https://a.example", {"https://b.example", "https://c.example"}, {}});
	menu.entries.push_back({AboutEntry::Kind::Separator, {}, {}, {}, {}});
	menu.entries.push_back({AboutEntry::Kind::Dialog, "Credits", {}, {}, "Written here."});
	const auto effect = plain([&](EffectDescriptor& descriptor) { descriptor.add<About>(menu, links); });
	const ParamSpec& spec = *effect->params().find(kParameterIdAboutMenu);
	ASSERT_EQ(spec.entries.size(), 4u);
	EXPECT_EQ(spec.entries[0].label, "Plain 1.0");
	EXPECT_TRUE(spec.entries[2].isSeparator());
	EXPECT_EQ(spec.entries[3].label, "Credits...");

	TableHost host(afterEffects());
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(pick(*effect, host, kParameterIdAboutMenu, "row1", instance));
	EXPECT_EQ(links->asked, (std::vector<std::string>{"https://a.example", "https://b.example"}));
	EXPECT_EQ(host.values[kParameterIdAboutMenu].value.toInt(), 1);
	EXPECT_TRUE(host.message.empty());

	ASSERT_FALSE(pick(*effect, host, kParameterIdAboutMenu, "row3", instance));
	EXPECT_EQ(host.message, "Written here.");

	links->works.clear();
	ASSERT_FALSE(pick(*effect, host, kParameterIdAboutMenu, "row1", instance));
	EXPECT_EQ(host.message, "Help: https://a.example");
}

// ---- visibility -------------------------------------------------------------------------------------

namespace {

std::shared_ptr<const EffectDeclaration> ruled(std::vector<VisibilityRule> rules, std::shared_ptr<Visibility>* out = nullptr)
{
	return plain(
		[&](EffectDescriptor& descriptor) {
			Visibility& feature = descriptor.add<Visibility>(rules);
			descriptor.add<Debug>();
			if (out != nullptr) {
				*out = std::static_pointer_cast<Visibility>(descriptor.features.front());
				EXPECT_EQ(out->get(), &feature);
			}
		},
		[](ParamDeclarations& params) {
			params.popup(1, "Mode", {{"soft", "Soft"}, {"hard", "Hard"}}).key("mode");
			params.floatSlider(2, "Amount").key("amount").range(0, 10);
			params.checkbox(3, "Edge").key("edge");
			params.floatSlider(4, "Secret").key("secret").hidden();
		});
}

}  // namespace

TEST(FontMenuFeature, KeepsTheNameOfThePickedFamily)
{
	FontMenu* font = nullptr;
	const auto declared = [&](FontMenuSpec spec) {
		return plain([&font, spec](EffectDescriptor& descriptor) { font = &descriptor.add<FontMenu>(spec); }, [&font](ParamDeclarations& params) { font->declare(params); });
	};
	EXPECT_EQ(declared({.id = 5, .familyId = 6, .family = "A|B", .families = {"(-C"}})->params().find(5)->entries, (std::vector<PopupEntry>{{"A|B", "A/B"}, {"(-C", " (-C"}})) << "a name that Adobe would read as a mark";
	const auto effect = declared({.id = 5, .familyId = 6, .family = "Missing Sans", .families = {"Alpha", "Beta"}});
	const ParamSpec* menu = effect->params().find(5);
	ASSERT_NE(menu, nullptr);
	EXPECT_EQ(menu->entries.size(), 3u) << "the family of a new effect is listed in any case";
	EXPECT_TRUE(effect->params().find(6)->hidden);

	PanelHost host(afterEffects());
	EXPECT_EQ(font->family(ParamReader(effect->params(), host)), "Missing Sans");
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(pick(*effect, host, 5, "Beta", instance));
	EXPECT_EQ(font->family(ParamReader(effect->params(), host)), "Beta");
	host.values[5] = {Value(effect->params().find(5)->entryIndex("Alpha")), nullptr};
	EXPECT_EQ(font->family(ParamReader(effect->params(), host)), "Beta") << "the place names another font on another machine";

	PanelHost sequence(premiere());
	ASSERT_FALSE(pick(*effect, sequence, 5, "Beta", instance));
	EXPECT_EQ(sequence.values.count(6), 0u) << "Premiere Pro keeps no written value (Q-PPRO-001)";
	EXPECT_EQ(font->family(ParamReader(effect->params(), sequence)), "Beta");

	const auto system = declared({.id = 5, .familyId = 6});
	EXPECT_GE(system->params().find(5)->entries.size(), systemFontFamilies().size());
}

TEST(VisibilityFeature, AppliesItsRulesToTheCurrentValues)
{
	const auto effect = ruled({{2, "mode == 'hard'", ""}, {3, "", "amount > 5"}});
	EXPECT_TRUE(effect->descriptor().updatesParameterUI);
	EXPECT_TRUE(effect->params().find(1)->notifies);
	EXPECT_TRUE(effect->params().find(2)->notifies);
	EXPECT_FALSE(effect->params().find(3)->notifies);

	const Instance instance = Instance::create(nullptr);
	PanelHost host(afterEffects());
	refresh(*effect, host, instance);
	EXPECT_TRUE(host.hiddenStates.at(2));
	EXPECT_FALSE(host.enabledStates.at(3));

	host.values[1] = {Value(2), nullptr};
	host.values[2] = number(7);
	refresh(*effect, host, instance);
	EXPECT_FALSE(host.hiddenStates.at(2));
	EXPECT_TRUE(host.enabledStates.at(3));
}

TEST(VisibilityFeature, IgnoresARuleThatDoesNotParse)
{
	std::shared_ptr<Visibility> feature;
	const auto effect = ruled({{2, "mode ==", ""}, {3, "mode == 'soft'", ""}}, &feature);
	EXPECT_EQ(feature->problems().size(), 1u);
	PanelHost host(afterEffects());
	refresh(*effect, host, Instance::create(nullptr));
	EXPECT_EQ(host.hiddenStates.count(2), 0u);
	EXPECT_FALSE(host.hiddenStates.at(3));
}

TEST(VisibilityFeature, LeavesParametersEnabledWhereTheHostShowsNoDisabledState)
{
	const auto effect = ruled({{3, "mode == 'hard'", "amount > 5"}});
	PanelHost host(premiere());
	refresh(*effect, host, Instance::create(nullptr));
	EXPECT_TRUE(host.hiddenStates.at(3));
	EXPECT_TRUE(host.enabledStates.empty());
}

// ---- debug ------------------------------------------------------------------------------------------

TEST(DebugFeature, RevealsWhatRulesAndDeclarationsHideAndHidesItAgain)
{
	const auto effect = ruled({{2, "mode == 'hard'", ""}});
	PanelHost host(afterEffects());
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(pick(*effect, host, kParameterIdDebugMenu, "reveal", instance));
	refresh(*effect, host, instance);
	EXPECT_FALSE(host.hiddenStates.at(2));
	EXPECT_FALSE(host.hiddenStates.at(4));
	EXPECT_EQ(host.hiddenStates.count(kParameterIdDebugMenu), 0u);

	const Instance other = Instance::create(nullptr);
	PanelHost otherHost(afterEffects());
	refresh(*effect, otherHost, other);
	EXPECT_TRUE(otherHost.hiddenStates.at(2));

	ASSERT_FALSE(pick(*effect, host, kParameterIdDebugMenu, "hide", instance));
	refresh(*effect, host, instance);
	EXPECT_TRUE(host.hiddenStates.at(2));
	EXPECT_TRUE(host.hiddenStates.at(4));
}

// ---- localization -----------------------------------------------------------------------------------

TEST(LocalizationFeature, TranslatesNamesLabelsAndEntriesAndCutsALongName)
{
	StringTable table;
	table.set("Mode", "Modus");
	table.set("Soft", "Weich");
	table.set("On", "Ein");
	table.set("Amount", "Vierunddreißig Zeichen lange Größe");
	const auto effect = plain([&](EffectDescriptor& descriptor) { descriptor.add<Localization>(table); },
		[](ParamDeclarations& params) {
			params.popup(1, "Mode", {{"soft", "Soft"}, {"hard", "Hard"}});
			params.checkbox(2, "Edge").label("On");
			params.floatSlider(3, "Amount");
		});
	EXPECT_EQ(effect->params().find(1)->name, "Modus");
	EXPECT_EQ(effect->params().find(1)->entries[0].label, "Weich");
	EXPECT_EQ(effect->params().find(1)->entries[0].key, "soft");
	EXPECT_EQ(effect->params().find(1)->entries[1].label, "Hard");
	EXPECT_EQ(effect->params().find(2)->name, "Edge");
	EXPECT_EQ(effect->params().find(2)->label, "Ein");
	EXPECT_LE(effect->params().find(3)->name.size(), 31u);
}

TEST(LocalizationFeature, ACutNameFindsItsTranslation)
{
	StringTable table;
	table.set("Preserve Luminosity of Highlights", "Lichter erhalten");
	table.set("Preserve Luminosity of the Shadows", "Schatten erhalten");
	table.set("Preserve Luminosity of the Shadow Side", "Schattenseite erhalten");
	const auto effect = plain([&](EffectDescriptor& descriptor) { descriptor.add<Localization>(table); },
		[](ParamDeclarations& params) {
			params.floatSlider(1, "Preserve Luminosity of Highligh");
			params.floatSlider(2, "Preserve Luminosity of the Shad");
			params.button(3, "Preserve Luminosity of Highligh").label("Preserve Luminosity of Highligh");
		});
	EXPECT_EQ(effect->params().find(1)->name, "Lichter erhalten");
	EXPECT_EQ(effect->params().find(2)->name, "Preserve Luminosity of the Shad") << "two texts start like this";
	EXPECT_EQ(effect->params().find(3)->label, "Lichter erhalten");
}

TEST(LocalizationFeature, ATranslatedEntryIsOneRowOfTheMenu)
{
	StringTable table;
	table.set("Soft", "Weich | Zart");
	table.set("Hard/Sharp", "(- Hart");
	table.set("Off", "");
	const auto effect = plain([&](EffectDescriptor& descriptor) { descriptor.add<Localization>(table); },
		[](ParamDeclarations& params) { params.popup(1, "Mode", {{"soft", "Soft"}, {"hard", "Hard/Sharp"}, PopupEntry::separator(), {"off", "Off"}}); });
	ASSERT_NE(effect, nullptr);
	const std::vector<PopupEntry>& entries = effect->params().find(1)->entries;
	EXPECT_EQ(entries[0].label, "Weich / Zart");
	EXPECT_EQ(entries[1].label, " (- Hart");
	EXPECT_TRUE(entries[2].isSeparator());
	EXPECT_EQ(entries[3].label, "Off");
}

// ---- instance tracker -------------------------------------------------------------------------------

TEST(InstanceTrackerFeature, CountsTheCopiesOfAnEffectOnce)
{
	InstanceTracker* tracker = nullptr;
	const auto effect = plain([&](EffectDescriptor& descriptor) { tracker = &descriptor.add<InstanceTracker>(); });
	Instance instance = Instance::create(nullptr);
	Instance copy = Instance::restore(instance.flatten(), nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	ASSERT_FALSE(effect->sequenceRestored(copy));
	EXPECT_EQ(tracker->instances(), std::vector<std::string>{instance.id()});
	effect->sequenceDestroyed(copy);
	EXPECT_EQ(tracker->instances().size(), 1u);
	effect->sequenceDestroyed(instance);
	EXPECT_TRUE(tracker->instances().empty());
}

// ---- versioning -------------------------------------------------------------------------------------

namespace {

/*! Schema 2 moved "Old" to "New", and doubles "Gain" from any older release. */
std::shared_ptr<const EffectDeclaration> versioned(Versioning::Migrate migrate = {})
{
	return plain(
		[&](EffectDescriptor& descriptor) { descriptor.add<Versioning>(StoredVersion{2, {2, 0, 0}}, std::vector<SchemaMoves>{{1, {{1, 2}}}}, migrate); },
		[](ParamDeclarations& params) {
			params.floatSlider(1, "Old").defaultValue(5.0).hidden();
			params.floatSlider(2, "New").defaultValue(5.0);
			params.floatSlider(3, "Gain").defaultValue(1.0);
		});
}

Error doubleGain(const StoredVersion&, const StoredVersion&, MigrationValues& values)
{
	return values.write(3, number(values.read(3).value.toDouble() * 2));
}

InstanceState appliedWith(StoredVersion version)
{
	InstanceState state;
	state.entries[std::string(Versioning::kStateKey)] = Versioning::encode(version);
	return state;
}

}  // namespace

TEST(VersioningFeature, TheRecordRoundTripsAndDamageReadsAsSchemaZero)
{
	const StoredVersion version{7, {1, 2, 3}};
	EXPECT_EQ(Versioning::decode(Versioning::encode(version)), version);
	Bytes cut = Versioning::encode(version);
	cut.pop_back();
	EXPECT_FALSE(Versioning::decode(cut));
	InstanceState state;
	state.entries[std::string(Versioning::kStateKey)] = cut;
	EXPECT_EQ(Versioning::versionIn(state), StoredVersion{});
}

TEST(VersioningFeature, ANewEffectIsCurrentAndAProjectWithoutTheStateIsSchemaZero)
{
	const auto effect = versioned();
	const ParamSpec& spec = *effect->params().find(kInstanceState.id);
	EXPECT_EQ(Versioning::versionIn(*static_cast<const InstanceState*>(spec.arbitrary->make().get())), (StoredVersion{2, {2, 0, 0}}));
	ASSERT_TRUE(spec.oldProjectValue);
	EXPECT_EQ(Versioning::versionIn(*static_cast<const InstanceState*>(spec.oldProjectValue->arbitrary.get())), StoredVersion{});
}

TEST(VersioningFeature, ARenderOfAnOldProjectSeesTheMovedValues)
{
	const auto effect = versioned(&doubleGain);
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.values[3] = number(3);
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(2).value.toDouble(), 5);

	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	const auto snapshot = snapshotOf(*effect, host);
	EXPECT_EQ(snapshot->valueOf(2).value.toDouble(), 40);
	EXPECT_EQ(snapshot->valueOf(3).value.toDouble(), 6);
	EXPECT_EQ(host.values.count(2), 0u) << "a render writes nothing to the project";
}

TEST(VersioningFeature, TheFirstEditWritesTheValuesOnceAndTheNewRecord)
{
	const auto effect = versioned(&doubleGain);
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.values[3] = number(3);
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	ASSERT_FALSE(change(*effect, host, 1));
	EXPECT_EQ(host.values[2].value.toDouble(), 40);
	EXPECT_EQ(host.values[3].value.toDouble(), 6);
	EXPECT_EQ(Versioning::versionIn(stateIn(host)), (StoredVersion{2, {2, 0, 0}}));
	ASSERT_FALSE(change(*effect, host, 1));
	EXPECT_EQ(host.values[3].value.toDouble(), 6);
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 6);
}

TEST(VersioningFeature, TheValueTheUserSetWins)
{
	const auto effect = versioned(&doubleGain);
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.values[3] = number(9);
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	ASSERT_FALSE(change(*effect, host, 3));
	EXPECT_EQ(host.values[3].value.toDouble(), 9);
	EXPECT_EQ(host.values[2].value.toDouble(), 40);
}

TEST(VersioningFeature, AKeyframedSourceStaysPendingUntilTheUserSetsTheNewParameter)
{
	const auto effect = versioned();
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.keys[1] = {HostTime(0, 24), HostTime(24, 24)};
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	ASSERT_FALSE(change(*effect, host, 3));
	EXPECT_EQ(host.values.count(2), 0u);
	EXPECT_EQ(Versioning::versionIn(stateIn(host)).schema, 2u);
	host.values[1] = number(70);
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(2).value.toDouble(), 70);

	host.values[2] = number(5);
	ASSERT_FALSE(change(*effect, host, 2));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(2).value.toDouble(), 5);
}

TEST(VersioningFeature, TwoMovesInARowWaitTogetherForKeyframes)
{
	const auto effect = plain([](EffectDescriptor& descriptor) { descriptor.add<Versioning>(StoredVersion{3, {3, 0, 0}}, std::vector<SchemaMoves>{{1, {{1, 2}}}, {2, {{2, 3}}}}); },
		[](ParamDeclarations& params) {
			params.floatSlider(1, "First").defaultValue(5.0).hidden();
			params.floatSlider(2, "Second").defaultValue(5.0).hidden();
			params.floatSlider(3, "Third").defaultValue(6.0);
			params.floatSlider(4, "Other");
		});
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.keys[1] = {HostTime(0, 24), HostTime(24, 24)};
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 40);
	ASSERT_FALSE(change(*effect, host, 4));
	EXPECT_EQ(host.values.count(3), 0u);
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 40);
}

TEST(VersioningFeature, AMoveThatWaitsInTheProjectComesBeforeTheNextReleasesMoves)
{
	const auto old = versioned();
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.keys[1] = {HostTime(0, 24), HostTime(24, 24)};
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	ASSERT_FALSE(change(*old, host, 3));
	const auto next = plain([](EffectDescriptor& descriptor) { descriptor.add<Versioning>(StoredVersion{3, {3, 0, 0}}, std::vector<SchemaMoves>{{1, {{1, 2}}}, {2, {{2, 4}}}}); },
		[](ParamDeclarations& params) {
			params.floatSlider(1, "Old").defaultValue(5.0).hidden();
			params.floatSlider(2, "New").defaultValue(5.0).hidden();
			params.floatSlider(3, "Gain").defaultValue(1.0);
			params.floatSlider(4, "Newest").defaultValue(5.0);
		});
	EXPECT_EQ(snapshotOf(*next, host)->valueOf(4).value.toDouble(), 40);
	ASSERT_FALSE(change(*next, host, 3));
	EXPECT_EQ(snapshotOf(*next, host)->valueOf(4).value.toDouble(), 40);
}

TEST(VersioningFeature, AMigrationWaitsWhileAParameterItUsesHasKeyframes)
{
	const auto effect = versioned(&doubleGain);
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.values[3] = number(3);
	host.keys[3] = {HostTime(0, 24), HostTime(24, 24)};
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	ASSERT_FALSE(change(*effect, host, 1));
	EXPECT_EQ(host.values[3].value.toDouble(), 3);
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 6);
	host.values[3] = number(4);
	ASSERT_FALSE(change(*effect, host, 3));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 8) << "beside keys in the old form";

	host.values[2] = number(5);
	ASSERT_FALSE(change(*effect, host, 2));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(2).value.toDouble(), 5) << "the user's own value, also at the default";

	host.keys.clear();
	ASSERT_FALSE(change(*effect, host, 1));
	EXPECT_EQ(Versioning::versionIn(stateIn(host)).schema, 2u);
	EXPECT_EQ(host.values[3].value.toDouble(), 8);
	EXPECT_EQ(host.values[2].value.toDouble(), 5);
	EXPECT_EQ(stateIn(host).find(Versioning::kHeldKey), nullptr);
}

TEST(VersioningFeature, AParameterTheUserAnimatesWhileAMigrationWaitsKeepsItsKeys)
{
	const auto effect = versioned([](const StoredVersion& from, const StoredVersion& to, MigrationValues& values) {
		if (Error error = values.write(3, number(values.read(1).value.toDouble()))) {
			return error;
		}
		return doubleGain(from, to, values);
	});
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.keys[1] = {HostTime(0, 24), HostTime(24, 24)};
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	ASSERT_FALSE(change(*effect, host, 1));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 80);
	host.values[3] = number(9);
	host.keys[3] = {HostTime(0, 24), HostTime(24, 24)};
	ASSERT_FALSE(change(*effect, host, 3));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 9);
}

TEST(VersioningFeature, AControlsFirstWriteBringsTheEffectForward)
{
	const auto effect = versioned(&doubleGain);
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.values[3] = number(3);
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	ParamWriter params(effect->params(), host);
	ASSERT_FALSE(effect->controlWrites(3, params));
	ASSERT_FALSE(params.write(3, number(9)));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 9);
	EXPECT_EQ(host.values[2].value.toDouble(), 40);
}

TEST(VersioningFeature, ADefaultIsRecognizedInAdobesNumbers)
{
	const auto effect = plain([](EffectDescriptor& descriptor) { descriptor.add<Versioning>(StoredVersion{2, {2, 0, 0}}, std::vector<SchemaMoves>{{1, {{1, 2}, {3, 4}}}}); },
		[](ParamDeclarations& params) {
			params.angle(1, "Old turn").hidden();
			params.angle(2, "Turn").defaultValue(1.1);
			params.point(3, "Old place").hidden();
			params.point(4, "Place").defaultValue(Point2D{50, 50});
		});
	TableHost host(afterEffects());
	host.values[1] = number(45);
	host.values[2] = number(72089 / 65536.0);
	host.values[3] = {Value(Point2D{5, 6}), nullptr};
	// Half of a layer of 41 by 31 pixels.
	host.values[4] = {Value(Point2D{10.25, 7.75}), nullptr};
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	RenderInfo info;
	info.time = *HostTime::ofFrame(12, info.frameRate);
	info.requested = {0, 0, 21, 16};
	info.layerWidth = 21;
	info.layerHeight = 16;
	info.downsample = {0.5, 0.5};
	const auto made = PreRender::run(*effect, Instance::create(nullptr), info, host);
	ASSERT_TRUE(made.ok());
	EXPECT_EQ(made.value()->valueOf(2).value.toDouble(), 45);
	EXPECT_EQ(made.value()->valueOf(4).value.as<Point2D>(), (Point2D{5, 6}));
}

TEST(VersioningFeature, AFailedMigrationKeepsTheOldRecord)
{
	const auto effect = versioned([](const StoredVersion&, const StoredVersion&, MigrationValues&) { return Error::make(ErrorCode::Unsupported, "no"); });
	TableHost host(afterEffects());
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	EXPECT_TRUE(change(*effect, host, 3));
	EXPECT_EQ(Versioning::versionIn(stateIn(host)).schema, 1u);
}

TEST(VersioningFeature, ANewerProjectIsLeftAlone)
{
	const auto effect = versioned(&doubleGain);
	TableHost host(afterEffects());
	host.values[1] = number(40);
	host.values[3] = number(3);
	host.values[kInstanceState.id] = stateValue(appliedWith({3, {3, 0, 0}}));
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 3);
	ASSERT_FALSE(change(*effect, host, 3));
	EXPECT_EQ(Versioning::versionIn(stateIn(host)).schema, 3u);
}

TEST(VersioningFeature, AHostThatKeepsNoWrittenValueMigratesInItsRendersOnly)
{
	const auto effect = versioned(&doubleGain);
	TableHost host(premiere());
	host.values[3] = number(3);
	host.values[kInstanceState.id] = stateValue(appliedWith({1, {1, 0, 0}}));
	if (host.profile().supports(Capability::ParameterWrites)) {
		GTEST_SKIP() << "this version keeps written values";
	}
	ASSERT_FALSE(change(*effect, host, 1));
	EXPECT_EQ(host.values[3].value.toDouble(), 3);
	EXPECT_EQ(snapshotOf(*effect, host)->valueOf(3).value.toDouble(), 6);
}

// ---- licensing --------------------------------------------------------------------------------------

namespace {

struct Licensed {
	std::shared_ptr<StaticLicensingProvider> provider = std::make_shared<StaticLicensingProvider>();
	Licensing* feature{nullptr};
	std::shared_ptr<const EffectDeclaration> effect;

	explicit Licensed(LicensingSpec spec = {})
	{
		spec.provider = "static";
		effect = plain([&](EffectDescriptor& descriptor) {
			feature = &descriptor.add<Licensing>(spec, LicensedProduct{"com.example.plain", "Plain", {3, 1, 0}}, std::make_shared<Links>(), provider);
			descriptor.add<Debug>(std::set<ParameterId>{}, feature);
		});
	}
};

}  // namespace

TEST(LicensingFeature, TheSnapshotKeepsTheStatusAndTheHostsCacheDependsOnIt)
{
	Licensed sample;
	EXPECT_TRUE(sample.effect->descriptor().mixesDependencies);
	TableHost host(afterEffects());
	const auto licensed = snapshotOf(*sample.effect, host);
	const Bytes before = host.mixed;
	EXPECT_EQ(Licensing::statusOf(*licensed), LicenseStatus::Licensed);
	EXPECT_FALSE(sample.feature->watermark(*licensed));

	sample.provider->setStatus(LicenseStatus::Unlicensed);
	const auto unlicensed = snapshotOf(*sample.effect, host);
	EXPECT_NE(host.mixed, before);
	EXPECT_TRUE(sample.feature->watermark(*unlicensed));
	EXPECT_FALSE(sample.feature->watermark(*licensed)) << "a render keeps the status it started with";
}

TEST(LicensingFeature, TheLicenseEntryShowsTheFolderOfTheLicenseFiles)
{
	const std::filesystem::path folder = std::filesystem::temp_directory_path();
	const auto paths = std::make_shared<Links>();
	const auto effect = plain([&](EffectDescriptor& descriptor) {
		LicensingSpec spec;
		spec.provider = "file";
		spec.settings["directory"] = Value(folder.string());
		descriptor.add<Licensing>(spec, LicensedProduct{"com.example.plain", "Plain", {3, 1, 0}}, paths);
	});
	TableHost host(afterEffects());
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(pick(*effect, host, kParameterIdLicensingMenu, "enterLicense", instance));
	EXPECT_EQ(paths->revealed, folder);
}

TEST(LicensingFeature, TheSpecDecidesWhichStatusIsMarked)
{
	LicensingSpec spec;
	spec.watermarkUnlicensed = false;
	spec.watermarkTrial = true;
	const Licensed sample(spec);
	EXPECT_FALSE(sample.feature->watermarkFor(LicenseStatus::Unlicensed));
	EXPECT_FALSE(sample.feature->watermarkFor(LicenseStatus::OfflineGrace));
	ASSERT_TRUE(sample.feature->watermarkFor(LicenseStatus::Trial));
	EXPECT_EQ(sample.feature->watermarkFor(LicenseStatus::Trial)->text, WatermarkConfiguration::trial("Plain Trial").text);
}

TEST(LicensingFeature, TheMenuReachesTheStoreAndTheDebugMenuForcesAStatus)
{
	const Licensed sample;
	TableHost host(afterEffects());
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(sample.effect->sequenceCreated(instance));
	ASSERT_FALSE(pick(*sample.effect, host, kParameterIdLicensingMenu, "buy", instance));
	EXPECT_EQ(sample.provider->buys, 1);
	ASSERT_FALSE(pick(*sample.effect, host, kParameterIdLicensingMenu, "refresh", instance));
	EXPECT_NE(host.message.find("License status: "), std::string::npos);

	ASSERT_FALSE(pick(*sample.effect, host, kParameterIdDebugMenu, "licenseUnlicensed", instance));
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Unlicensed);
	ASSERT_FALSE(pick(*sample.effect, host, kParameterIdDebugMenu, "licenseClear", instance));
	EXPECT_TRUE(sample.feature->isLicensed());
}

TEST(LicensingFeature, AReleaseAfterThePerpetualUpdateWindowReadsExpired)
{
	LicensingSpec spec;
	spec.releaseDate = "2026-06-01";
	Licensed sample(spec);
	LicenseEntitlement entitlement;
	entitlement.kind = LicenseKind::Perpetual;
	ASSERT_TRUE(parseIso8601("2026-01-01", entitlement.updatesUntil));
	sample.provider->setEntitlement(entitlement);
	sample.feature->refresh();
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Expired);
	EXPECT_TRUE(sample.feature->upgradeAvailable());
}

namespace {

/*! Answers from a function, which can wait or change its mind. It reports nothing. */
class AnsweringProvider final : public LicensingProvider {
public:
	explicit AnsweringProvider(std::function<LicenseStatus()> answer) : answer_(std::move(answer)) {}
	std::string name() const override { return "answering"; }
	bool available() const override { return true; }
	LicenseStatus status(std::string_view) override { return answer_(); }
	void startObserving(std::string_view, LicenseStatusHandler handler) override { report = std::move(handler); }
	void stopObserving(std::string_view) override { report = {}; }
	LicenseStatusHandler report;

private:
	std::function<LicenseStatus()> answer_;
};

std::shared_ptr<const EffectDeclaration> licensedBy(std::shared_ptr<LicensingProvider> provider, Licensing*& feature)
{
	return plain([&](EffectDescriptor& descriptor) { feature = &descriptor.add<Licensing>(LicensingSpec{}, LicensedProduct{"com.example.plain", "Plain", {3, 1, 0}}, std::make_shared<Links>(), provider); });
}

}  // namespace

TEST(LicensingFeature, ARenderBesideTheFirstQuestionKnowsTheStatus)
{
	std::promise<void> asked;
	std::promise<void> answered;
	std::atomic<int> questions{0};
	Licensing* feature = nullptr;
	const auto effect = licensedBy(std::make_shared<AnsweringProvider>([&] {
		if (questions++ == 0) {
			asked.set_value();
			answered.get_future().wait();
		}
		return LicenseStatus::Licensed;
	}),
		feature);
	std::thread first([&] {
		Instance instance = Instance::create(nullptr);
		EXPECT_FALSE(effect->sequenceCreated(instance));
	});
	asked.get_future().wait();
	TableHost host(afterEffects());
	EXPECT_EQ(Licensing::statusOf(*snapshotOf(*effect, host)), LicenseStatus::Licensed);
	answered.set_value();
	first.join();
}

TEST(LicensingFeature, AReportIsNewerThanAnAnswerThatWasOnItsWay)
{
	std::shared_ptr<AnsweringProvider> provider;
	bool reports = false;
	provider = std::make_shared<AnsweringProvider>([&] {
		if (reports) {
			provider->report(LicenseStatus::Licensed);
		}
		return LicenseStatus::Unknown;
	});
	Licensing* feature = nullptr;
	const auto effect = licensedBy(provider, feature);
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	reports = true;
	feature->refresh();
	EXPECT_EQ(feature->status(), LicenseStatus::Licensed);
}

TEST(LicensingFeature, AReportDoesNotUnlockALaterMajorVersion)
{
	LicensingSpec spec;
	spec.licensedVersion = "*";
	Licensed sample(spec);
	sample.provider->licensedMajor = 2;
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(sample.effect->sequenceCreated(instance));
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Unlicensed);
	sample.provider->setStatus(LicenseStatus::Trial);
	sample.provider->setStatus(LicenseStatus::Licensed);
	EXPECT_EQ(sample.feature->status(), LicenseStatus::Unlicensed);
}

TEST(LicensingFeature, ATrialEndsWhileTheApplicationRuns)
{
	LicenseStatus now = LicenseStatus::Trial;
	Licensing* feature = nullptr;
	const auto effect = licensedBy(std::make_shared<AnsweringProvider>([&] { return now; }), feature);
	TableHost host(afterEffects());
	EXPECT_EQ(Licensing::statusOf(*snapshotOf(*effect, host)), LicenseStatus::Trial);
	now = LicenseStatus::Expired;
	EXPECT_EQ(Licensing::statusOf(*snapshotOf(*effect, host)), LicenseStatus::Trial) << "one question a minute";
	Instance instance = Instance::create(nullptr);
	ASSERT_FALSE(effect->sequenceCreated(instance));
	EXPECT_EQ(feature->status(), LicenseStatus::Expired);

	now = LicenseStatus::Trial;
	feature->refresh();
	feature->recheck = {};
	now = LicenseStatus::Expired;
	EXPECT_EQ(Licensing::statusOf(*snapshotOf(*effect, host)), LicenseStatus::Expired);
}

TEST(LicensingFeature, AReportAfterTheFeatureIsGoneTouchesNothing)
{
	std::shared_ptr<StaticLicensingProvider> provider;
	{
		Licensed sample;
		provider = sample.provider;
		Instance instance = Instance::create(nullptr);
		ASSERT_FALSE(sample.effect->sequenceCreated(instance));
	}
	provider->setStatus(LicenseStatus::Trial);
	EXPECT_EQ(provider->status("com.example.plain"), LicenseStatus::Trial);
}
