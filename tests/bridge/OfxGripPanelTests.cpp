// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The overlay of an effect in OfxGrip's model, in the panels of the mini host.
#include "OfxModel.hpp"

#include "../minihost/Panels.hpp"

using namespace ofxmodel;
using minihost::Drawing;
using minihost::Panel;
using minihost::View;

namespace {

constexpr ParameterId kCenter = 3;
constexpr ParameterId kEnd = 4;

/*! A control with a line from the center to the end. A drag of the line moves both points. */
std::unique_ptr<OverlayControl> line(ImageEffect&, OverlayParameters& parameters)
{
	auto control = std::make_unique<OverlayControl>(parameters);
	control->addPart(std::make_unique<LinePart>(1, kCenter, kEnd));
	return control;
}

class OfxGripPanel : public OfxModel {
protected:
	void open(View view = {})
	{
		script.describe = [](EffectDescriptor& effect) { effect.overlay = true; };
		script.context = [](ContextDescriptor& context) {
			context.params().addDouble2D("center").id(kCenter).doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5});
			context.params().addDouble2D("end").id(kEnd).doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.75, 0.5});
		};
		ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
		applied = std::make_unique<AppliedEffect>(*plugin, layer());
		panel = std::make_unique<Panel>(*applied, view);
	}
	void TearDown() override
	{
		panel.reset();
		applied.reset();
		OfxModel::TearDown();
	}
	double x() { return def(*applied, kCenter).u.td.x_value / 65536.0; }
	double y() { return def(*applied, kCenter).u.td.y_value / 65536.0; }

	std::unique_ptr<AppliedEffect> applied;
	std::unique_ptr<Panel> panel;
};

}  // namespace

TEST_F(OfxGripPanel, ADragMovesThePointsOfALine)
{
	script.overlay = line;
	View view;
	view.zoom = 2;
	open(view);
	EXPECT_TRUE(panel->click(panel->fromLayer({25, 15})).drags);
	EXPECT_TRUE(panel->drag(panel->fromLayer({31, 11})).handled());
	EXPECT_NEAR(x(), 26, 0.02);
	EXPECT_NEAR(y(), 11, 0.02);
	EXPECT_FALSE(panel->drag(panel->fromLayer({35, 8}), true).drags);
	EXPECT_NEAR(x(), 30, 0.02);
	EXPECT_NEAR(y(), 8, 0.02);
	EXPECT_FALSE(panel->click(panel->fromLayer({2, 28})).drags) << "beside the line";
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	EXPECT_NEAR(seen.back().point(kCenter).x, 30, 0.02);
	EXPECT_NEAR(seen.back().point(kCenter).y, 22, 0.02);
}

TEST_F(OfxGripPanel, ADragKeepsItsPlaceWherePixelsAreNotSquare)
{
	script.overlay = line;
	View view;
	view.window = PF_Window_LAYER;
	open(view);
	applied->pixelAspect = {2, 1};
	EXPECT_TRUE(panel->click({25, 15}).drags);
	panel->drag({30, 10}, true);
	EXPECT_NEAR(x(), 25, 0.02);
	EXPECT_NEAR(y(), 10, 0.02);
}

TEST_F(OfxGripPanel, AfterEffectsOwnHandleReplacesAPointsHandle)
{
	script.overlay = [](ImageEffect&, OverlayParameters& parameters) {
		auto control = std::make_unique<OverlayControl>(parameters);
		control->addPart(std::make_unique<PointHandlePart>(1, kCenter));
		return control;
	};
	open();
	EXPECT_TRUE(panel->draw().empty());
	EXPECT_FALSE(panel->click(panel->fromLayer({20, 15})).drags);
}

TEST_F(OfxGripPanel, ADrawingReadsTheValues)
{
	Point2D read;
	class Reader final : public OverlayPart {
	public:
		Reader(OverlayParameters& parameters, Point2D& out) : OverlayPart(1), parameters_(parameters), out_(out) {}
		bool hitTest(const Point2D&, const OverlayGeometry&) override { return false; }
		void draw(DrawKit& kit, bool, const OverlayGeometry&) override
		{
			parameters_.getPoint(kCenter, 0, out_);
			kit.lineStrip({{0, 0}, out_});
		}

	private:
		OverlayParameters& parameters_;
		Point2D& out_;
	};
	script.overlay = [&](ImageEffect&, OverlayParameters& parameters) {
		auto control = std::make_unique<OverlayControl>(parameters);
		control->addPart(std::make_unique<Reader>(parameters, read));
		return control;
	};
	open();
	EXPECT_FALSE(panel->draw().empty());
	EXPECT_EQ(read, (Point2D{20, 15}));
}

TEST_F(OfxGripPanel, AnEffectWithoutAnOverlayDrawsNothing)
{
	open();
	EXPECT_TRUE(panel->draw().empty());
	EXPECT_FALSE(panel->click({20, 15}).drags);
}
