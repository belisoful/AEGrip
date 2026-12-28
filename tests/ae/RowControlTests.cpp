// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The editors and the texts in a parameter's row, without a host.
#include "Sample.hpp"

#include <aegrip/ae/ui/ControlSession.hpp>
#include <aegrip/ae/ui/RowContent.hpp>
#include <aegrip/ae/ui/ValueControls.hpp>
#include <aegrip/core/Dialogs.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <thread>

using namespace sample;

namespace {

/*! An effect with one parameter for each editor. */
class Rows final : public Effect {
public:
	GradientParam ramp;
	CurvesParam curves;
	HistogramParam levels;
	TrackerParam tracker;
	ArbitraryParam<Note> note;
	const std::vector<CurveChannel> channels{{"luma", "Luma"}, {"red", "Red"}};

	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Rows";
		descriptor.matchName = "com.example.rows";
		descriptor.category = "Samples";
	}
	void declareParams(ParamDeclarations& params) override
	{
		const auto size = [](auto builder, WindowSize row) { return builder.control(static_cast<int>(row.width), static_cast<int>(row.height)); };
		ramp = size(params.arbitrary<GradientValue>(1, "Ramp"), kGradientRow);
		curves = size(params.arbitrary<CurvesValue>(2, "Curves"), curvesRow(2));
		levels = size(params.arbitrary<HistogramValue>(3, "Levels"), kHistogramRow);
		tracker = size(params.arbitrary<TrackerValue>(4, "Tracker"), kTrackerRow);
		note = size(params.arbitrary<Note>(5, "Note"), kTextRow);
	}
	std::unique_ptr<EffectControl> createControl(ParameterId id, UiParameters& params) const override
	{
		switch (id) {
		case 1:
			return makeGradientControl(params, access(params, ramp));
		case 2:
			return makeCurvesControl(params, channels, access(params, curves));
		case 3:
			return makeHistogramControl(params, access(params, levels));
		case 4:
			return makeTrackerControl(params, access(params, tracker));
		default:
			return makeTextControl(params, "The note", true, {[this, &params] { return params.value(note).text; }, [this, &params](const std::string& text, bool) { return params.set(note, Note{text}); }});
		}
	}
};

/*! A row at the panel's corner. */
class CornerMap final : public CanvasMap {
public:
	explicit CornerMap(WindowSize size) : size_(size) {}
	RectD bounds() const override { return {0, 0, size_.width, size_.height}; }
	Point2D toPanel(const Point2D& canvas) const override { return {canvas.x, size_.height - canvas.y}; }
	std::optional<Point2D> toCanvas(const Point2D& panel) const override { return Point2D{panel.x, size_.height - panel.y}; }

private:
	WindowSize size_;
};

/*! Dialogs that answer with what a test set. */
class Answering final : public Dialogs {
public:
	std::optional<std::string> text(const TextPrompt& prompt) override
	{
		prompts.push_back(prompt);
		return answer;
	}
	std::optional<std::size_t> menu(const std::vector<ViewMenuItem>& items) override
	{
		titles.clear();
		for (const ViewMenuItem& item : items) {
			titles.push_back(item.title);
		}
		const auto found = std::find(titles.begin(), titles.end(), choice);
		return found == titles.end() ? std::nullopt : std::optional<std::size_t>(found - titles.begin());
	}

	std::optional<std::string> answer;
	std::string choice;
	std::vector<TextPrompt> prompts;
	std::vector<std::string> titles;
};

class RowControl : public ::testing::Test {
protected:
	void SetUp() override
	{
		auto effect = std::make_unique<Rows>();
		rows = effect.get();
		std::vector<Error> problems;
		declaration = EffectDeclaration::make(std::move(effect), problems);
		for (const Error& each : problems) {
			ADD_FAILURE() << each.describe();
		}
		ASSERT_TRUE(declaration != nullptr);
		setDialogs(asked);
	}
	void TearDown() override { setDialogs(nullptr); }

