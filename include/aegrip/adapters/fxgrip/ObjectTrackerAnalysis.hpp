// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ObjectTrackerAnalysis.hpp
	@brief Runs an effect's object-tracker parameters through an analysis pass, and gives a render the values
	       of the parameters linked to them.

	Introduced in AEGrip 0.1.0. `Effect::runAnalysis` uses it.

	- `begin` reads each enabled tracker's value, drops its samples, and reads its linked corner points.
	- The first frame seeds each tracker. With both corner points linked, the seed region is the rectangle
	  between them. Otherwise it is the value's `initialBox`.
	- Each later frame adds the tracked sample.
	- `end` writes the values back.

	@discussion Adobe keeps one value for a parameter without keyframes, so FxGrip's keyframes on the linked
	center, angle, and anchor parameters have no place. A render works those values out from the samples
	(`followTrackers`). The panel shows the values the user set. An anchor starts from the user's point at the
	seed frame.

	Points are places in the layer's full-size pixels, y up. The samples are fractions of the layer.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Namespace.hpp>

#include <aegrip/adapters/fxgrip/HostServices.hpp>
#include <aegrip/core/Error.hpp>
#include <aegrip/core/FrameData.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/ObjectTracker.hpp>
#include <aegrip/core/ObjectTrackerData.hpp>
#include <aegrip/core/Types.hpp>

#include <functional>
#include <optional>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! The driver. */
class ObjectTrackerAnalysis {
public:
	explicit ObjectTrackerAnalysis(ParameterService& parameters);

	/*! Whether the effect has an enabled tracker parameter. */
	bool active() const noexcept { return !trackers_.empty(); }
	/*! The tracker parameters in the pass. */
	std::vector<ParameterId> parameters() const;

	/*! Reads the tracker parameters and the linked corner points at a time. */
	void begin(Time time);
	/*! Seeds or advances every tracker. `extent` is the layer in the space of the point parameters. */
	void analyze(const ImageView& frame, long frameIndex, const RectD& extent);
	/*! Writes the values, and the seed frames into the records' header. The first failed write is returned
	    after every other write was tried. */
	Error end(FrameData& records);

	/*! A tracker's working value during the pass. */
	const ObjectTrackerData* data(ParameterId id) const;

private:
	struct Tracker {
		ParameterId id{0};
		ObjectTrackerData data;
		ObjectTracker tracker;
		std::optional<Point2D> lowerLeft;
		std::optional<Point2D> upperRight;
		std::optional<long> seedFrame;
	};

	ParameterService& parameters_;
	std::vector<Tracker> trackers_;
};

/*! Reports the values that a tracker's samples give its linked parameters at a frame: the center, the angle
    in degrees, and the anchors. `value` reads what the user set. `records` can be null. */
void followTracker(ParameterId tracker, const ObjectTrackerData& data, long frame, const RectD& extent, const FrameData* records,
                   const std::function<Value(ParameterId id)>& value, const std::function<void(ParameterId id, Value value)>& set);

AEGRIP_FXGRIP_NAMESPACE_END
