// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The rows, the overlay, and the views of an effect in FxGrip's model, in the panels of the mini host.
#include "FxModel.hpp"

#include "../minihost/Panels.hpp"

#include <aegrip/ae/ui/RowContent.hpp>
#include <aegrip/core/Dialogs.hpp>
#include <aegrip/core/GradientEditor.hpp>
#include <aegrip/core/NativeWindow.hpp>
#include <aegrip/core/Path.hpp>

using namespace fxmodel;
using minihost::Drawing;
using minihost::Panel;
using minihost::Place;
using minihost::View;

namespace {

enum More : ParameterId { kStatus = 40, kBanner, kCurves, kLevels, kPath, kTurn, kPage, kLive, kLine };

ParameterSpec special(ParameterId id, std::string key, ParameterType type)
{
	ParameterSpec spec;
	spec.id = id;
	spec.key = key;
	spec.label = std::move(key);
	spec.type = type;
	return spec;
}

/*! Answers every text dialog. */
class Answering final : public aegrip::Dialogs {
public:
	std::optional<std::string> text(const aegrip::TextPrompt& prompt) override
	{
		title = prompt.title;
		return "Answer";
	}
	std::optional<std::size_t> menu(const std::vector<aegrip::ViewMenuItem>&) override { return std::nullopt; }
	std::string title;
};

struct Shown {
	std::string title;
	aegrip::WindowSize size;
	bool hasContent{false};
};
std::vector<Shown> windows;

class FakeWindow final : public aegrip::NativeWindow {
public:
	void show() override {}
	void* parentView() const noexcept override { return nullptr; }
	void setContent(aegrip::NativeView view) override { windows.back().hasContent = view != nullptr; }
};

std::unique_ptr<aegrip::NativeWindow> makeFake(const aegrip::WindowRequest& request, std::function<void()>)
{
	windows.push_back({request.title, request.size, false});
	return std::make_unique<FakeWindow>();
}

class FxGripPanel : public FxGripEffect {
protected:
	void SetUp() override
	{
		FxGripEffect::SetUp();
		windows.clear();
		ParameterSpec turn = ParameterSpec::angleParam(kTurn, "turn", "Turn", 90);
		ParameterSpec banner = special(kBanner, "banner", ParameterType::Banner);
		banner.meta["title"] = Value(std::string("The Title"));
		ParameterSpec page = special(kPage, "page", ParameterType::WebView);
		page.defaultValue = Value(std::string("https://example.com/help"));
		page.meta = {{"whitelist", Value(std::string("example.com, example.org"))}, {"height", Value(300)}};
		ParameterSpec live = special(kLive, "live", ParameterType::LiveImage);
		live.meta["labels"] = Value(std::string("In,Out"));
		for (ParameterSpec& spec : std::vector<ParameterSpec>{turn, banner, page, live, special(kStatus, "status", ParameterType::Status), special(kLine, "line", ParameterType::Divider),
		                                                     ParameterSpec::curvesParam(kCurves, "curves", "Curves", {{"luma", "Luma"}}), ParameterSpec::histogramParam(kLevels, "levels", "Levels"),
		                                                     ParameterSpec::pathParam(kPath, "path", "Path")}) {
			script.manifest.parameters.push_back(std::move(spec));
		}
		script.changed = [this](Effect&, const ChangeEvent& change) {
			changed.push_back(change.parameter);
			return Error::none();
		};
	}
	void TearDown() override
	{
		aegrip::setDialogs(nullptr);
		panel.reset();
		applied.reset();
		FxGripEffect::TearDown();
		aegrip::setNativeWindowFactory(nullptr);
	}
	void open(PF_WindowType window)
	{
		ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
		applied = std::make_unique<AppliedEffect>(*plugin, layer());
		View view;
		view.window = window;
		panel = std::make_unique<Panel>(*applied, view);
	}
	std::vector<std::u16string> texts(ParameterId id)
	{
		std::vector<std::u16string> out;
		for (const Drawing& each : panel->draw(index(static_cast<A_long>(id)))) {
			if (each.op == "text") {
				out.push_back(each.text);
			}
		}
		return out;
	}

	std::vector<ParameterId> changed;
	std::unique_ptr<AppliedEffect> applied;
	std::unique_ptr<Panel> panel;
};

}  // namespace

