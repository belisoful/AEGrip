// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Events and drawing in the panels of the mini host.
#include "Scripted.hpp"

#include "../minihost/Panels.hpp"

#include <aegrip/ae/ui/EffectControl.hpp>

#include <cmath>

using namespace scripted;
using namespace aegrip;
using minihost::Drawing;
using minihost::Panel;
using minihost::Place;
using minihost::View;

namespace {

/*! A part that covers the canvas and does what a test wants. */
struct Hooks {
	std::function<void(DrawKit&, const OverlayGeometry&)> draw;
	std::function<bool(UiParameters&, const Point2D&, OverlayModifiers)> drag;
	std::function<bool(UiParameters&, int, OverlayModifiers)> key;
	std::function<void()> hit;
};

class AnyPart final : public OverlayPart {
public:
	AnyPart(UiParameters& params, const Hooks& hooks) : OverlayPart(1), params_(params), hooks_(hooks) {}
	bool hitTest(const Point2D&, const OverlayGeometry&) override
	{
		if (hooks_.hit) {
			hooks_.hit();
		}
		return true;
	}
	bool drag(const Point2D& p, const Point2D&, OverlayModifiers m, const OverlayGeometry&) override { return hooks_.drag && hooks_.drag(params_, p, m); }
	bool keyDown(int key, OverlayModifiers m, const OverlayGeometry&) override { return hooks_.key && hooks_.key(params_, key, m); }
	void draw(DrawKit& kit, bool, const OverlayGeometry& geometry) override
	{
		if (hooks_.draw) {
			hooks_.draw(kit, geometry);
		}
	}

private:
	UiParameters& params_;
	const Hooks& hooks_;
};

class Panels : public Bridge {
protected:
	/*! Loads an effect with an overlay and a control in the gradient's row. */
	void open(View view = {}, Options options = {})
	{
		script.describe = [](EffectDescriptor& d) { d.drawsOverlay = true; };
		script.control = [this](const Everything& e, ParameterId id, UiParameters& params) {
			effect = &e;
			made.push_back(id);
			auto control = std::make_unique<EffectControl>(params);
			control->addPart(std::make_unique<AnyPart>(params, hooks));
			return control;
		};
		ASSERT_EQ(load(std::move(options)), PF_Err_NONE) << plugin->message;
		applied = std::make_unique<AppliedEffect>(*plugin, layer());
		view_ = view;
	}
	Panel& panel()
	{
		if (panel_ == nullptr) {
			panel_ = std::make_unique<Panel>(*applied, view_);
		}
		return *panel_;
	}
	void TearDown() override
	{
		panel_.reset();
		applied.reset();
		Bridge::TearDown();
	}

	Hooks hooks;
	const Everything* effect{nullptr};
	std::vector<ParameterId> made;
	std::unique_ptr<AppliedEffect> applied;

	std::unique_ptr<Panel> panel_;
	View view_;
};

View inEffectControls()
{
	View view;
	view.window = PF_Window_EFFECT;
	return view;
}

void expectNear(const Place& a, const Place& b, double tolerance = 0.01)
{
	EXPECT_NEAR(a.x, b.x, tolerance);
	EXPECT_NEAR(a.y, b.y, tolerance);
}

}  // namespace

TEST_F(Panels, ADrawingFollowsTheLayerInTheComposition)
{
	View view;
	view.zoom = 2;
	view.origin = {30, 40};
	view.layerScale = 1.5;
	view.layerAngle = 30;
	view.layerPosition = {100, 20};
	open(view);
	hooks.draw = [](DrawKit& kit, const OverlayGeometry& g) {
		EXPECT_NEAR(g.unitsPerPixel(), 1.0 / 3, 1e-3);
		kit.lineStrip({{0, 30}, {40, 0}});
	};
	const std::vector<Drawing> drawn = panel().draw();
	ASSERT_EQ(drawn.size(), 2u) << "the shadow, then the line";
	const std::vector<Place>& line = drawn[1].runs.at(0);
	expectNear(line.at(0), panel().fromLayer({0, 0}));
	expectNear(line.at(1), panel().fromLayer({40, 30}));
	EXPECT_NEAR(drawn[0].runs[0][0].x - line[0].x, 1, 1e-3);
	EXPECT_NEAR(drawn[0].runs[0][0].y - line[0].y, 2, 1e-3);
	EXPECT_EQ(drawn[0].color.red, 0.1f);
}

