// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbePanels.cpp
	@brief Controls in the Effect Controls panel and over the layer.

	Each row shows an image in four colors and a text in a box of its estimated size.
*/
#include "../common/ProbeModule.hpp"
#include "../common/ProbeNote.hpp"

#include <algorithm>
#include <cmath>

using namespace aegrip;
using probe::Fields;
using probe::Note;

namespace {

constexpr ParameterId kOverlay = 0;

/*! Red, green, blue, and half transparent white from the lower left, premultiplied as a kit takes them. */
ImageBuffer fourColors()
{
	constexpr int kSide = 32;
	ImageDesc desc;
	desc.bounds = {0, 0, kSide, kSide};
	desc.depth = BitDepth::UInt8;
	desc.premultiplication = Premultiplication::Premultiplied;
	ImageBuffer image(desc);
	for (int y = 0; y < kSide; ++y) {
		for (int x = 0; x < kSide; ++x) {
			std::uint8_t* pixel = image.view().pixel(x, y);
			const bool right = x >= kSide / 2;
			const bool top = y >= kSide / 2;
			const std::uint8_t colors[4][4]{{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {128, 128, 128, 128}};
			std::copy_n(colors[(top ? 2 : 0) + (right ? 1 : 0)], 4, pixel);
		}
	}
	return image;
}

/*! A slider that covers its whole canvas. */
class Slider final : public OverlayPart {
public:
	Slider(ParameterId row, UiParameters& params, ArbitraryParam<Note> note) : OverlayPart(1), row_(row), params_(params), note_(note) {}

	bool hitTest(const Point2D&, const OverlayGeometry&) override { return true; }
	bool drag(const Point2D& at, const Point2D&, OverlayModifiers, const OverlayGeometry& geometry) override
	{
		const RectD& canvas = geometry.imageBounds;
		const Error error = params_.set(note_, Note{std::clamp((at.x - canvas.x1) / (canvas.x2 - canvas.x1), 0.0, 1.0)});
		probe::write("panel_drag", Fields().add("row_id", row_).add("at", {at.x, at.y}).add("ok", error.ok()));
		return error.ok();
	}
	bool keyDown(int key, OverlayModifiers, const OverlayGeometry&) override
	{
		probe::write("panel_key", Fields().add("row_id", row_).add("key", key));
		return false;
	}

private:
	ParameterId row_;
	UiParameters& params_;
	ArbitraryParam<Note> note_;
};

class Control final : public EffectControl {
public:
	Control(ParameterId row, UiParameters& params, ArbitraryParam<Note> note) : EffectControl(params), row_(row), note_(note)
	{
		addPart(std::make_unique<Slider>(row, params, note));
		probe::write("control_made", Fields().add("row_id", row_).add("control", static_cast<const void*>(this)));
	}
	~Control() override { probe::write("control_ended", Fields().add("row_id", row_).add("control", static_cast<const void*>(this))); }

private:
	void drawForeground(DrawKit& kit, const OverlayGeometry& geometry) override
	{
		const RectD& canvas = geometry.imageBounds;
		const double unit = geometry.unitsPerPixel();
		const double value = params().value(note_).value;
		const std::string text = "Ag " + std::to_string(static_cast<int>(std::lround(value * 100)));
		const Point2D size = kit.textSize(text);
		probe::write("panel_draw", Fields().add("row_id", row_).add("control", static_cast<const void*>(this)).add("instance", params().instance().id()).add("panel", static_cast<int>(params().panel())).add("value", value).add("canvas", {canvas.x1, canvas.y1, canvas.x2, canvas.y2}).add("text_size", {size.x, size.y}));

		const Point2D corner{canvas.x1 + 4 * unit, canvas.y1 + 4 * unit};
		kit.image(image_.view(), corner, {corner.x + 32 * unit, corner.y + 32 * unit});
		// The text stands in its box when the estimate is right.
		const Point2D start{corner.x + 40 * unit, corner.y + 4 * unit};
		kit.setColor({1, 0.8f, 0.2f, 1});
		kit.setLineWidth(1);
		kit.lineLoop({start, {start.x + size.x * unit, start.y}, {start.x + size.x * unit, start.y + size.y * unit}, {start.x, start.y + size.y * unit}});
		kit.setColor({1, 1, 1, 1});
		kit.text(text, start, OverlayTextAlign::LeftBottom);
		// The value as a line from the left.
		kit.lines({{canvas.x1, canvas.y2 - 3 * unit}, {canvas.x1 + value * (canvas.x2 - canvas.x1), canvas.y2 - 3 * unit}});
	}

	ParameterId row_;
	ArbitraryParam<Note> note_;
	ImageBuffer image_{fourColors()};
};

class ProbePanels final : public Effect {
	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe Panels";
		effect.matchName = "BELI AEGrip Probe Panels";
		effect.category = "AEGrip Probes";
		effect.version = {0, 1, 0};
		effect.about = "Draws controls and logs their events.";
		effect.drawsOverlay = true;
		effect.updatesParameterUI = true;
	}

	void declareParams(ParamDeclarations& params) override
	{
		first_ = params.arbitrary<Note>(1, "First row").defaultValue(Note{0.25}).control(200, 44);
		second_ = params.arbitrary<Note>(2, "Second row").defaultValue(Note{0.75}).control(200, 44);
		overlay_ = params.arbitrary<Note>(3, "Overlay").defaultValue(Note{0.5});
		shown_ = params.point(4, "Shown point").defaultValue(Point2D{25, 50});
		hides_ = params.checkbox(5, "Hide the other point").defaultValue(true).notifies().notAnimated();
		other_ = params.point(6, "Other point").defaultValue(Point2D{75, 50});
		color_ = params.color(7, "Color").defaultValue(RGB{0, 0.5, 1});
	}

	Error updateParamsUI(ParamAppearance& params, const Instance&) const override { return params.setHidden(other_, params.value(hides_)); }

	std::unique_ptr<EffectControl> createOverlay(UiParameters& params) const override { return std::make_unique<Control>(kOverlay, params, overlay_); }
	std::unique_ptr<EffectControl> createControl(ParameterId id, UiParameters& params) const override
	{
		return std::make_unique<Control>(id, params, id == first_.id ? first_ : second_);
	}

	ArbitraryParam<Note> first_;
	ArbitraryParam<Note> second_;
	ArbitraryParam<Note> overlay_;
	PointParam shown_;
	CheckboxParam hides_;
	PointParam other_;
	ColorParam color_;
};

}  // namespace

AEGRIP_PROBE(ProbePanels, {.name = "Panels", .drawsInPremiere = true})