TEST_F(FxGripPanel, AGradientIsEditedInItsRow)
{
	open(PF_Window_EFFECT);
	const int row = index(kRamp);
	aegrip::GradientEditor twin;
	const PF_ParamDef& declared = plugin->params.at(static_cast<std::size_t>(row));
	const aegrip::WindowSize size{static_cast<double>(declared.ui_width), static_cast<double>(declared.ui_height)};
	twin.setSize(size);
	const Point2D middle = twin.midpointPosition(0);
	const Place corner = panel->row(row);
	const auto at = [&](double dx) { return Place{corner.x + middle.x + dx, corner.y + size.height - middle.y}; };
	EXPECT_TRUE(panel->click(at(0), 1, PF_Mod_NONE, row).drags);
	panel->drag(at(20));
	EXPECT_TRUE(changed.empty()) << "the gesture goes on";
	panel->drag(at(30), true);
	EXPECT_EQ(changed, std::vector<ParameterId>{kRamp});
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	aegrip::GradientData gradient;
	ASSERT_TRUE(aegrip::GradientData::fromText(seen.back().string(kRamp), gradient).ok());
	aegrip::GradientData start;
	ASSERT_TRUE(aegrip::GradientData::fromText({}, start).ok());
	EXPECT_NE(gradient, start);
}

TEST_F(FxGripPanel, AnEffectsOwnViewEditsItsText)
{
	/*! Shows a word, and writes another one at the end of a press. */
	class Word final : public aegrip::ViewContent {
	public:
		void draw(aegrip::DrawKit& kit) override { kit.text(word, {2, 2}, aegrip::OverlayTextAlign::LeftBottom); }
		void mouseDown(const aegrip::ViewMouse&) override { writes.push_back(value.write("half", false).code()); }
		void mouseUp(const aegrip::ViewMouse&) override { writes.push_back(value.write("whole", true).code()); }
		std::string word;
		CustomValue value;
		std::vector<ErrorCode> writes;
	};
	enum : ParameterId { kWord = 60, kBare };
	ParameterSpec word = special(kWord, "word", ParameterType::Custom);
	word.defaultValue = Value(std::string("start"));
	word.meta = {{"viewWidth", Value(120)}, {"viewHeight", Value(40)}};
	script.manifest.parameters.push_back(word);
	script.manifest.parameters.push_back(special(kBare, "bare", ParameterType::Custom));
	std::shared_ptr<Word> content;
	std::vector<ParameterId> made;
	script.customView = [&](ParameterId id, const CustomValue& value) {
		made.push_back(id);
		content = std::make_shared<Word>();
		content->value = value;
		return CustomView{content, [shown = content.get()](const std::string& text) { shown->word = text; }};
	};
	open(PF_Window_EFFECT);
	const int row = index(kWord);
	EXPECT_EQ(plugin->params.at(static_cast<std::size_t>(row)).ui_height, 40);
	EXPECT_EQ(texts(kWord), std::vector<std::u16string>{u"start"});
	EXPECT_EQ(content->value.write("late", true).code(), ErrorCode::WrongPhase) << "outside an event";
	const Place corner = panel->row(row);
	const Place middle{corner.x + 60, corner.y + 20};
	panel->click(middle, 1, PF_Mod_NONE, row);
	EXPECT_TRUE(changed.empty()) << "the gesture goes on";
	panel->drag(middle, true);
	EXPECT_EQ(content->writes, (std::vector<ErrorCode>{ErrorCode::None, ErrorCode::None}));
	EXPECT_EQ(changed, std::vector<ParameterId>{kWord});
	EXPECT_EQ(texts(kWord), std::vector<std::u16string>{u"whole"});
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	EXPECT_EQ(seen.back().string(kWord), "whole");
	EXPECT_EQ(made, std::vector<ParameterId>{kWord}) << "a parameter without a size has no view";
	panel.reset();
	EXPECT_EQ(content->value.write("later", true).code(), ErrorCode::WrongPhase) << "the view outlives the panel";
	EXPECT_THROW(content->value.read(), aegrip::AEGripException);
	content->invalidate();
	content.reset();
}

TEST_F(FxGripPanel, ATextIsEditedInADialog)
{
	const auto dialogs = std::make_shared<Answering>();
	aegrip::setDialogs(dialogs);
	open(PF_Window_EFFECT);
	const int row = index(kTitle);
	const Place corner = panel->row(row);
	panel->click({corner.x + 5, corner.y + 5}, 1, PF_Mod_NONE, row);
	panel->drag({corner.x + 5, corner.y + 5}, true);
	EXPECT_EQ(dialogs->title, "Title");
	EXPECT_EQ(text(*applied, kTitle), "Answer");
	EXPECT_EQ(changed, std::vector<ParameterId>{kTitle});
	EXPECT_EQ(texts(kTitle), std::vector<std::u16string>{u"Answer"});
}