TEST_F(Panels, APixelThatIsNotSquareKeepsItsPlace)
{
	View view;
	view.window = PF_Window_LAYER;
	open(view);
	applied->pixelAspect = {2, 1};
	hooks.draw = [](DrawKit& kit, const OverlayGeometry& g) {
		EXPECT_EQ(g.imageBounds, (RectD{0, 0, 80, 30}));
		kit.lineStrip({{0, 30}, {80, 0}});
	};
	const std::vector<Drawing> drawn = panel().draw();
	ASSERT_EQ(drawn.size(), 2u);
	expectNear(drawn[1].runs[0][1], {40, 30});
}

TEST_F(Panels, ADragWritesAValueTheRenderSees)
{
	open();
	hooks.drag = [this](UiParameters& params, const Point2D& p, OverlayModifiers) { return params.set(effect->radius, p.x).ok(); };
	EXPECT_TRUE(panel().click({5, 5}).drags);
	const minihost::Answer moved = panel().drag({12, 5});
	EXPECT_TRUE(moved.handled() && moved.drags && moved.redraws);
	EXPECT_TRUE(has(moved.flags, PF_EO_UPDATE_NOW));
	EXPECT_EQ(applied->state.values[kRadius].u.fs_d.value, 12);
	EXPECT_FALSE(panel().drag({20, 5}, true).drags);
	EXPECT_EQ(applied->state.values[kRadius].u.fs_d.value, 20);
}

TEST_F(Panels, ADragThatArrivesAsAClickContinues)
{
	open();
	int hits = 0;
	hooks.hit = [&] { ++hits; };
	hooks.drag = [this](UiParameters& params, const Point2D& p, OverlayModifiers) { return params.set(effect->radius, p.x).ok(); };
	EXPECT_TRUE(panel().drag({5, 5}, false, PF_Mod_NONE, PF_Event_DO_CLICK).drags) << "no drag runs, so this is a press";
	EXPECT_EQ(hits, 1);
	EXPECT_TRUE(panel().drag({12, 5}, false, PF_Mod_NONE, PF_Event_DO_CLICK).drags);
	EXPECT_FALSE(panel().drag({14, 5}, true, PF_Mod_NONE, PF_Event_DO_CLICK).drags);
	EXPECT_EQ(applied->state.values[kRadius].u.fs_d.value, 14);
	EXPECT_EQ(hits, 1);
}

TEST_F(Panels, APointIsWrittenInLayerPixels)
{
	View view;
	view.zoom = 2;
	view.layerPosition = {10, 0};
	open(view);
	hooks.drag = [this](UiParameters& params, const Point2D& p, OverlayModifiers) { return params.setPoint(effect->center.id, 0, p); };
	panel().click({40, 40});
	panel().drag({60, 44}, true);
	EXPECT_NEAR(applied->state.values[kCenter].u.td.x_value / 65536.0, 20, 0.01);
	EXPECT_NEAR(applied->state.values[kCenter].u.td.y_value / 65536.0, 22, 0.01);
}

TEST_F(Panels, ARowInTheEffectControlsPanelHasItsOwnControl)
{
	open(inEffectControls());
	EXPECT_TRUE(has(plugin->params[kGradient].ui_flags, PF_PUI_CONTROL));
	EXPECT_FALSE(has(plugin->params[kGradient].ui_flags, PF_PUI_NO_ECW_UI));
	EXPECT_EQ(plugin->params[kGradient].ui_width, 200);
	hooks.draw = [](DrawKit& kit, const OverlayGeometry& g) {
		EXPECT_EQ(g.imageBounds, (RectD{0, 0, 200, 80}));
		kit.rectangle({0, 0}, {200, 80});
	};
	const std::vector<Drawing> drawn = panel().draw(kGradient);
	ASSERT_EQ(drawn.size(), 1u) << "a control has no shadow";
	const Place corner = panel().row(kGradient);
	expectNear(drawn[0].runs[0][0], {corner.x, corner.y + 80});
	EXPECT_EQ(drawn[0].clip.left, static_cast<int>(corner.x));
	EXPECT_EQ(drawn[0].clip.height, 80);
	EXPECT_TRUE(panel().draw(kRadius).empty());
	EXPECT_EQ(made, std::vector<ParameterId>{11});
}

