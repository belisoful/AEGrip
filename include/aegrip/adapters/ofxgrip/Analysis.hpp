// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Analysis.hpp
	@brief The component that keeps an effect's per-frame analysis, and the pass that fills it.

	Introduced in AEGrip 0.1.0. This is OfxGrip's component over the native analysis
	(`aegrip/ae/features/Analysis.hpp`). The pass runs inside a push button's action, reports through the
	host's progress window, and stops when the user cancels.

	@discussion These points differ from OfxGrip:

	- The pass reads the source clip alone. After Effects renders another layer for no effect.
	- `run` returns `Unsupported` in Premiere Pro.
	- The records follow undo. `data` therefore is a read-only set that a later action can replace.
	- `data` and `recordAt` answer in an action and where a render starts. An effect that needs a record in its
	  render adds it to the snapshot in `buildSnapshot`.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/ae/effect/Priority.hpp>
#include <aegrip/ae/features/Analysis.hpp>

#include <functional>
#include <memory>
#include <optional>
#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using aegrip::AnalysisPass;
using aegrip::AnalysisResult;

/*! What to analyze. */
struct AnalysisRequest {
	std::string clip{kClipSource};
	Time first{0};
	Time last{-1};  /*!< Below `first` means the end of the time range. */
	double step{1.0};
	bool backward{false};
	bool clearFirst{true};  /*!< Drop the stored records before the pass. */
};

class HostInstance;

/*! The component. */
class Analysis : public Component {
public:
	int priority() const noexcept override { return kPriorityFirst; }
	Error created(ImageEffect& effect) override;

	/*! Runs a pass over the source clip and stores its records. Call it in an action of a parameter. */
	AnalysisResult run(ImageEffect& effect, const AnalysisRequest& request, AnalysisPass& pass);
	using AnalyzeFrame = std::function<Error(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store)>;
	AnalysisResult run(ImageEffect& effect, const AnalysisRequest& request, AnalyzeFrame analyze);

	/*! The records, or null for none. */
	std::shared_ptr<const FrameData> data() const;
	/*! The record for a time: the latest at or before its frame, or none. */
	std::optional<Bytes> recordAt(Time time) const;

private:
	HostInstance* host_{nullptr};
	std::unique_ptr<StoredFrames> frames_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
