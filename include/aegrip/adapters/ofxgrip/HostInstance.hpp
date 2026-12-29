// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostInstance.hpp
	@brief The host's side of an effect object: its services and what they can do now.

	Introduced in AEGrip 0.1.0.

	@discussion An OpenFX host calls an effect through a handle that lives as long as the instance. An
	Adobe host gives each command its own data, on several threads at once. The object therefore keeps no
	host data. Each service works on the command that the calling thread is in, and gives a default or
	`WrongPhase` outside one:

	- A change of a parameter → everything, and it is the one command that writes.
	- A refresh of the panel → reads, and shows labels and flags.
	- The start of a render, with the regions and the snapshot → reads.
	- A render → its own time, size, and threads, and what the snapshot holds.
	- A thread that a render starts → the log and the paths.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/EffectLock.hpp>
#include <aegrip/adapters/ofxgrip/RenderSnapshot.hpp>
#include <aegrip/ae/features/Analysis.hpp>
#include <aegrip/ae/host/HostProfile.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/Services.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! When and how a frame is asked for. */
struct RenderMoment {
	Time time{0};
	Point2D renderScale{1, 1};
	Field field{Field::None};
	RectI window{};
	bool draft{false};
	bool interactive{false};
};

class HostInstance final : private PersistenceService, private FeedbackService, private ThreadingService, private TimeService {
public:
	/*! Who the effect is. Constant for the life of the process. */
	struct Identity {
		std::string pluginId;
		std::string effectLabel;
		std::shared_ptr<PathService> paths;
	};
	explicit HostInstance(std::shared_ptr<const Identity> identity) : identity_(std::move(identity)) {}
	HostInstance(const HostInstance&) = delete;
	HostInstance& operator=(const HostInstance&) = delete;

	/*! The host. Ask it for a capability or a quirk, never for its name. */
	const HostProfile& profile() const noexcept;
	const std::string& pluginId() const noexcept { return identity_->pluginId; }
	const std::string& effectLabel() const noexcept { return identity_->effectLabel; }

	LogService& log() noexcept;
	/*! The keyed data saved with the effect. It follows undo. */
	PersistenceService& state() noexcept { return *this; }
	/*! A message shows to the user in a change of a parameter, and goes to the log elsewhere. */
	FeedbackService& feedback() noexcept { return *this; }
	ThreadingService& threading() noexcept;
	/*! The project is the layer the effect is on. */
	TimeService& time() noexcept { return *this; }
	PathService& paths() noexcept { return *identity_->paths; }
	/*! The lock a render of an effect that is not fully safe holds. */
	EffectLock& effectLock() noexcept { return effectLock_; }

	/*! Whether a parameter can be written now. */
	bool canWrite() const noexcept;
	/*! The frames of the source clip, for the `Analysis` component. Valid in a change of a parameter. */
	Result<AnalysisInput> analysisInput();
	/*! What a snapshot says about a frame, with the timing of the clips named. */
	RenderInfo renderInfo(const RenderMoment& moment, EffectKind context, const std::vector<std::string>& inputs);

private:
	// PersistenceService
	Error store(std::string_view key, const Bytes& data) override;
	Error load(std::string_view key, Bytes& out) override;
	Error remove(std::string_view key) override;
	std::vector<std::string> keys() override;
	Error commit() override;
	// FeedbackService
	Error message(MessageKind kind, std::string_view id, std::string_view text) override;
	Error setPersistentMessage(MessageKind kind, std::string_view id, std::string_view text) override { return message(kind, id, text); }
	Error clearPersistentMessage() override { return Error::none(); }
	bool abortRequested() override;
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
	Error movePlayhead(Time time) override;
	ClipTiming clipTiming(std::string_view clip) override;

	std::shared_ptr<const Identity> identity_;
	EffectLock effectLock_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