TEST_F(Panels, ADragInARowWritesAnArbitraryValue)
{
	open(inEffectControls());
	hooks.drag = [this](UiParameters& params, const Point2D& p, OverlayModifiers) { return params.set(effect->gradient, Gradient{p.x / 200, p.y / 80}).ok(); };
	std::vector<Gradient> rendered;
	script.render = [&](const Everything& e, const RenderFrame& frame) { return rendered.push_back(frame.value(e.gradient)), frame.copy(Everything::kInput); };
	const Place corner = panel().row(kGradient);
	EXPECT_TRUE(panel().click({corner.x + 10, corner.y + 10}, 1, PF_Mod_NONE, kGradient).drags);
	EXPECT_TRUE(panel().drag({corner.x + 100, corner.y + 20}, true).handled()) << "the host names no row in a drag";
	applied->render();
	EXPECT_EQ(rendered, std::vector<Gradient>{(Gradient{0.5, 0.75})});
}

TEST_F(Panels, KeysAndModifiersArriveInTheControlsWords)
{
	open();
	std::vector<std::pair<int, int>> keys;
	hooks.key = [&](UiParameters& params, int key, OverlayModifiers m) {
		keys.emplace_back(key, m.bits);
		return key == kOverlayKeyDelete && params.set(effect->radius, 1).ok();
	};
	EXPECT_FALSE(panel().key(static_cast<PF_KeyCode>(PF_KEYCODE_FLAG_Printable) | 'A', PF_Mod_SHIFT_KEY).handled());
	EXPECT_TRUE(panel().key(PF_ControlCode_Delete, PF_Mod_CMD_CTRL_KEY).handled());
	panel().key(PF_ControlCode_Left, PF_Mod_OPT_ALT_KEY);
	panel().key(PF_ControlCode_F1 + 1);
	const auto bit = [](OverlayModifier m) { return static_cast<int>(m); };
	const int command = bit(kOverlayMacConvention ? OverlayModifier::Command : OverlayModifier::Control);
	EXPECT_EQ(keys, (std::vector<std::pair<int, int>>{{'A', bit(OverlayModifier::Shift)}, {kOverlayKeyDelete, command}, {0xFF51, bit(OverlayModifier::Alt)}, {0xFFBF, 0}}));
}

TEST_F(Panels, ThePointerGetsAFingerOverAPart)
{
	open();
	const minihost::Answer over = panel().hover({5, 5});
	EXPECT_EQ(over.cursor, PF_Cursor_FINGER_POINTER);
	EXPECT_TRUE(over.redraws);
	EXPECT_FALSE(has(over.flags, PF_EO_UPDATE_NOW)) << "a highlight can wait";
	EXPECT_TRUE(panel().hover({6, 5}).handled());
	EXPECT_FALSE(panel().hover({7, 5}).redraws);
}

TEST_F(Panels, TheEffectsDataChangesFromAControl)
{
	open();
	hooks.drag = [](UiParameters& params, const Point2D&, OverlayModifiers) { return params.editInstance().edit<Note>().text = "drawn", true; };
	std::string rendered;
	script.render = [&](const Everything&, const RenderFrame& frame) { return rendered = frame.instanceData<Note>().text, frame.copy(Everything::kInput); };
	panel().click({5, 5});
	panel().drag({6, 5}, true);
	EXPECT_TRUE(has(applied->lastFlags, PF_OutFlag_FORCE_RERENDER));
	applied->render();
	EXPECT_EQ(rendered, "drawn");
	panel().hover({5, 5});
	EXPECT_FALSE(has(applied->lastFlags, PF_OutFlag_FORCE_RERENDER)) << "a look at the panel renders nothing";
}

TEST_F(Panels, AFailureInAClickIsShownAndOneInADrawingIsNot)
{
	open();
	hooks.draw = [](DrawKit&, const OverlayGeometry&) { throw std::runtime_error("no drawing"); };
	hooks.key = [](UiParameters&, int, OverlayModifiers) -> bool { throw std::runtime_error("no key"); };
	panel().draw();
	EXPECT_TRUE(panel().message.empty()) << panel().message;
	panel().key(PF_ControlCode_Home);
	EXPECT_FALSE(panel().message.empty());
}

TEST_F(Panels, TheHostsRefusalToDrawIsKept)
{
	open();
	int draws = 0;
	hooks.draw = [&](DrawKit&, const OverlayGeometry&) { ++draws; };
	panel().draw(0, PF_EI_DONT_DRAW);
	panel().noReference = true;
	panel().draw();
	EXPECT_EQ(draws, 0);
}

TEST_F(Panels, EachPanelHasItsOwnControl)
{
	open();
	panel().draw();
	{
		Panel second(*applied);
		second.draw();
		second.draw();
		EXPECT_EQ(made.size(), 2u);
	}
	panel().draw();
	EXPECT_EQ(made.size(), 2u);
	EXPECT_EQ(panel().send(PF_Event_IDLE).flags, PF_EO_NONE);
}

