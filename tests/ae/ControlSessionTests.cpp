// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect's controls without a host: places, values, and the course of a drag.
#include "Sample.hpp"

#include <aegrip/ae/ui/ContentControl.hpp>
#include <aegrip/ae/ui/ControlSession.hpp>

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

using namespace sample;

namespace {

/*! A layer of 200 by 100 pixels, shown at a zoom. A zoom of zero hides it. */
class ZoomMap final : public CanvasMap {
public:
	explicit ZoomMap(double zoom) : zoom_(zoom) {}
	RectD bounds() const override { return {0, 0, 200, 100}; }
	Point2D toPanel(const Point2D& canvas) const override { return {10 + canvas.x * zoom_, 20 + (100 - canvas.y) * zoom_}; }
	std::optional<Point2D> toCanvas(const Point2D& panel) const override
	{
		if (zoom_ == 0) {
			return std::nullopt;
		}
		return Point2D{(panel.x - 10) / zoom_, 100 - (panel.y - 20) / zoom_};
	}

private:
	double zoom_;
};

/*! A handle whose x is the radius and that counts what happens to it. */
class RadiusHandle final : public OverlayPart {
public:
	RadiusHandle(UiParameters& params, FloatSliderParam radius) : OverlayPart(1), params_(params), radius_(radius) {}
	bool hitTest(const Point2D& p, const OverlayGeometry& geometry) override { return std::abs(p.x - params_.value(radius_)) <= 5 * geometry.unitsPerPixel() && std::abs(p.y - 50) <= 5 * geometry.unitsPerPixel(); }
	bool drag(const Point2D& p, const Point2D&, OverlayModifiers, const OverlayGeometry&) override
	{
		++drags;
		return params_.set(radius_, p.x).ok();
	}
	bool doubleClick(const Point2D&, OverlayModifiers, const OverlayGeometry&) override
	{
		++doubles;
		return true;
	}
	bool keyDown(int key, OverlayModifiers, const OverlayGeometry&) override
	{
		return key == kOverlayKeyDelete && params_.set(radius_, 0).ok();
	}
	void draw(DrawKit& kit, bool, const OverlayGeometry& geometry) override { kit.text(std::to_string(geometry.screenPixelRatio), {params_.value(radius_), 50}, OverlayTextAlign::Center); }

	int drags{0};
	int doubles{0};

private:
	UiParameters& params_;
	FloatSliderParam radius_;
};

class Session : public ::testing::Test {
protected:
	ControlAccess access(bool writable = true, ControlPanel panel = ControlPanel::Composition)
	{
		ControlAccess out;
		out.host = &host;
		out.panel = panel;
		out.writable = writable;
		return out;
	}
	ControlReply send(ControlAction action, Point2D at, int clicks = 1, int key = 0)
	{
		ControlEvent event;
		event.action = action;
		event.point = at;
		event.clicks = clicks;
		event.keySymbol = key;
		const bool writes = action == ControlAction::Press || action == ControlAction::Drag || action == ControlAction::Release || action == ControlAction::Key;
		return session.handle(event, access(writes), map);
	}
	double radius() { return ParamReader(declared.declaration->params(), host).value(declared.effect->radius); }

	Declared declared = declare();
	TableHost host{afterEffects()};
	ZoomMap map{2};
	RadiusHandle* handle{nullptr};
	int made{0};
	ControlSession session{declared.declaration->params(), [this](UiParameters& params) {
		                       ++made;
		                       auto control = std::make_unique<EffectControl>(params);
		                       auto part = std::make_unique<RadiusHandle>(params, declared.effect->radius);
		                       handle = part.get();
		                       control->addPart(std::move(part));
		                       return control;
	                       }};
};

const Point2D kOnHandle{10 + 10 * 2, 20 + 50 * 2};

}  // namespace