TEST_F(FxGripPanel, ACaptionShowsTheValueACommandWrote)
{
	script.changed = [](Effect& effect, const ChangeEvent&) { return effect.services().parameters().setCurrent(kStatus, Value(std::string("Ready"))); };
	open(PF_Window_EFFECT);
	EXPECT_EQ(texts(kBanner), std::vector<std::u16string>{u"The Title"});
	EXPECT_TRUE(texts(kStatus).empty());
	ASSERT_EQ(applied->change(index(kGo)), PF_Err_NONE);
	EXPECT_EQ(texts(kStatus), std::vector<std::u16string>{u"Ready"});
	EXPECT_FALSE(panel->draw(index(kLine)).empty());
	EXPECT_FALSE(panel->draw(index(kCurves)).empty());
	EXPECT_FALSE(panel->draw(index(kLevels)).empty());
}

TEST_F(FxGripPanel, AnOverlayWritesValuesAndReportsTheGestureOnce)
{
	/*! Reads the values a manifest declares, and moves two of them. */
	class Probe final : public aegrip::OverlayPart {
	public:
		Probe(aegrip::OverlayParameters& values, std::vector<double>& read) : OverlayPart(1), values_(values), read_(read) {}
		bool hitTest(const Point2D&, const aegrip::OverlayGeometry&) override { return true; }
		bool drag(const Point2D& p, const Point2D&, aegrip::OverlayModifiers, const aegrip::OverlayGeometry&) override
		{
			aegrip::PathData path;
			EXPECT_TRUE(values_.getPath(kPath, 0, path));
			EXPECT_FALSE(values_.getPath(kGain, 0, path));
			EXPECT_TRUE(values_.setPath(kPath, 0, path));
			return values_.setPoint(kCenter, 0, p) && values_.setNumber(kAmount, 0, 0.25) && values_.setNumber(kLook, 0, 1);
		}
		void draw(aegrip::DrawKit&, bool, const aegrip::OverlayGeometry&) override
		{
			Point2D center;
			double amount = 0;
			double turn = 0;
			EXPECT_TRUE(values_.getPoint(kCenter, 0, center));
			EXPECT_TRUE(values_.getNumber(kAmount, 0, amount));
			EXPECT_TRUE(values_.getNumber(kTurn, 0, turn));
			read_ = {center.x, center.y, amount, turn};
		}

	private:
		aegrip::OverlayParameters& values_;
		std::vector<double>& read_;
	};
	std::vector<double> read;
	script.manifest.properties["overlay"] = Value(true);
	script.overlay = [&read](aegrip::OverlayParameters& values) {
		auto control = std::make_unique<aegrip::OverlayControl>(values);
		control->addPart(std::make_unique<Probe>(values, read));
		return control;
	};
	open(PF_Window_COMP);
	panel->draw();
	ASSERT_EQ(read.size(), 4u);
	EXPECT_EQ(read[0], 10);
	EXPECT_EQ(read[1], 22.5);
	EXPECT_EQ(read[2], 0.5) << "the manifest's number, where Adobe shows 50";
	EXPECT_NEAR(read[3], 1.5707963, 1e-6) << "the manifest counts counterclockwise";
	EXPECT_TRUE(panel->click(panel->fromLayer({4, 4})).drags);
	panel->drag(panel->fromLayer({8, 6}));
	EXPECT_TRUE(changed.empty());
	panel->drag(panel->fromLayer({12, 10}), true);
	EXPECT_EQ(changed, (std::vector<ParameterId>{kAmount, kCenter, kLook, kPath}));
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	EXPECT_NEAR(seen.back().point(kCenter).x, 12, 0.01);
	EXPECT_NEAR(seen.back().point(kCenter).y, 20, 0.01);
	EXPECT_EQ(seen.back().number(kAmount), 0.25);
	EXPECT_EQ(seen.back().integer(kLook, -1), 1);
}

TEST_F(FxGripPanel, AnEffectWithoutAnOverlayDrawsNothing)
{
	script.manifest.properties["overlay"] = Value(true);
	open(PF_Window_COMP);
	EXPECT_TRUE(panel->draw().empty());
	EXPECT_FALSE(panel->click(panel->fromLayer({4, 4})).drags);
}

