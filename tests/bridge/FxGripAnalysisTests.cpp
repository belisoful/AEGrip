// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The analysis of an effect in FxGrip's model, in the mini host.
#include "FxModel.hpp"

#include <aegrip/adapters/fxgrip/ObjectTrackerAnalysis.hpp>

#include <numbers>
#include <optional>

using namespace fxmodel;

namespace {

enum More : ParameterId { kAnalyze = 40, kTracker, kAngle, kAnchor, kLow, kHigh };

/*! Finds the object an eighth of the width further right in each frame, and loses it after three. */
class SteppingEngine final : public aegrip::TrackerEngine {
public:
	std::optional<aegrip::TrackerSample> start(const aegrip::TrackerFrame&, const RectD& region, bool) override
	{
		sample_ = {region, 0, 1};
		frames_ = 1;
		return sample_;
	}
	std::optional<aegrip::TrackerSample> track(const aegrip::TrackerFrame&) override
	{
		if (++frames_ > 3) {
			return std::nullopt;
		}
		sample_.box.x1 += 0.125;
		sample_.box.x2 += 0.125;
		return sample_;
	}
	void reset() override { frames_ = 0; }

private:
	aegrip::TrackerSample sample_;
	int frames_{0};
};

class FxGripAnalysis : public FxGripEffect {
protected:
	void SetUp() override
	{
		FxGripEffect::SetUp();
		ParameterSpec button;
		button.id = kAnalyze;
		button.key = "analyze";
		button.type = ParameterType::Analyzer;
		button.label = "Analyze";
		script.manifest.parameters.push_back(button);
	}
	/*! Stores the red of the lower left pixel. */
	static Error storeRed(const aegrip::ImageView& frame, Time time, long index, Bytes& record, bool& store)
	{
		EXPECT_EQ(index, static_cast<long>(time));
		EXPECT_EQ(frame.desc.bounds, (RectI{0, 0, 40, 30}));
		EXPECT_EQ(frame.desc.channelOrder, aegrip::ChannelOrder::RGBA);
		const auto* pixel = reinterpret_cast<const float*>(frame.pixel(20, 0));
		const PixelF expected = gradient(20.5, 29.5, time * 1001.0 / 24000);
		EXPECT_NEAR(pixel[0], expected.r * expected.a, 1e-5);
		EXPECT_NEAR(pixel[2], expected.b * expected.a, 1e-5);
		record = Bytes{static_cast<std::uint8_t>(index)};
		store = true;
		return Error::none();
	}
};

}  // namespace