TEST_F(Session, ADragWritesTheValueAndEndsWithTheButton)
{
	const ControlReply press = send(ControlAction::Press, kOnHandle);
	EXPECT_TRUE(press.handled);
	EXPECT_TRUE(press.drags);
	const ControlReply drag = send(ControlAction::Drag, {kOnHandle.x + 40, kOnHandle.y});
	EXPECT_TRUE(drag.handled && drag.drags && drag.redraw);
	EXPECT_EQ(radius(), 30);
	const ControlReply release = send(ControlAction::Release, {kOnHandle.x + 60, kOnHandle.y});
	EXPECT_TRUE(release.handled);
	EXPECT_FALSE(release.drags);
	EXPECT_EQ(radius(), 40);
	EXPECT_EQ(send(ControlAction::Drag, kOnHandle), ControlReply{}) << "no drag runs";
	EXPECT_EQ(made, 1);
}

TEST_F(Session, APressBesideThePartsStaysWithTheHost)
{
	EXPECT_EQ(send(ControlAction::Press, {200, 40}), ControlReply{});
	EXPECT_TRUE(host.values.empty());
}

TEST_F(Session, TheHostsClickCountMakesADoubleClick)
{
	send(ControlAction::Press, kOnHandle);
	send(ControlAction::Release, kOnHandle);
	send(ControlAction::Press, kOnHandle);
	send(ControlAction::Release, kOnHandle);
	EXPECT_EQ(handle->doubles, 0) << "two single clicks";
	send(ControlAction::Press, kOnHandle, 2);
	EXPECT_EQ(handle->doubles, 1);
}

TEST_F(Session, ALostReleaseEndsWithTheNextPressOrPanel)
{
	send(ControlAction::Press, kOnHandle);
	EXPECT_EQ(send(ControlAction::Cancel, {}), ControlReply{});
	EXPECT_FALSE(session.control()->dragging());
	send(ControlAction::Press, kOnHandle);
	EXPECT_TRUE(send(ControlAction::Press, kOnHandle).drags);
	EXPECT_TRUE(send(ControlAction::Drag, {kOnHandle.x + 2, kOnHandle.y}).drags);
	EXPECT_EQ(radius(), 11);
}

TEST_F(Session, ThePointerOverAPartChangesTheCursorAndRedrawsOnce)
{
	const ControlReply first = send(ControlAction::Hover, kOnHandle);
	EXPECT_EQ(first.cursor, Cursor::Finger);
	EXPECT_TRUE(first.redraw);
	EXPECT_FALSE(send(ControlAction::Hover, kOnHandle).redraw);
	EXPECT_TRUE(send(ControlAction::Exit, {}).redraw);
	EXPECT_EQ(send(ControlAction::Hover, {200, 40}), ControlReply{});
}

TEST_F(Session, AKeyReachesTheParts)
{
	EXPECT_TRUE(send(ControlAction::Key, {}, 1, kOverlayKeyDelete).handled);
	EXPECT_EQ(radius(), 0);
	EXPECT_EQ(send(ControlAction::Key, {}, 1, 'A'), ControlReply{});
}

TEST_F(Session, ALayerWithoutASizeGetsNoEventsAndNoDrawing)
{
	map = ZoomMap(0);
	EXPECT_EQ(send(ControlAction::Press, {10, 20}), ControlReply{});
	RecordingDrawKit kit;
	session.draw(kit, 0, 1, access(false), map);
	EXPECT_TRUE(kit.records.empty());
}

TEST_F(Session, ADrawingKnowsTheScreen)
{
	RecordingDrawKit kit;
	session.draw(kit, 0, 2, access(false), map);
	ASSERT_EQ(kit.count("text"), 1u);
	EXPECT_EQ(kit.records.back().text, std::to_string(2.0));
	EXPECT_EQ(map.unitsPerPixel(), (Point2D{0.5, 0.5}));
}

