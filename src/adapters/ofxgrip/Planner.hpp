// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Planner.hpp
	@brief Works out a render before it runs: the snapshot, the output, and the inputs.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>
#include <aegrip/ae/effect/PreRender.hpp>

#include "Lowering.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! What the pre-render leaves for the render. */
struct RenderPlan {
	struct Input {
		std::string clip;
		Time time{0};
		LayerRequest request;
		LayerExtent extent;
	};
	std::shared_ptr<ImageEffect> object;
	RenderSnapshot snapshot;
	/*! The output is the first input as it is. */
	bool identity{false};
	std::vector<Input> inputs;
};

class Planner {
public:
	/*! `call` is the call of the thread. The planner lends it the clips. */
	Planner(PreRender& pre, std::shared_ptr<ImageEffect> object, const LoweredEffect& lowered);
	void run();
	/*! The region of a clip, for `Call::clipRegion`. */
	std::optional<RectD> clipRegion(std::string_view clip, Time time);

private:
	bool passThrough();
	RectD outputRegion();
	/*! OpenFX's default: what the clips cover together, or the layer. */
	RectD coveredRegion();
	void addInputs(const RectD& wanted);
	void addInput(const LoweredClip& clip, Time time, const PixelRect& area);
	LayerExtent request(LayerRequest name, const LoweredClip& clip, const PixelRect& area, Time time);
	RegionArgs args(const RectD& wanted) const;
	RectD canonical(const PixelRect& pixels) const;
	PixelRect pixels(const RectD& region) const;

	PreRender& pre_;
	ImageEffect& effect_;
	const LoweredEffect& lowered_;
	const aegrip::RenderInfo& info_;
	Point2D scale_;
	RenderPlan plan_;
	int next_{1};
	int probe_;
	std::map<std::pair<std::string, Time>, LayerExtent> probed_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