TEST_F(FxGripPanel, AViewsButtonShowsItInTheEffectsWindow)
{
	aegrip::setNativeWindowFactory(&makeFake);
	open(PF_Window_EFFECT);
	// The view's class compiles into a plug-in's bundle, which this program is not.
	const PF_Err error = applied->change(index(kPage));
	EXPECT_EQ(changed, std::vector<ParameterId>{kPage});
	EXPECT_TRUE(error != PF_Err_NONE || !applied->message.empty() || (windows.size() == 1 && windows[0].hasContent)) << "a view, or a message why there is none";
}

TEST_F(FxGripPanel, AButtonsActionReplacesItsView)
{
	aegrip::setNativeWindowFactory(&makeFake);
	int runs = 0;
	for (ParameterSpec& spec : script.manifest.parameters) {
		if (spec.id == kPage) {
			spec.selector = "own";
		}
	}
	script.created = [&runs](Effect& effect) {
		effect.setClickAction("own", [&runs](ParameterId, Time) {
			++runs;
			return Error::none();
		});
	};
	open(PF_Window_EFFECT);
	ASSERT_EQ(applied->change(index(kPage)), PF_Err_NONE);
	EXPECT_EQ(runs, 1);
	EXPECT_TRUE(windows.empty());
}

TEST_F(FxGripPanel, ALiveImageIsOneFeedForEveryObjectOfAnAppliedEffect)
{
	std::vector<std::shared_ptr<aegrip::LiveImagePublisher>> feeds;
	script.snapshot = [&](Effect& effect, RenderSnapshotBuilder&) {
		feeds.push_back(effect.liveImage("live"));
		EXPECT_EQ(effect.liveImage("gain"), nullptr);
		EXPECT_EQ(effect.liveImage("nothing"), nullptr);
		return Error::none();
	};
	open(PF_Window_EFFECT);
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	AppliedEffect other(*plugin, layer());
	ASSERT_EQ(other.render().error, PF_Err_NONE);
	ASSERT_EQ(feeds.size(), 3u);
	ASSERT_NE(feeds[0], nullptr);
	EXPECT_EQ(feeds[0], feeds[1]);
	EXPECT_NE(feeds[0], feeds[2]);
	EXPECT_EQ(feeds[0]->feed()->slotCount(), 2u) << "one for each label";
}

namespace {

/*! Writes 8 to the gain wherever it is dragged. */
class Grab final : public aegrip::OverlayPart {
public:
	explicit Grab(aegrip::OverlayParameters& values) : aegrip::OverlayPart(1), values_(values) {}
	bool hitTest(const Point2D&, const aegrip::OverlayGeometry&) override { return true; }
	bool drag(const Point2D&, const Point2D&, aegrip::OverlayModifiers, const aegrip::OverlayGeometry&) override { return values_.setNumber(kGain, 0, 8); }
	void draw(aegrip::DrawKit&, bool, const aegrip::OverlayGeometry&) override {}
private:
	aegrip::OverlayParameters& values_;
};

}  // namespace

TEST_F(FxGripPanel, AHandleDraggedInAnOldProjectKeepsTheUsersValue)
{
	const auto declare = [] {
		script.manifest = empty();
		script.manifest.parameters = {ParameterSpec::floatParam(kGain, "gain", "Gain", 1, 0, 10)};
	};
	declare();
	Options options;
	ASSERT_EQ(load(options), PF_Err_NONE) << plugin->message;
	Project project;
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.change(index(kGain), [](PF_ParamDef& value) { value.u.fs_d.value = 4; }), PF_Err_NONE);
		project = effect.project();
	}
	declare();
	script.manifest.schemaVersion = 2;
	script.manifest.properties["overlay"] = Value(true);
	script.migrate = [](Effect& effect, unsigned, unsigned, Version) {
		Value at;
		EXPECT_FALSE(effect.services().parameters().getCurrent(kGain, at));
		return effect.services().parameters().setCurrent(kGain, Value(at.toDouble() / 2));
	};
	script.overlay = [](aegrip::OverlayParameters& parameters) {
		auto control = std::make_unique<aegrip::OverlayControl>(parameters);
		control->addPart(std::make_unique<Grab>(parameters));
		return control;
	};
	ASSERT_EQ(load(options), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer(), project);
	Panel shown(effect);
	shown.draw();
	ASSERT_TRUE(shown.click(shown.fromLayer({20, 15})).drags);
	shown.drag(shown.fromLayer({30, 5}));
	shown.drag(shown.fromLayer({30, 5}), true);
	ASSERT_EQ(def(effect, kGain).u.fs_d.value, 8);
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(seen.back().number(kGain), 8) << "what the panel shows";
}