TEST_F(Session, ADragThatEndsAtANewPlaceTakesItsContentThere)
{
	struct Content final : ViewContent {
		void draw(DrawKit&) override {}
		void mouseDown(const ViewMouse& mouse) override { places.push_back(mouse.position.x); }
		void mouseDragged(const ViewMouse& mouse) override { places.push_back(mouse.position.x); }
		void mouseUp(const ViewMouse&) override { places.push_back(-1); }
		std::vector<double> places;
	};
	const auto content = std::make_shared<Content>();
	ControlSession shown(declared.declaration->params(), [&](UiParameters& params) { return std::make_unique<ContentControl>(params, content); });
	const auto report = [&](ControlAction action, double x) {
		ControlEvent event;
		event.action = action;
		event.point = map.toPanel({x, 50});
		event.clicks = 1;
		shown.handle(event, access(), map);
	};
	report(ControlAction::Press, 10);
	report(ControlAction::Release, 40);
	report(ControlAction::Press, 20);
	report(ControlAction::Drag, 30);
	report(ControlAction::Release, 30);
	EXPECT_EQ(content->places, (std::vector<double>{10, 40, -1, 20, 30, -1}));
}

TEST_F(Session, NoControlAnswersNothing)
{
	int calls = 0;
	ControlSession empty(declared.declaration->params(), [&](UiParameters&) -> std::unique_ptr<EffectControl> { return ++calls, nullptr; });
	ControlEvent press;
	press.action = ControlAction::Press;
	EXPECT_EQ(empty.handle(press, access(), map), ControlReply{});
	EXPECT_EQ(empty.handle(press, access(), map), ControlReply{});
	EXPECT_EQ(calls, 1);
}

TEST_F(Session, PointsAndAnglesSpeakTheCanvasLanguage)
{
	UiParameters params(declared.declaration->params());
	ControlAccess stretched = access();
	stretched.pixelAspect = 2;
	const UiParameters::Loan loan(params, stretched);
	const Everything& e = *declared.effect;
	Point2D point;
	ASSERT_TRUE(params.getPoint(e.center.id, 0, point));
	EXPECT_EQ(point, (Point2D{200, 50}));
	ASSERT_TRUE(params.setPoint(e.center.id, 0, {20, 90}));
	EXPECT_EQ(params.value(e.center), (Point2D{10, 10})) << "layer pixels count down";
	double number = 0;
	ASSERT_TRUE(params.getNumber(e.angle.id, 0, number));
	EXPECT_NEAR(number, -std::numbers::pi / 4, 1e-12) << "clockwise degrees";
	ASSERT_TRUE(params.setNumber(e.angle.id, 0, std::numbers::pi / 2));
	EXPECT_NEAR(params.value(e.angle), -90, 1e-9);
	ASSERT_TRUE(params.setNumber(e.invert.id, 0, 1));
	ASSERT_TRUE(params.getNumber(e.invert.id, 0, number));
	EXPECT_EQ(number, 1);
	ASSERT_TRUE(params.setNumber(e.mode.id, 0, 1));
	ASSERT_TRUE(params.getNumber(e.mode.id, 0, number));
	EXPECT_EQ(number, 1);
	ASSERT_TRUE(params.setNumber(e.radius.id, 0, 12.5));
	EXPECT_EQ(params.value(e.radius), 12.5);
}

TEST_F(Session, AParameterOfAnotherTypeIsRefused)
{
	UiParameters params(declared.declaration->params());
	const UiParameters::Loan loan(params, access());
	const Everything& e = *declared.effect;
	Point2D point;
	double number = 0;
	EXPECT_FALSE(params.getPoint(e.radius.id, 0, point));
	EXPECT_FALSE(params.setPoint(99, 0, point));
	EXPECT_FALSE(params.getNumber(e.center.id, 0, number));
	EXPECT_FALSE(params.setNumber(e.gradient.id, 0, 1));
}

TEST_F(Session, AfterEffectsDrawsThePointsHandleOverTheLayerOnly)
{
	UiParameters params(declared.declaration->params());
	const Everything& e = *declared.effect;
	{
		const UiParameters::Loan loan(params, access());
		EXPECT_TRUE(params.hostDrawsHandle(e.center.id));
		EXPECT_FALSE(params.hostDrawsHandle(e.radius.id));
	}
	const UiParameters::Loan loan(params, access(true, ControlPanel::EffectControls));
	EXPECT_FALSE(params.hostDrawsHandle(e.center.id));
}

