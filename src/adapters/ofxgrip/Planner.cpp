// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Planner.hpp"

#include "Call.hpp"
#include "InstanceActions.hpp"

#include <aegrip/adapters/ofxgrip/Names.hpp>

#include <algorithm>
#include <cmath>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The most frames of one clip a render reads. A wrong range would fill the memory. */
constexpr double kMostFrames = 1000;
/*! Adobe counts time in 32 bits. */
constexpr double kLastFrame = 2147483648.0;
/*! The requests that ask for a layer's extent and no pixels count from here. */
constexpr int kFirstProbe = 100000;

}  // namespace

Planner::Planner(PreRender& pre, std::shared_ptr<ImageEffect> object, const LoweredEffect& lowered)
: pre_(pre), effect_(*object), lowered_(lowered), info_(pre.info()), scale_{info_.downsample.x / info_.pixelAspect, info_.downsample.y}, probe_(kFirstProbe)
{
	plan_.object = std::move(object);
}

RectD Planner::canonical(const PixelRect& pixels) const
{
	return adapters::regionOf(pixels, scale_, info_.layerHeight);
}

PixelRect Planner::pixels(const RectD& region) const
{
	return adapters::pixelsOf(region, scale_, info_.layerHeight);
}

LayerExtent Planner::request(LayerRequest name, const LoweredClip& clip, const PixelRect& area, Time time)
{
	const HostTime at = adapters::hostTime(time, Call::current()->moment());
	return clip.layer == kParameterIdRoot ? pre_.request(name, area, at) : pre_.request(name, LayerParam{clip.layer}, area, at);
}

std::optional<RectD> Planner::clipRegion(std::string_view name, Time time)
{
	const LoweredClip* clip = lowered_.clip(name);
	if (clip == nullptr) {
		return std::nullopt;
	}
	const auto key = std::make_pair(clip->declared->name, time);
	auto found = probed_.find(key);
	if (found == probed_.end()) {
		found = probed_.emplace(key, request({probe_++}, *clip, {}, time)).first;
	}
	return found->second.connected ? std::optional<RectD>(canonical(found->second.largest)) : std::nullopt;
}

RegionArgs Planner::args(const RectD& wanted) const
{
	return {plan_.snapshot.info().time, info_.downsample, wanted};
}

bool Planner::passThrough()
{
	const RenderInfo& info = plan_.snapshot.info();
	const std::optional<Identical> same = InstanceActions::identity(effect_, {info.time, info.renderScale, info.renderWindow, info.field}, plan_.snapshot);
	if (!same) {
		return false;
	}
	const LoweredClip* source = lowered_.clip(same->clip);
	if (source == nullptr) {
		throw AEGripException(Error::make(ErrorCode::NotFound, "The effect passes a clip through that it does not have").with("clip", same->clip));
	}
	addInput(*source, same->time.value_or(info.time), pre_.requested());
	const LayerExtent& extent = plan_.inputs.front().extent;
	pre_.setResult(extent.connected ? extent.available : PixelRect{}, extent.connected ? extent.largest : PixelRect{});
	plan_.identity = true;
	return true;
}

RectD Planner::coveredRegion()
{
	RectD covered;
	for (const LoweredClip& clip : lowered_.clips()) {
		const std::optional<RectD> region = clip.declared->optional ? std::nullopt : clipRegion(clip.declared->name, plan_.snapshot.info().time);
		if (region) {
			covered = covered.empty() ? *region : covered.unite(*region);
		}
	}
	return covered.empty() ? canonical(info_.layerRect()) : covered;
}

RectD Planner::outputRegion()
{
	const std::optional<RectD> answer = InstanceActions::regionOfDefinition(effect_, args({}), plan_.snapshot);
	return answer ? *answer : coveredRegion();
}

void Planner::addInput(const LoweredClip& clip, Time time, const PixelRect& area)
{
	const bool taken = std::any_of(plan_.inputs.begin(), plan_.inputs.end(), [&](const RenderPlan::Input& each) { return each.clip == clip.declared->name && each.time == time; });
	if (!taken) {
		const LayerRequest name{next_++};
		plan_.inputs.push_back({clip.declared->name, time, name, request(name, clip, area, time)});
	}
}

void Planner::addInputs(const RectD& wanted)
{
	const Time now = plan_.snapshot.info().time;
	const ClipRegions regions = InstanceActions::regionsOfInterest(effect_, args(wanted), plan_.snapshot).value_or(ClipRegions{});
	const ClipFrames frames = InstanceActions::framesNeeded(effect_, now, plan_.snapshot).value_or(ClipFrames{});
	for (const LoweredClip& clip : lowered_.clips()) {
		const std::string& name = clip.declared->name;
		const auto region = regions.find(name);
		const bool tiles = lowered_.effect().tiles && clip.declared->tiles;
		const RectD standard = tiles ? wanted : clipRegion(name, now).value_or(wanted);
		const PixelRect area = pixels(region == regions.end() ? standard : region->second);
		// The components read the frame of the render's own time, whatever the effect names.
		addInput(clip, now, area);
		const auto named = frames.find(name);
		if (named == frames.end()) {
			continue;
		}
		for (const FrameRange& range : named->second) {
			if (!(range.last - range.first < kMostFrames && std::abs(range.first) < kLastFrame)) {
				throw AEGripException(Error::make(ErrorCode::Value, "A render reads too many frames").with("clip", name));
			}
			for (Time time = range.first; time <= range.last; time += 1) {
				addInput(clip, time, area);
			}
		}
	}
}

void Planner::run()
{
	RenderMoment moment;
	moment.time = effect_.host().time().currentTime();
	moment.renderScale = info_.downsample;
	moment.field = info_.field;
	moment.window = pre_.requested().toRectI(info_.layerHeight);
	moment.draft = info_.draft;
	plan_.snapshot = effect_.snapshotAt(moment);
	// The values can hold what no parameter does. The time and the window stay out, so a still frame stays cached.
	const Bytes values = RenderSnapshotBuilder(plan_.snapshot).setInfo({}).build().encode();
	pre_.dependsOn([&values](ByteWriter& writer) { writer.bytes(values); });
	if (!passThrough()) {
		const PixelRect largest = pixels(outputRegion());
		const PixelRect result = pre_.requested().intersect(largest);
		pre_.setResult(result, largest);
		if (!result.empty()) {
			addInputs(canonical(result));
		}
	}
	pre_.keep(std::move(plan_));
}

AEGRIP_OFXGRIP_NAMESPACE_END