	void open(ParameterId id, WindowSize size)
	{
		map = std::make_unique<CornerMap>(size);
		session = std::make_unique<ControlSession>(declaration->params(), [this, id](UiParameters& params) { return rows->createControl(id, params); });
	}
	ControlReply send(ControlAction action, Point2D canvas, OverlayModifiers modifiers = {})
	{
		ControlEvent event;
		event.action = action;
		event.point = map->toPanel(canvas);
		event.modifiers = modifiers;
		return session->handle(event, lent(true), *map);
	}
	ControlAccess lent(bool writable)
	{
		ControlAccess out;
		out.host = &host;
		out.panel = ControlPanel::EffectControls;
		out.writable = writable;
		return out;
	}
	template <typename Handle>
	auto value(Handle handle)
	{
		return ParamReader(declaration->params(), host).value(handle);
	}

	std::shared_ptr<const EffectDeclaration> declaration;
	const Rows* rows{nullptr};
	TableHost host{afterEffects()};
	std::shared_ptr<Answering> asked{std::make_shared<Answering>()};
	std::unique_ptr<CornerMap> map;
	std::unique_ptr<ControlSession> session;
};

}  // namespace

TEST_F(RowControl, AMidpointsDragWritesTheGradientAtEveryStep)
{
	open(1, kGradientRow);
	GradientEditor twin;
	twin.setSize(kGradientRow);
	const Point2D middle = twin.midpointPosition(0);
	EXPECT_TRUE(send(ControlAction::Press, middle).drags);
	EXPECT_TRUE(send(ControlAction::Drag, {middle.x + 20, middle.y}).redraw);
	const GradientData during = value(rows->ramp).data;
	EXPECT_NE(during, GradientValue().data);
	send(ControlAction::Drag, {middle.x + 40, middle.y});
	EXPECT_NE(value(rows->ramp).data, during);
	EXPECT_FALSE(send(ControlAction::Release, {middle.x + 40, middle.y}).drags);
	EXPECT_NE(value(rows->ramp).data, during);
}

TEST_F(RowControl, ARowShowsAValueThatChangedElsewhere)
{
	open(3, kHistogramRow);
	HistogramLevels levels;
	levels.channel(HistogramChannel::RGB).whiteIn = 0.5;
	ParamWriter(declaration->params(), host).set(rows->levels, levels);
	HistogramEditor twin;
	twin.setSize(kHistogramRow);
	twin.setLevels(levels);
	const Point2D white = twin.markerPosition(HistogramLevel::WhiteIn);
	send(ControlAction::Press, white);
	send(ControlAction::Drag, {white.x + 20, white.y});
	send(ControlAction::Release, {white.x + 20, white.y});
	EXPECT_NEAR(value(rows->levels).data.channel(HistogramChannel::RGB).whiteIn, 0.5 + 20 / twin.graphBounds().width(), 1e-6);
}

TEST_F(RowControl, EachCurveHasAStripThatEditsIt)
{
	open(2, curvesRow(2));
	CurveSetEditor twin(rows->channels);
	twin.setSize(curvesRow(2));
	const RectD strip = twin.stripBounds(1);
	const Point2D place{(strip.x1 + strip.x2) / 2, strip.y1 + strip.height() * 0.8};
	send(ControlAction::Press, place);
	send(ControlAction::Release, place);
	const CurveSet set = value(rows->curves).data;
	EXPECT_EQ(set.keys(), std::vector<std::string>{"red"});
	EXPECT_EQ(set.curve("red")->points().size(), 3u);
}

TEST_F(RowControl, TheTrackersOptionsKeepItsSamples)
{
	open(4, kTrackerRow);
	RecordingDrawKit kit;
	session->draw(kit, 0, 1, lent(false), *map);
	EXPECT_FALSE(kit.records.empty());
	// A press on every place of the row changes some option.
	const ObjectTrackerData before = value(rows->tracker).data;
	for (double y = 2; y < kTrackerRow.height && value(rows->tracker).data == before; y += 6) {
		for (double x = 2; x < kTrackerRow.width; x += 8) {
			send(ControlAction::Press, {x, y});
			send(ControlAction::Release, {x, y});
		}
	}
	EXPECT_NE(value(rows->tracker).data, before);
}

