// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The overlay of an effect in OfxGrip's model, in the panels of the mini host.
#include "OfxModel.hpp"

#include "../minihost/Panels.hpp"

#include <aegrip/core/CurveSetEditor.hpp>
#include <aegrip/core/Dialogs.hpp>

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

/*! Answers every text dialog. */
class Answering final : public aegrip::Dialogs {
public:
	std::optional<std::string> text(const aegrip::TextPrompt&) override { return "Answer"; }
	std::optional<std::size_t> menu(const std::vector<aegrip::ViewMenuItem>&) override { return std::nullopt; }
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

// ---- the rows of the Effect Controls panel ----------------------------------------------------------------------

class OfxGripRows : public OfxGripPanel {
protected:
	void SetUp() override
	{
		OfxGripPanel::SetUp();
		aegrip::setDialogs(std::make_shared<Answering>());
		script.context = [this](ContextDescriptor& context) {
			title = context.params().addString("title").id(5).label("Title").defaultValue("Hello");
			shape = context.params().addParametric("shape").id(6).label("Shape").curves(2).curveLabels({"Red", "Green"}).range(0, 2);
			status = context.params().addString("status").id(7).label("Status").defaultValue("Idle").mode(StringMode::Label);
		};
		script.changed = [this](ImageEffect& effect, const InstanceChangedArgs& change) {
			changed.push_back(change.name);
			return change.name == "title" ? effect.params().set(status, "Named") : Error::none();
		};
		ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
		applied = std::make_unique<AppliedEffect>(*plugin, layer());
		View view;
		view.window = PF_Window_EFFECT;
		panel = std::make_unique<Panel>(*applied, view);
	}
	void TearDown() override
	{
		aegrip::setDialogs(nullptr);
		OfxGripPanel::TearDown();
	}
	std::vector<std::u16string> texts(A_long id)
	{
		std::vector<std::u16string> out;
		for (const Drawing& each : panel->draw(index(id))) {
			if (each.op == "text") {
				out.push_back(each.text);
			}
		}
		return out;
	}
	StringParam title;
	StringParam status;
	ParametricParam shape;
	std::vector<std::string> changed;
};

TEST_F(OfxGripRows, ATextIsEditedInItsRowAndACaptionShowsWhatACommandWrote)
{
	const int row = index(5);
	const minihost::Place corner = panel->row(row);
	EXPECT_EQ(texts(5), std::vector<std::u16string>{u"Hello"});
	EXPECT_EQ(texts(7), std::vector<std::u16string>{u"Idle"});
	panel->click({corner.x + 5, corner.y + 5}, 1, PF_Mod_NONE, row);
	panel->drag({corner.x + 5, corner.y + 5}, true);
	EXPECT_EQ(changed, std::vector<std::string>{"title"});
	EXPECT_EQ(texts(5), std::vector<std::u16string>{u"Answer"});
	EXPECT_EQ(texts(7), std::vector<std::u16string>{u"Named"});
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	EXPECT_EQ(title.in(seen.back()), "Answer");
}

TEST_F(OfxGripRows, ACurveIsEditedInItsRow)
{
	const int row = index(6);
	const PF_ParamDef& declared = plugin->params.at(static_cast<std::size_t>(row));
	const aegrip::WindowSize size{static_cast<double>(declared.ui_width), static_cast<double>(declared.ui_height)};
	aegrip::CurveSetEditor twin(std::vector<aegrip::CurveChannel>{{"1", "Red"}, {"2", "Green"}});
	twin.setSize(size);
	const RectD strip = twin.stripBounds(1);
	const minihost::Place corner = panel->row(row);
	const auto at = [&](double x, double y) { return minihost::Place{corner.x + strip.x1 + strip.width() * x, corner.y + size.height - (strip.y1 + strip.height() * y)}; };
	EXPECT_TRUE(panel->click(at(0.5, 0.5), 1, PF_Mod_NONE, row).drags);
	panel->drag(at(0.5, 0.8));
	EXPECT_TRUE(changed.empty()) << "the gesture goes on";
	panel->drag(at(0.5, 0.8), true);
	EXPECT_EQ(changed, std::vector<std::string>{"shape"});
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	EXPECT_GT(shape.in(seen.back(), 1, 1.0), 0.65) << "the middle of a range from 0 to 2";
	EXPECT_NEAR(shape.in(seen.back(), 0, 1.0), 0.5, 0.02) << "the other curve stays";
}