TEST_F(Panels, EveryShapeReachesDrawbot)
{
	open();
	panel().screenScale = 2;
	double ratio = 0;
	hooks.draw = [&](DrawKit& kit, const OverlayGeometry& g) {
		ratio = g.screenPixelRatio;
		EXPECT_EQ(kit.standardColor(OverlayColorRole::Text).r, 0.9f);
		kit.setColor({1, 0, 0, 0.5f});
		kit.setLineWidth(3);
		kit.setStipple(OverlayStipple::Dash);
		kit.lines({{0, 0}, {1, 0}, {5, 5}, {6, 5}, {9, 9}});
		kit.setStipple(OverlayStipple::Solid);
		kit.setLineWidth(0);
		kit.ellipse({10, 0}, {30, 10});
		kit.lineLoop({{0, 0}, {5, 0}, {5, 5}});
		kit.polygon({{0, 0}, {5, 0}, {5, 5}});
		kit.polygon({{0, 0}, {5, 0}});
		kit.lineStrip({{0, 0}});
		kit.text("A\xC3\xA9\xF0\x9F\x98\x80\xFF", {20, 10}, OverlayTextAlign::RightTop);
		EXPECT_EQ(kit.textSize("ab").y, 10);
	};
	const std::vector<Drawing> drawn = panel().draw();
	EXPECT_EQ(ratio, 2);
	ASSERT_EQ(drawn.size(), 9u) << "a shadow under each outline and text";
	EXPECT_EQ(drawn[1].runs.size(), 2u);
	EXPECT_EQ(drawn[1].width, 3);
	EXPECT_EQ(drawn[1].dashes, (std::vector<float>{12, 12}));
	EXPECT_EQ(drawn[1].color.alpha, 0.5f);
	EXPECT_EQ(drawn[3].width, 1);
	EXPECT_TRUE(drawn[3].closed && drawn[3].dashes.empty());
	for (const Place& p : drawn[3].runs[0]) {
		EXPECT_NEAR(std::hypot((p.x - 20) / 10, (p.y - 25) / 5), 1, 1e-3);
	}
	EXPECT_TRUE(drawn[5].closed);
	EXPECT_EQ(drawn[6].op, "fill");
	EXPECT_EQ(drawn[8].text, u"A\u00E9\U0001F600\uFFFD");
	EXPECT_EQ(drawn[8].alignment, kDRAWBOT_TextAlignment_Right);
	expectNear(drawn[8].at, {20, 28});
}

TEST_F(Panels, AnImageLandsUprightInTheLayoutTheHostPrefers)
{
	open();
	// The lower row is red and the upper one is green.
	ImageDesc desc;
	desc.bounds = {0, 0, 2, 2};
	desc.components = Components::RGBA;
	desc.depth = BitDepth::UInt8;
	std::uint8_t pixels[16]{255, 0, 0, 255, 255, 0, 0, 255, 0, 255, 0, 255, 0, 255, 0, 255};
	hooks.draw = [&](DrawKit& kit, const OverlayGeometry&) { kit.image(ImageView{desc, pixels, 8}, {10, 10}, {14, 14}); };
	for (const bool bgra : {true, false}) {
		panel().prefersBgra = bgra;
		const std::vector<Drawing> drawn = panel().draw();
		ASSERT_EQ(drawn.size(), 1u);
		const Drawing& image = drawn[0];
		EXPECT_EQ(image.at, (Place{10, 16}));
		ASSERT_EQ(image.columns, 4);
		ASSERT_EQ(image.rows, 4);
		EXPECT_EQ(image.layout, bgra ? kDRAWBOT_PixelLayout_32BGRA_Premul : kDRAWBOT_PixelLayout_32ARGB_Premul);
		const std::vector<std::uint8_t> green = bgra ? std::vector<std::uint8_t>{0, 255, 0, 255} : std::vector<std::uint8_t>{255, 0, 255, 0};
		const std::vector<std::uint8_t> red = bgra ? std::vector<std::uint8_t>{0, 0, 255, 255} : std::vector<std::uint8_t>{255, 255, 0, 0};
		EXPECT_EQ(std::vector<std::uint8_t>(image.pixels.begin(), image.pixels.begin() + 4), green);
		EXPECT_EQ(std::vector<std::uint8_t>(image.pixels.end() - 4, image.pixels.end()), red);
	}
}