TEST_F(Session, NothingIsWrittenOutsideAClickADragOrAKey)
{
	UiParameters params(declared.declaration->params());
	EXPECT_THROW(params.value(declared.effect->radius), AEGripException);
	EXPECT_THROW(params.instance(), AEGripException);
	const UiParameters::Loan loan(params, access(false));
	EXPECT_EQ(params.set(declared.effect->radius, 3).code(), ErrorCode::WrongPhase);
	EXPECT_THROW(params.editInstance(), AEGripException);
	EXPECT_TRUE(host.values.empty());
}

TEST_F(Session, AChangeOfTheEffectsDataIsNoted)
{
	Instance instance = Instance::create(declared.declaration->descriptor().sequenceType);
	UiParameters params(declared.declaration->params());
	ControlAccess lent = access();
	lent.instance = [&]() -> Instance& { return instance; };
	{
		const UiParameters::Loan loan(params, lent);
		EXPECT_EQ(params.instance().data<Note>().text, "new");
		EXPECT_FALSE(params.instanceEdited());
		params.editInstance().edit<Note>().text = "drawn";
	}
	EXPECT_TRUE(params.instanceEdited());
	EXPECT_EQ(instance.data<Note>().text, "drawn");
	const UiParameters::Loan next(params, lent);
	EXPECT_FALSE(params.instanceEdited());
}

TEST_F(Session, AnEventInsideAnEventLeavesTheOuterOneAsItWas)
{
	Instance instance = Instance::create(declared.declaration->descriptor().sequenceType);
	UiParameters params(declared.declaration->params());
	ControlAccess lent = access();
	lent.instance = [&]() -> Instance& { return instance; };
	{
		const UiParameters::Loan click(params, lent);
		params.editInstance();
		{
			// The host draws the panel behind a dialog that the click opened.
			const UiParameters::Loan draw(params, access(false));
			EXPECT_FALSE(params.isWritable());
			EXPECT_FALSE(params.instanceEdited());
		}
		EXPECT_TRUE(params.isWritable());
		EXPECT_TRUE(params.instanceEdited());
		EXPECT_FALSE(params.set(declared.effect->radius, 7));
	}
	EXPECT_TRUE(params.instanceEdited());
	EXPECT_FALSE(params.isWritable());
}

TEST_F(Session, AnEventReportsTheFirstWriteOfAParameterBeforeIt)
{
	ASSERT_TRUE(send(ControlAction::Press, kOnHandle).drags);
	std::vector<ParameterId> reported;
	double before = 0;
	ControlAccess lent = access();
	lent.writes = [&](ParameterId id) {
		reported.push_back(id);
		before = radius();
		return Error::none();
	};
	ControlEvent event;
	event.action = ControlAction::Drag;
	event.point = {kOnHandle.x + 40, kOnHandle.y};
	session.handle(event, lent, map);
	EXPECT_EQ(reported, std::vector<ParameterId>{declared.effect->radius.id});
	EXPECT_EQ(before, 10);
	EXPECT_EQ(radius(), 30);

	lent.writes = [](ParameterId) { return Error::make(ErrorCode::Unsupported, "no"); };
	event.point = {kOnHandle.x + 60, kOnHandle.y};
	session.handle(event, lent, map);
	EXPECT_EQ(radius(), 30);
}

TEST(RowMap, ARowCountsUpFromItsLowerEdge)
{
	const RowMap row(120, 40, 200, 80);
	EXPECT_EQ(row.toPanel({0, 0}), (Point2D{120, 120}));
	EXPECT_EQ(row.toCanvas({320, 40}), (Point2D{200, 80}));
	EXPECT_EQ(row.unitsPerPixel(), (Point2D{1, 1}));
}

TEST(EffectFlags, AnOverlayOrAControlTurnsOnCustomUI)
{
	EXPECT_FALSE(declare().declaration->flags().has(EffectFlag::CustomUI));
	EXPECT_TRUE(declare({}, [](EffectDescriptor& d) { d.drawsOverlay = true; }).declaration->flags().has(EffectFlag::CustomUI));
	auto effect = std::make_unique<Everything>();
	effect->control = [](const Everything&, ParameterId, UiParameters&) { return nullptr; };
	std::vector<Error> problems;
	EXPECT_TRUE(EffectDeclaration::make(std::move(effect), problems)->flags().has(EffectFlag::CustomUI));
}