TEST_F(RowControl, AClickOnATextOpensADialog)
{
	open(5, kTextRow);
	send(ControlAction::Press, {20, 10});
	send(ControlAction::Release, {20, 10});
	ASSERT_EQ(asked->prompts.size(), 1u);
	EXPECT_EQ(asked->prompts[0].title, "The note");
	EXPECT_EQ(asked->prompts[0].text, "new");
	EXPECT_TRUE(asked->prompts[0].multiline);
	EXPECT_EQ(value(rows->note).text, "new") << "the user cancelled";
	asked->answer = "Two\nlines";
	send(ControlAction::Press, {20, 10});
	EXPECT_TRUE(send(ControlAction::Release, {20, 10}).redraw);
	EXPECT_EQ(value(rows->note).text, "Two\nlines");
	send(ControlAction::Press, {20, 10});
	send(ControlAction::Release, {20, 200});
	EXPECT_EQ(asked->prompts.size(), 2u) << "the button came up outside the row";
	RecordingDrawKit kit;
	session->draw(kit, 0, 1, lent(false), *map);
	EXPECT_EQ(kit.count("text"), 1u);
}

TEST_F(RowControl, AControlClickOpensTheEditorsMenu)
{
	if (!kOverlayMacConvention) {
		GTEST_SKIP() << "the hosts report no such click here";
	}
	open(1, kGradientRow);
	GradientEditor twin;
	twin.setSize(kGradientRow);
	const Point2D stop = twin.stopPosition(0);
	OverlayModifiers control;
	control.set(OverlayModifier::Control);
	EXPECT_FALSE(send(ControlAction::Press, stop, control).drags);
	ASSERT_FALSE(asked->titles.empty());
	EXPECT_EQ(value(rows->ramp).data, GradientValue().data) << "the user chose nothing";
	asked->choice = "Reverse Gradient";
	send(ControlAction::Press, stop, control);
	EXPECT_NE(value(rows->ramp).data, GradientValue().data);
}

TEST(EncodedValue, ADefaultIsTheTypesEmptyText)
{
	GradientData gradient;
	ASSERT_TRUE(GradientData::fromText({}, gradient).ok());
	EXPECT_EQ(GradientValue().data, gradient);
	GradientValue read;
	EXPECT_TRUE(GradientValue::fromText(GradientValue().toText(), read));
	EXPECT_EQ(read, GradientValue());
	Bytes bytes;
	ByteWriter writer(bytes);
	GradientValue().encode(writer);
	ByteReader reader(bytes);
	EXPECT_TRUE(GradientValue::decode(reader, GradientValue::kVersion, read));
	ByteReader cut(std::span(bytes).first(3));
	EXPECT_FALSE(GradientValue::decode(cut, GradientValue::kVersion, read));
}

TEST(RowContent, ALongTextEndsWithAnEllipsisBetweenCharacters)
{
	RecordingDrawKit kit;
	const double wide = kit.textSize("ab\xC3\xA9").x;
	EXPECT_EQ(fittingText(kit, "ab\xC3\xA9", wide), "ab\xC3\xA9");
	EXPECT_EQ(fittingText(kit, "one\ntwo", 1000), "one\xE2\x80\xA6");
	const std::string cut = fittingText(kit, "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9", kit.textSize("abcdefg").x);
	EXPECT_LE(kit.textSize(cut).x, kit.textSize("abcdefg").x);
	EXPECT_EQ(cut.size() % 2, 1u) << "whole characters of two bytes, then an ellipsis of three";
	EXPECT_EQ(fittingText(kit, "abc", 0), "\xE2\x80\xA6");
}

TEST(RowContent, ACaptionAndADividerDrawWhatTheyAre)
{
	RecordingDrawKit kit;
	CaptionRow banner(CaptionStyle::Banner);
	banner.setSize({200, 20});
	banner.setText("Title");
	banner.draw(kit);
	EXPECT_EQ(kit.count("rect"), 1u);
	EXPECT_EQ(kit.count("text"), 1u);
	kit.records.clear();
	CaptionRow empty;
	empty.setSize({200, 20});
	empty.draw(kit);
	EXPECT_EQ(kit.count("text") + kit.count("rect"), 0u);
	DividerRow divider{DividerLayout{}};
	divider.setSize({200, 12});
	divider.draw(kit);
	EXPECT_EQ(kit.count("rect"), 1u);
}

TEST(Dialogs, NoneIsOfferedOffTheWindowsThread)
{
	setDialogs(nullptr);
	std::thread([] {
#if defined(__APPLE__)
		EXPECT_EQ(dialogs(), nullptr);
#endif
	}).join();
	const auto own = std::make_shared<Answering>();
	setDialogs(own);
	EXPECT_EQ(dialogs(), own);
	setDialogs(nullptr);
}
