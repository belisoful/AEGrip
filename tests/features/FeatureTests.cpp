// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The native features against a host that answers from a table.
#include "../ae/Sample.hpp"

#include <aegrip/ae/features/About.hpp>
#include <aegrip/ae/features/Debug.hpp>
#include <aegrip/ae/features/InstanceTracker.hpp>
#include <aegrip/ae/features/Licensing.hpp>
#include <aegrip/ae/features/Localization.hpp>
#include <aegrip/ae/features/Versioning.hpp>
#include <aegrip/ae/features/Visibility.hpp>
#include <aegrip/core/LicensingProviders.hpp>

#include <gtest/gtest.h>

using namespace sample;

namespace {

struct Plain : Effect {
	std::function<void(EffectDescriptor&)> describe;
	std::function<void(ParamDeclarations&)> declareAll;
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Plain";
		descriptor.matchName = "com.example.plain";
		descriptor.category = "Samples";
		describe(descriptor);
	}
	void declareParams(ParamDeclarations& params) override
	{
		if (declareAll) {
			declareAll(params);
		}
	}
};

std::shared_ptr<const EffectDeclaration> plain(std::function<void(EffectDescriptor&)> describe, std::function<void(ParamDeclarations&)> declareAll = {})
{
	auto effect = std::make_unique<Plain>();
	effect->describe = std::move(describe);
	effect->declareAll = std::move(declareAll);
	std::vector<Error> problems;
	auto declaration = EffectDeclaration::make(std::move(effect), problems);
	for (const Error& error : problems) {
		ADD_FAILURE() << error.describe();
	}
	return declaration;
}

/*! A host that also remembers what is hidden, disabled, and written. */
class PanelHost final : public TableHost {
public:
	using TableHost::TableHost;
	Error setHidden(const ParamSpec& spec, int, bool hidden) override
	{
		hiddenStates[spec.id] = hidden;
		return Error::none();
	}
	Error setEnabled(const ParamSpec& spec, int, bool enabled) override
	{
		enabledStates[spec.id] = enabled;
		return Error::none();
	}
	std::map<ParameterId, bool> hiddenStates;
	std::map<ParameterId, bool> enabledStates;
};

Error change(const EffectDeclaration& effect, ParamHost& host, ParameterId id, Instance& instance)
{
	ParamChange edit(id, instance, effect.params(), host);
	return effect.paramChanged(edit);
}

Error change(const EffectDeclaration& effect, ParamHost& host, ParameterId id)
{
	Instance instance = Instance::create(nullptr);
	return change(effect, host, id, instance);
}

/*! Picks a row of a menu by its key. */
Error pick(const EffectDeclaration& effect, TableHost& host, ParameterId menu, const char* key, Instance& instance)
{
	host.values[menu] = {Value(effect.params().find(menu)->entryIndex(key)), nullptr};
	return change(effect, host, menu, instance);
}

void refresh(const EffectDeclaration& effect, ParamHost& host, const Instance& instance)
{
	ParamAppearance appearance(effect.params(), host);
	ASSERT_FALSE(effect.updateParamsUI(appearance, instance));
}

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
	bool reveal(const std::filesystem::path&) override { return false; }
	std::vector<std::string> asked;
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
