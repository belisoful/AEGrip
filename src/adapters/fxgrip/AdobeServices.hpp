// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  AdobeServices.hpp
	@brief FxGrip's host services over what one native command offers.

	Introduced in AEGrip 0.1.0. An object lives for one command, on that command's thread.
*/
#pragma once

#include "../shared/NativeValues.hpp"
#include "Lowering.hpp"

#include <aegrip/adapters/fxgrip/Events.hpp>
#include <aegrip/adapters/fxgrip/HostServices.hpp>
#include <aegrip/ae/effect/InstanceState.hpp>
#include <aegrip/ae/effect/ParamEdit.hpp>
#include <aegrip/ae/effect/PreRender.hpp>
#include <aegrip/ae/features/Versioning.hpp>
#include <aegrip/ae/host/SystemServices.hpp>
#include <aegrip/core/Rules.hpp>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! Flags and labels that differ from the declaration. Adobe keeps neither, so they are part of the
    effect's keyed data, and the next refresh of the panel shows them. */
struct AppearanceChanges {
	static constexpr std::string_view kStateKey = "aegrip.appearance";
	struct Change {
		std::optional<HostFlags> flags;
		std::optional<std::string> label;
	};
	std::map<ParameterId, Change> changes;
	Bytes encode() const;
	/*! Empty for bytes that do not read. */
	static AppearanceChanges decode(const Bytes* bytes);
};

/*! What the services of a command are made from. The references outlive the object. */
struct ServiceContext {
	const LoweredManifest& lowered;
	const Identity& identity;
	const HostProfile& profile;
	PathService& paths;
	/*! Null at creation, at the end, and in the render. */
	NativeValues* values{nullptr};
	/*! The render's threads, or null for the command's own thread. */
	ThreadingService* threading{nullptr};
	std::function<bool()> aborted;
	/*! The time and the size of a render, which reads no parameter. */
	std::optional<Moment> moment;
};

/*! The rules of a parameter in the panel. An empty rule leaves its side alone. */
struct PanelRule {
	ParameterId param{kParameterIdNone};
	Rule visible;
	Rule enabled;
};

/*! The services. */
class AdobeServices final : public HostServices, private ParameterService, private PersistenceService, private FeedbackService, private ThreadingService, private TimeService {
public:
	AdobeServices(ServiceContext context, EventBus& bus);
	~AdobeServices() override;

	const Identity& identity() const override { return context_.identity; }
	const HostProfile& profile() const override { return context_.profile; }
	Phase phase() const override { return phase_; }
	void setPhase(Phase phase) noexcept { phase_ = phase; }
	/*! A time in frames as the host counts it. */
	HostTime hostTime(Time frames) const;
	ParameterService& parameters() override { return *this; }
	PersistenceService& persistence() override { return *this; }
	FeedbackService& feedback() override { return *this; }
	ThreadingService& threading() override;
	LogService& log() override { return systemLog(); }
	TimeService& time() override { return *this; }
	PathService& paths() override { return context_.paths; }

	/*! The input of an analysis. Valid in a user's click. */
	Result<AnalysisInput> analysisInput();
	/*! Where the layers with this effect start, in frames of this layer. */
	Result<std::vector<Time>> effectStarts();

	/*! Gives the family text of a font menu the name the user picked. */
	void recordFontFamily(const LoweredParameter& parameter);
	/*! Shows every flag and label as it is now. A rule wins over a flag. */
	void showAppearance(const std::vector<PanelRule>& rules, const std::function<std::string(const std::string&)>& localize);
	/*! Writes the keyed data when it changed. */
	Error commit() override;

private:
	// ParameterService
	Error get(ParameterId id, Time time, Value& out) override;
	Error getCurrent(ParameterId id, Value& out) override;
	Error set(ParameterId id, Time time, const Value& value) override;
	Error setCurrent(ParameterId id, const Value& value) override;
	Error getFlags(ParameterId id, HostFlags& out) override;
	Error setFlags(ParameterId id, HostFlags flags) override;
	Error getLabel(ParameterId id, std::string& out) override;
	Error setLabel(ParameterId id, std::string_view label) override;
	Error setHint(ParameterId id, std::string_view hint) override;
	Error setOptions(ParameterId id, const std::vector<ChoiceOption>& options) override;
	Error setRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) override;
	Error setDisplayRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) override;
	Error keyframeCount(ParameterId id, int& out) override;
	Error keyframeTime(ParameterId id, int index, Time& out) override;
	Error deleteAllKeyframes(ParameterId id) override;
	Error replaceKeyframes(ParameterId id, const std::vector<std::pair<Time, Value>>& keys) override;
	bool canWrite() const override;
	const ParameterSpec* spec(ParameterId id) const override;
	Value defaultValue(const ParameterSpec& spec) const override;
	ParameterId idForKey(std::string_view key) const override;
	std::vector<ParameterId> ids() const override;
	// PersistenceService
	Error store(std::string_view key, const Bytes& data) override;
	Error load(std::string_view key, Bytes& out) override;
	Error remove(std::string_view key) override;
	std::vector<std::string> keys() override;
	// FeedbackService
	Error message(MessageKind kind, std::string_view id, std::string_view text) override;
	Error setPersistentMessage(MessageKind kind, std::string_view id, std::string_view text) override { return message(kind, id, text); }
	Error clearPersistentMessage() override { return Error::none(); }
	bool abortRequested() override { return cancelled_ || (context_.aborted && context_.aborted()); }
	Error progressStart(std::string_view label) override;
	Error progressUpdate(double fraction) override;
	Error progressEnd() override;
	// ThreadingService, on the command's own thread
	unsigned cpuCount() override { return 1; }
	Error parallelFor(unsigned count, const std::function<void(unsigned index, unsigned count)>& work) override;
	bool isSpawnedThread() override { return false; }
	// TimeService
	Time currentTime() override;
	std::pair<Time, Time> timeBounds() override;
	double frameRate() override;
	Point2D projectSize() override;
	Point2D projectOffset() override { return {}; }
	double projectPixelAspect() override;
	/*! Adobe tells the time of the layer alone, and each clip has it. `connected` is true for a clip the
	    effect has. */
	ClipTiming clipTiming(std::string_view clip) override;
	Error movePlayhead(Time time) override;

	const LoweredParameter* known(ParameterId id, Error& problem) const;
	Error readNative(const LoweredParameter& parameter, std::optional<HostTime> time, Value& out);
	/*! Writes keyframes in one step. `replaces` removes the ones there are first. */
	Error writeKeyframes(ParameterId id, const std::vector<std::pair<Time, Value>>& keys, bool replaces);
	Moment moment() const;
	InstanceState& state();
	AppearanceChanges& appearance();
	HostFlags flagsOf(const LoweredParameter& parameter);
	Error wrongPhase(std::string why) const;

	ServiceContext context_;
	EventBus& bus_;
	Phase phase_{Phase::None};
	std::optional<InstanceState> state_;
	std::optional<AppearanceChanges> appearance_;
	bool dirty_{false};
	std::unique_ptr<ProgressDialog> progress_;
	bool cancelled_{false};
};

AEGRIP_FXGRIP_NAMESPACE_END
