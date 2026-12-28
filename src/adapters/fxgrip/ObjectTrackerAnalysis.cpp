// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/ObjectTrackerAnalysis.hpp>

#include <aegrip/adapters/fxgrip/Manifest.hpp>

#include <algorithm>
#include <numbers>
#include <string>
#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! What a tracker stores for a link the user did not make. */
constexpr ParameterId kUnlinked = 0;

std::optional<Point2D> pointAt(ParameterService& parameters, ParameterId id, Time time)
{
	Value value;
	if (id == kUnlinked || parameters.get(id, time, value)) {
		return std::nullopt;
	}
	const Point2D* point = value.tryAs<Point2D>();
	return point == nullptr ? std::nullopt : std::optional<Point2D>(*point);
}

Point2D normalized(Point2D place, const RectD& extent)
{
	const double width = extent.width() > 0 ? extent.width() : 1.0;
	const double height = extent.height() > 0 ? extent.height() : 1.0;
	return {(place.x - extent.x1) / width, (place.y - extent.y1) / height};
}

Point2D placed(Point2D normal, const RectD& extent)
{
	return {extent.x1 + normal.x * extent.width(), extent.y1 + normal.y * extent.height()};
}

std::string seedKey(ParameterId id)
{
	return "tracker." + std::to_string(id) + ".seed";
}

}  // namespace

ObjectTrackerAnalysis::ObjectTrackerAnalysis(ParameterService& parameters) : parameters_(parameters) {}

std::vector<ParameterId> ObjectTrackerAnalysis::parameters() const
{
	std::vector<ParameterId> out;
	for (const Tracker& each : trackers_) {
		out.push_back(each.id);
	}
	return out;
}

void ObjectTrackerAnalysis::begin(Time time)
{
	trackers_.clear();
	for (const ParameterId id : parameters_.ids()) {
		const ParameterSpec* spec = parameters_.spec(id);
		if (spec == nullptr || spec->type != ParameterType::ObjectTracker) {
			continue;
		}
		Value value;
		ObjectTrackerData data;
		if (parameters_.getCurrent(id, value).ok() && value.is<std::string>()) {
			// A value this build cannot read starts over from the defaults.
			(void)ObjectTrackerData::fromText(value.as<std::string>(), data);
		}
		if (!data.enabled) {
			continue;
		}
		data.removeAllSamples();
		Tracker tracker{id, std::move(data), ObjectTracker(TrackerLevel::Accurate), {}, {}, {}};
		tracker.tracker.tracksRotation = tracker.data.shape == TrackerShape::Quadrilateral;
		tracker.tracker.halfResolution = tracker.data.resolution == TrackerResolution::Half;
		tracker.lowerLeft = pointAt(parameters_, tracker.data.lowerLeftParameter, time);
		tracker.upperRight = pointAt(parameters_, tracker.data.upperRightParameter, time);
		trackers_.push_back(std::move(tracker));
	}
}

void ObjectTrackerAnalysis::analyze(const ImageView& frame, long frameIndex, const RectD& extent)
{
	const int index = static_cast<int>(frameIndex);
	for (Tracker& each : trackers_) {
		if (each.seedFrame) {
			if (std::optional<TrackerSample> sample = each.tracker.track(frame)) {
				each.data.setSample(index, *sample);
			}
			continue;
		}
		if (each.lowerLeft && each.upperRight) {
			const Point2D a = normalized(*each.lowerLeft, extent);
			const Point2D b = normalized(*each.upperRight, extent);
			each.data.initialBox = {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
		}
		each.seedFrame = frameIndex;
		// The user's region is the first sample, whether or not an engine exists. It takes the angle of the
		// rectangle a quadrilateral tracker found, so the angle does not jump at the second frame.
		(void)each.tracker.start(frame, each.data.initialBox);
		const double rotation = each.tracker.lastSample() ? each.tracker.lastSample()->rotation : 0.0;
		each.data.setSample(index, TrackerSample{each.data.initialBox, rotation, 1.0f});
	}
}

Error ObjectTrackerAnalysis::end(FrameData& records)
{
	Error first;
	for (const Tracker& each : trackers_) {
		if (!each.seedFrame) {
			// No frame was read, so the samples of the pass before stay.
			continue;
		}
		records.header[seedKey(each.id)] = Value(static_cast<int>(*each.seedFrame));
		if (Error error = parameters_.setCurrent(each.id, Value(each.data.toText())); error && !first) {
			first = std::move(error);
		}
	}
	return first;
}

const ObjectTrackerData* ObjectTrackerAnalysis::data(ParameterId id) const
{
	const auto found = std::find_if(trackers_.begin(), trackers_.end(), [id](const Tracker& each) { return each.id == id; });
	return found == trackers_.end() ? nullptr : &found->data;
}

void followTracker(ParameterId tracker, const ObjectTrackerData& data, long frame, const RectD& extent, const FrameData* records,
                   const std::function<Value(ParameterId id)>& value, const std::function<void(ParameterId id, Value value)>& set)
{
	const int index = static_cast<int>(frame);
	const std::optional<TrackerTransform> transform = data.enabled ? data.transformAt(index) : std::nullopt;
	if (!transform) {
		return;
	}
	if (data.angleParameter != kUnlinked) {
		set(data.angleParameter, Value(transform->rotation * 180.0 / std::numbers::pi));
	}
	if (data.centerParameter != kUnlinked) {
		set(data.centerParameter, Value(placed(transform->location, extent)));
	}
	if (data.anchorParameters.empty()) {
		return;
	}
	int seed = data.sampleFrames().front();
	if (records != nullptr) {
		if (const auto stored = records->header.find(seedKey(tracker)); stored != records->header.end()) {
			seed = stored->second.toInt(seed);
		}
	}
	for (const ParameterId anchor : data.anchorParameters) {
		const Value start = value(anchor);
		const Point2D* place = start.tryAs<Point2D>();
		if (place == nullptr) {
			continue;
		}
		if (const std::optional<Point2D> moved = data.anchorAt(index, normalized(*place, extent), seed)) {
			set(anchor, Value(placed(*moved, extent)));
		}
	}
}

AEGRIP_FXGRIP_NAMESPACE_END
