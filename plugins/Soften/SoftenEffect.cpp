// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SoftenEffect.cpp
	@brief The sample effect: a blur whose strength a second layer controls.

	It shows a layer request, an output larger than the layer, a kernel, and an arbitrary value.
	`Soften.cpp` beside it is the kernel's C++ form, which slangc writes from `Soften.slang`.
*/
#include <aegrip/ae/bridge/EntryPoint.hpp>
#include <aegrip/ae/effect/Effect.hpp>
#include <aegrip/ae/effect/FrameKernel.hpp>

#include <algorithm>
#include <cstdio>
#include <string>

AEGRIP_DECLARE_KERNEL(Soften);

using namespace aegrip;

namespace {

/*! How the weight of a pixel falls from the center of the blur to its rim. */
struct Falloff {
	static constexpr std::uint16_t kVersion = 1;
	double edge{0.2};   /*!< The weight at the rim, 0 to 1. */
	double curve{1.0};  /*!< The exponent of the way there, above 0. */

	bool operator==(const Falloff&) const = default;
	void encode(ByteWriter& writer) const
	{
		writer.f64(edge);
		writer.f64(curve);
	}
	static bool decode(ByteReader& reader, std::uint16_t, Falloff& out) { return reader.f64(out.edge) && reader.f64(out.curve) && out.isValid(); }
	static Falloff interpolate(const Falloff& a, const Falloff& b, double t) { return {a.edge + (b.edge - a.edge) * t, a.curve + (b.curve - a.curve) * t}; }
	std::string toText() const
	{
		char text[64];
		std::snprintf(text, sizeof text, "%.17g\t%.17g", edge, curve);
		return text;
	}
	static bool fromText(std::string_view text, Falloff& out)
	{
		return std::sscanf(std::string(text).c_str(), "%lf %lf", &out.edge, &out.curve) == 2 && out.isValid();
	}
	bool isValid() const noexcept { return edge >= 0 && edge <= 1 && curve > 0 && curve <= 100; }
};

class SoftenEffect final : public Effect {
	static constexpr LayerRequest kSource{1};
	static constexpr LayerRequest kMatte{2};

	void setup(EffectDescriptor& effect) override
	{
		effect.name = "Soften";
		effect.matchName = "BELI AEGrip Soften";
		effect.category = "AEGrip Samples";
		effect.version = {0, 1, 0};
		effect.about = "Blurs a layer. The alpha of a matte layer sets how much.";
		effect.expandsOutput = true;
		effect.rendersOnGpu = true;
	}

	void declareParams(ParamDeclarations& params) override
	{
		radius_ = params.floatSlider(1, "Radius").range(0, 1000).slider(0, 100).defaultValue(10).precision(1);
		matte_ = params.layer(2, "Matte");
		falloff_ = params.arbitrary<Falloff>(3, "Falloff");
	}

	Error preRender(PreRender& pre) const override
	{
		// A length in pixels is stated at full resolution.
		const Point2D scale = pre.info().downsample;
		const double reach = pre.value(radius_) * std::max(scale.x, scale.y);
		pre.request(kSource, pre.requested().grownBy(reach));
		pre.request(kMatte, matte_, pre.requested());
		pre.resultFrom(kSource, reach);
		return Error::none();
	}

	Error render(const RenderFrame& frame) const override
	{
		const Falloff& falloff = frame.value(falloff_);
		return kernel_.run(frame,
		                   {{"radius", frame.value(radius_)},
		                    {"edge", falloff.edge},
		                    {"curve", falloff.curve},
		                    {"hasMatte", frame.snapshot().layer(kMatte)->extent.connected}},
		                   {kSource, kMatte});
	}

	FloatSliderParam radius_;
	LayerParam matte_;
	ArbitraryParam<Falloff> falloff_;
	FrameKernel kernel_{AEGRIP_KERNEL(Soften)};
};

}  // namespace

AEGRIP_EFFECT(SoftenEffect)
