// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbePixelsEffect.cpp
	@brief Frames on the CPU and the GPU: their size, their origin, their rows, and their colors.

	The effect has no color parameter, because Premiere Pro's GPU filter refuses one. Its arbitrary value is large,
	so a copy that nobody frees shows in the footprint.
*/
#include "../common/ProbeModule.hpp"

#include <aegrip/ae/effect/FrameKernel.hpp>

#include <algorithm>

AEGRIP_DECLARE_KERNEL(ProbePixels);

using namespace aegrip;
using probe::Fields;

namespace {

Fields rectFacts(const PixelRect& rect)
{
	return Fields().add("ltrb", {static_cast<double>(rect.left), static_cast<double>(rect.top), static_cast<double>(rect.right), static_cast<double>(rect.bottom)});
}

/*! A value of 16 KB. */
struct Weight {
	std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(16384);
	static constexpr std::uint16_t kVersion = 1;
	bool operator==(const Weight&) const = default;
	void encode(aegrip::ByteWriter& writer) const { writer.bytes(bytes); }
	static bool decode(aegrip::ByteReader& reader, std::uint16_t, Weight& out) { return reader.bytes(out.bytes); }
	static Weight interpolate(const Weight& a, const Weight&, double) { return a; }
};

class ProbePixels final : public Effect {
	static constexpr LayerRequest kSource{1};
	static constexpr LayerRequest kOther{2};
	/*! The entries of the popup agree with the numbers in the kernel. The last one is the card. */
	static constexpr int kCard = 3;
	static constexpr int kNoLayer = 6;

	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe Pixels";
		effect.matchName = "BELI AEGrip Probe Pixels";
		effect.category = "AEGrip Probes";
		effect.version = {0, 1, 0};
		effect.about = "Logs the frames the host hands over.";
		effect.rendersOnGpu = true;
		effect.expandsOutput = true;
	}

	void declareParams(ParamDeclarations& params) override
	{
		mode_ = params.popup(1, "Picture", {{"copy", "Copy"}, {"raw", "Color without alpha"}, {"card", "Test card"}, {"other", "Other layer"}, {"split", "Half and half"}, {"none", "Test card, no layer read"}});
		other_ = params.layer(2, "Other");
		grow_ = params.floatSlider(3, "Grow").range(0, 500).slider(0, 100).defaultValue(0);
		weight_ = params.arbitrary<Weight>(4, "Weight").notAnimated().hidden();
	}

	Error preRender(PreRender& pre) const override
	{
		const RenderInfo& info = pre.info();
		static_cast<void>(pre.value(weight_));
		const double grow = pre.value(grow_) * std::max(info.downsample.x, info.downsample.y);
		if (pre.value(mode_) == kNoLayer) {
			const PixelRect largest = info.layerRect().grownBy(grow);
			pre.setResult(pre.requested().intersect(largest), largest);
		} else {
			pre.request(kSource, pre.requested().grownBy(grow));
			pre.request(kOther, other_, pre.requested());
			pre.resultFrom(kSource, grow);
		}
		return Error::none();
	}

	Error render(const RenderFrame& frame) const override
	{
		const RenderInfo& info = frame.info();
		const int mode = frame.value(mode_);
		Fields facts;
		facts.add("mode", mode).add("gpu", frame.isGpu()).add("format", static_cast<int>(frame.output().format())).add("area", rectFacts(frame.area())).add("output", rectFacts(frame.output().bounds()));
		facts.add("layer_width", info.layerWidth).add("layer_height", info.layerHeight).add("downsample", {info.downsample.x, info.downsample.y}).add("pixel_aspect", info.pixelAspect);
		facts.add("field", static_cast<int>(info.field)).add("frame", info.frame());
		if (mode != kNoLayer) {
			facts.add("source", rectFacts(frame.layer(kSource).bounds())).add("other", rectFacts(frame.layer(kOther).bounds()));
		}
		probe::write("render_frame", facts);
		if (mode == kNoLayer) {
			return kernel_.run(frame, {{"mode", kCard}}, {});
		}
		return kernel_.run(frame, {{"mode", mode}}, {kSource, kOther});
	}

	PopupParam mode_;
	LayerParam other_;
	FloatSliderParam grow_;
	ArbitraryParam<Weight> weight_;
	FrameKernel kernel_{AEGRIP_KERNEL(ProbePixels)};
};

}  // namespace

AEGRIP_PROBE(ProbePixels, {.name = "Pixels"})