TEST_F(FxGripAnalysis, AnAnalyzerReadsEveryFrameAtItsClick)
{
	script.analyze = &storeRed;
	std::vector<std::optional<Bytes>> found;
	script.snapshot = [&](Effect& effect, RenderSnapshotBuilder&) {
		found.push_back(effect.analysisRecordAt(effect.services().time().currentTime()));
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	ASSERT_EQ(effect.change(index(kAnalyze)), PF_Err_NONE) << effect.message;
	EXPECT_EQ(effect.layerFrames.size(), 240u);
	EXPECT_NEAR(effect.layerFrames.back(), 239 * 1001.0 / 24000, 1e-9);
	EXPECT_EQ(effect.progressTitles, std::vector<std::string>{"Analyzing"});
	RenderSettings settings;
	settings.time = 7 * 1001;
	ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	EXPECT_EQ(found, (std::vector<std::optional<Bytes>>{std::nullopt, Bytes{7}}));

	AppliedEffect opened(*plugin, layer(), effect.project());
	ASSERT_EQ(opened.render(settings).error, PF_Err_NONE);
	EXPECT_EQ(found.back(), Bytes{7}) << "the project keeps the records";
}

TEST_F(FxGripAnalysis, ACancelledPassKeepsItsRecords)
{
	script.analyze = &storeRed;
	std::optional<aegrip::AnalysisResult> result;
	script.created = [&](Effect& author) {
		author.setClickAction("go", [&result, &author](ParameterId, Time) {
			result = author.runAnalysis();
			return result->error;
		});
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	effect.cancelProgressAt = 5;
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE);
	ASSERT_TRUE(result);
	EXPECT_TRUE(result->aborted);
	EXPECT_EQ(result->framesStored, 5);
}

TEST_F(FxGripAnalysis, ItWorksInAClickAlone)
{
	std::vector<ErrorCode> codes;
	script.snapshot = [&](Effect& effect, RenderSnapshotBuilder&) {
		codes.push_back(effect.runAnalysis().error.code());
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	ASSERT_EQ(AppliedEffect(*plugin, layer()).render().error, PF_Err_NONE);
	script.manifest.parameters.pop_back();
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect plain(*plugin, layer());
	ASSERT_EQ(plain.render().error, PF_Err_NONE);
	EXPECT_EQ(codes, (std::vector<ErrorCode>{ErrorCode::WrongPhase, ErrorCode::Unsupported}));
}

TEST_F(FxGripAnalysis, AMissingSuiteFailsTheClickWithAMessage)
{
	script.analyze = &storeRed;
	Options options;
	options.missingSuites = {kAEGPRenderSuite};
	ASSERT_EQ(load(options), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	EXPECT_NE(effect.change(index(kAnalyze)), PF_Err_NONE);
	EXPECT_FALSE(effect.message.empty());
}

TEST_F(FxGripAnalysis, ATrackersSamplesMoveItsLinkedParametersInTheRender)
{
	aegrip::ObjectTrackerData data;
	data.enabled = true;
	data.angleParameter = kAngle;
	data.centerParameter = kCenter;
	data.anchorParameters = {kAnchor};
	data.setSample(2, {{0.25, 0.25, 0.75, 0.75}, 0, 1});
	data.setSample(4, {{0.5, 0.25, 1.0, 0.75}, std::numbers::pi / 2, 1});
	ParameterSpec tracker;
	tracker.id = kTracker;
	tracker.key = "tracker";
	tracker.type = ParameterType::ObjectTracker;
	tracker.label = "Tracker";
	tracker.defaultValue = Value(data.toText());
	ParameterSpec anchor = ParameterSpec::pointParam(kAnchor, "anchor", "Anchor", {0.5, 0.5});
	anchor.fractionalDefault = true;
	for (const ParameterSpec& spec : {tracker, ParameterSpec::angleParam(kAngle, "angle", "Angle", 10), anchor}) {
		script.manifest.parameters.push_back(spec);
	}
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	for (const int frame : {0, 2, 4}) {
		RenderSettings settings;
		settings.time = frame * 1001;
		settings.downsampleX = settings.downsampleY = frame == 4 ? 2 : 1;
		ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	}
	ASSERT_EQ(seen.size(), 3u);
	EXPECT_EQ(seen[0].number(kAngle), 10) << "before the first sample the user's value stands";
	EXPECT_EQ(seen[0].point(kCenter), (Point2D{10, 22.5}));
	EXPECT_NEAR(seen[1].point(kCenter).x, 20, 1e-9);
	EXPECT_NEAR(seen[1].point(kAnchor).x, 20, 1e-9);
	EXPECT_NEAR(seen[2].point(kCenter).x, 30, 1e-9);
	EXPECT_NEAR(seen[2].point(kCenter).y, 15, 1e-9);
	EXPECT_NEAR(seen[2].point(kAnchor).x, 30, 1e-9);
	EXPECT_NEAR(seen[2].number(kAngle), 90, 1e-9);
}

TEST_F(FxGripAnalysis, ATrackerStartsAtTheUsersRectangle)
{
	aegrip::ObjectTrackerData data;
	data.enabled = true;
	data.lowerLeftParameter = kLow;
	data.upperRightParameter = kHigh;
	ParameterSpec tracker;
	tracker.id = kTracker;
	tracker.key = "tracker";
	tracker.type = ParameterType::ObjectTracker;
	tracker.label = "Tracker";
	tracker.defaultValue = Value(data.toText());
	script.manifest.parameters.push_back(tracker);
	for (ParameterSpec corner : {ParameterSpec::pointParam(kLow, "low", "Low", {0.25, 0.2}), ParameterSpec::pointParam(kHigh, "high", "High", {0.75, 0.6})}) {
		corner.fractionalDefault = true;
		script.manifest.parameters.push_back(corner);
	}
	script.created = [](Effect& author) {
		author.setClickAction("go", [&author](ParameterId, Time) {
			aegrip::AnalysisRequest request;
			request.first = 3;
			request.last = 5;
			return author.runAnalysis(request).error;
		});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(kGo)), PF_Err_NONE) << effect.message;
	aegrip::ObjectTrackerData found;
	ASSERT_TRUE(aegrip::ObjectTrackerData::fromText(text(effect, kTracker), found).ok());
	ASSERT_FALSE(found.sampleFrames().empty());
	EXPECT_EQ(found.sampleFrames().front(), 3);
	EXPECT_NEAR(found.initialBox.x1, 0.25, 1e-4);
	EXPECT_NEAR(found.initialBox.y1, 0.2, 1e-4);
	EXPECT_NEAR(found.initialBox.x2, 0.75, 1e-4);
	EXPECT_NEAR(found.initialBox.y2, 0.6, 1e-4);
}

TEST_F(FxGripAnalysis, ATrackedObjectMovesALinkedPointUntilItIsLost)
{
	aegrip::ObjectTrackerData data;
	data.enabled = true;
	data.centerParameter = kCenter;
	data.initialBox = {0.25, 0.25, 0.5, 0.5};
	ParameterSpec tracker;
	tracker.id = kTracker;
	tracker.key = "tracker";
	tracker.type = ParameterType::ObjectTracker;
	tracker.label = "Tracker";
	tracker.defaultValue = Value(data.toText());
	script.manifest.parameters.push_back(tracker);
	script.created = [](Effect& author) {
		author.setClickAction("go", [&author](ParameterId, Time) {
			aegrip::AnalysisRequest request;
			request.first = 3;
			request.last = 8;
			return author.runAnalysis(request).error;
		});
	};
	aegrip::setTrackerEngineFactory([](aegrip::TrackerLevel) -> std::unique_ptr<aegrip::TrackerEngine> { return std::make_unique<SteppingEngine>(); });
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const PF_Err failed = effect.change(index(kGo));
	aegrip::setTrackerEngineFactory(nullptr);
	ASSERT_EQ(failed, PF_Err_NONE) << effect.message;
	aegrip::ObjectTrackerData found;
	ASSERT_TRUE(aegrip::ObjectTrackerData::fromText(text(effect, kTracker), found).ok());
	EXPECT_EQ(found.sampleFrames(), (std::vector<int>{3, 4, 5}));
	for (const int frame : {3, 5}) {
		RenderSettings settings;
		settings.time = frame * 1001;
		ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	}
	ASSERT_EQ(seen.size(), 2u);
	EXPECT_NEAR(seen[0].point(kCenter).x, 0.375 * 40, 1e-9);
	EXPECT_NEAR(seen[1].point(kCenter).x, 0.625 * 40, 1e-9);
}
