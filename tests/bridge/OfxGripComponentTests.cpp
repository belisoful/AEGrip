// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The components and the archetypes of OfxGrip's model, in the mini host.
#include "OfxModel.hpp"

#include "../minihost/Panels.hpp"

#include <aegrip/adapters/ofxgrip/Analysis.hpp>
#include <aegrip/adapters/ofxgrip/ChannelSelect.hpp>
#include <aegrip/adapters/ofxgrip/ColorSpaceMenu.hpp>
#include <aegrip/adapters/ofxgrip/EffectWindow.hpp>
#include <aegrip/adapters/ofxgrip/FilterEffect.hpp>
#include <aegrip/adapters/ofxgrip/GeneratorEffect.hpp>
#include <aegrip/adapters/ofxgrip/RenderComposite.hpp>
#include <aegrip/adapters/ofxgrip/RenderLiveImage.hpp>
#include <aegrip/adapters/ofxgrip/RenderStage.hpp>
#include <aegrip/adapters/ofxgrip/Shutter.hpp>
#include <aegrip/adapters/ofxgrip/TransformEffect.hpp>
#include <aegrip/adapters/ofxgrip/TransformParameters.hpp>
#include <aegrip/adapters/ofxgrip/Unpremultiply.hpp>
#include <aegrip/adapters/ofxgrip/Visibility.hpp>
#include <aegrip/core/LiveImage.hpp>
#include <aegrip/core/NativeWindow.hpp>

using namespace ofxmodel;

namespace {

/*! Moves the source with the parameters of `TransformParameters`. */
class Mover final : public TransformEffect {
public:
	Transform2D transform(const RenderSnapshot& snapshot) const override { return parameters_->matrix(snapshot); }

protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Mover";
		effect.metalRender = true;
		effect.overlay = true;
	}
	void declare(ContextDescriptor& context) override
	{
		parameters_ = &context.add<TransformParameters>();
		declareFilter(context);
	}

private:
	TransformParameters* parameters_{nullptr};
};

/*! Gives a flat color, on the CPU. */
class Flat final : public GeneratorEffect {
protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Flat"; }
	void declare(ContextDescriptor&) override {}
	Error render(RenderFrame& frame) override
	{
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					auto* out = reinterpret_cast<float*>(frame.output.pixel(x, y));
					std::fill(out, out + 4, 1.0f);
				}
			}
		});
	}
};

/*! A filter that gives black, or adds to the color it reads. */
Error addHalf(ImageEffect&, RenderFrame& frame)
{
	const InputImage* source = frame.source();
	return frame.forEachBand([&](const RectI& band) {
		for (int y = band.y1; y < band.y2; ++y) {
			for (int x = band.x1; x < band.x2; ++x) {
				auto* out = reinterpret_cast<float*>(frame.output.pixel(x, y));
				const auto* in = reinterpret_cast<const float*>(source->view.pixel(x, y));
				for (int c = 0; c < 4; ++c) {
					out[c] = in[c] + (c == 3 ? 0 : 0.5f);
				}
			}
		}
	});
}

class OfxGripComponent : public OfxModel {
};

}  // namespace

TEST_F(OfxGripComponent, ATransformMovesTheImageAndItsRegion)
{
	script.make = makerOf<Mover>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const bool gpu = plugin->setUpGpu();
	{
		AppliedEffect effect(*plugin, layer());
		def(effect, "Translate X").u.fs_d.value = 10;
		def(effect, "Translate Y").u.fs_d.value = 4;
		for (const bool onGpu : {false, true}) {
			if (onGpu && !gpu) {
				continue;
			}
			RenderSettings settings;
			settings.gpu = onGpu;
			const Rendered frame = effect.render(settings);
			ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
			EXPECT_EQ(frame.gpu, onGpu);
			EXPECT_EQ(frame.largest, (PixelRect{8, -6, 52, 28})) << "y goes up, and the cubic filter reaches two pixels";
			EXPECT_LT(worst(frame.at(30, 10), gradient(20.5, 14.5, 0)), 2e-3f);
			EXPECT_LT(worst(frame.at(14, 2), gradient(4.5, 6.5, 0)), 2e-3f);
		}
		RenderSettings half;
		half.downsampleX = 2;
		half.downsampleY = 2;
		const Rendered frame = effect.render(half);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_EQ(frame.largest, (PixelRect{3, -4, 27, 15}));
	}
	if (gpu) {
		plugin->tearDownGpu();
	}
}

TEST_F(OfxGripComponent, ATurnIsCounterclockwiseAroundTheCenter)
{
	script.make = makerOf<Mover>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	def(effect, "Rotate").u.ad.value = -90 * 65536;
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.largest, (PixelRect{3, -7, 37, 37})) << "the turned image, and the reach of the cubic filter";
	// Right of the center goes above it.
	EXPECT_LT(worst(frame.at(20, 7), gradient(27.5, 15.5, 0)), 2e-2f);
}

TEST_F(OfxGripComponent, TheOverlayOfAComponentTurnsTheImage)
{
	script.make = makerOf<Mover>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	Panel panel(effect);
	const std::vector<minihost::Drawing> drawn = panel.draw();
	ASSERT_FALSE(drawn.empty());
	// The handle is the drawing farthest from the center.
	Place far = panel.fromLayer({20, 15});
	const Place center = far;
	const auto distance = [&](const Place& p) { return std::hypot(p.x - center.x, p.y - center.y); };
	for (const minihost::Drawing& each : drawn) {
		for (const auto& run : each.runs) {
			for (const Place& p : run) {
				far = distance(p) > distance(far) ? p : far;
			}
		}
	}
	const double length = distance(far);
	ASSERT_GT(length, 10);
	ASSERT_TRUE(panel.click(far).drags);
	EXPECT_TRUE(panel.drag({center.x, center.y - length}, true).handled());
	EXPECT_NEAR(def(effect, "Rotate").u.ad.value / 65536.0, -90, 0.5) << "a quarter turn counterclockwise";
}

TEST_F(OfxGripComponent, AChannelTurnedOffKeepsTheSource)
{
	script.context = [](ContextDescriptor& context) {
		context.params().addDouble("gain").id(1).defaultValue(0);
		context.add<ChannelSelect>();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	def(effect, "Green").u.bd.value = 0;
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	const PixelF source = gradient(30.5, 4.5, 0);
	EXPECT_LT(worst(frame.at(30, 4), {0, source.g, 0, source.a}), 1e-5f);
	for (const char* each : {"Red", "Blue", "Alpha"}) {
		def(effect, each).u.bd.value = 0;
	}
	seen.clear();
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_TRUE(seen.empty()) << "the source passes through";
}

TEST_F(OfxGripComponent, UnpremultiplyGivesTheEffectStraightColor)
{
	script.context = [](ContextDescriptor& context) { context.add<Unpremultiply>(); };
	script.render = addHalf;
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const PixelF c = gradient(30.5, 4.5, 0);
	Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(30, 4), {c.r + 0.5f, c.g + 0.5f, c.b + 0.5f, c.a}), 1e-5f);
	def(effect, "Unpremultiply").u.bd.value = 0;
	frame = effect.render();
	EXPECT_LT(worst(frame.at(30, 4), {c.r + 0.5f / c.a, c.g + 0.5f / c.a, c.b + 0.5f / c.a, c.a}), 1e-5f);
}

TEST_F(OfxGripComponent, ARuleShowsAndEnablesAControl)
{
	script.context = [](ContextDescriptor& context) {
		ParamSetDescriptor& p = context.params();
		p.addDouble("gain").id(1).defaultValue(1).range(0, 10);
		p.addDouble("detail").id(2).defaultValue(0);
		p.addDouble("strength").id(3).defaultValue(0);
		context.add<Visibility>(std::vector<VisibilityRule>{{"detail", "gain > 2", {}}, {"strength", {}, "gain > 4"}});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE) << effect.message;
	EXPECT_TRUE(effect.hidden.count(index(2)) != 0);
	EXPECT_TRUE(has(effect.shown[index(3)].ui_flags, PF_PUI_DISABLED));
	ASSERT_EQ(effect.change(index(1), [](PF_ParamDef& value) { value.u.fs_d.value = 5; }), PF_Err_NONE);
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(index(2)) == 0);
	EXPECT_FALSE(has(effect.shown[index(3)].ui_flags, PF_PUI_DISABLED));
	def(effect, 1).u.fs_d.value = 1;
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(index(2)) != 0) << "an undo brings the rule back";
}

TEST_F(OfxGripComponent, TheColorSpaceMenuNamesTheSpaceOfTheFrames)
{
	script.describe = [](EffectDescriptor& effect) { effect.colourManagement = true; };
	script.context = [](ContextDescriptor& context) { context.add<ColorSpaceMenu>(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_TRUE(seen.back().info().colourspace.empty()) << "automatic";
	def(effect, "Color Space").u.pd.value = 2;
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_FALSE(seen.back().info().colourspace.empty());
	EXPECT_TRUE(seen.back().colorSpace().has_value());
}

TEST_F(OfxGripComponent, AShutterReadsTheFramesItIsOpenFor)
{
	std::vector<Time> times;
	const Shutter* shutter = nullptr;
	script.describe = [](EffectDescriptor& effect) { effect.temporalAccess = true; };
	script.context = [&](ContextDescriptor& context) {
		context.clip("Source").temporalAccess();
		shutter = &context.add<Shutter>(ShutterOptions{.defaultShutter = 2, .defaultSamples = 2, .clips = {"Source"}});
	};
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		times = shutter->times(frame.snapshot, frame.args.time);
		for (const Time t : {frame.args.time - 1, frame.args.time + 1}) {
			EXPECT_NE(frame.inputAt("Source", t), nullptr) << t;
		}
		return scale(frame, 1);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.time = 1001 * 10;
	ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	ASSERT_EQ(times.size(), 2u);
	EXPECT_NEAR(times[0], 9.5, 1e-9);
	EXPECT_NEAR(times[1], 10.5, 1e-9);
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(named("Shutter Offset")) != 0 || has(effect.shown[named("Shutter Offset")].ui_flags, PF_PUI_DISABLED));
}

TEST_F(OfxGripComponent, AGeneratorFillsTheLayerUntilTheUserPicksARectangle)
{
	script.make = makerOf<Flat>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.largest, (PixelRect{0, 0, 40, 30}));
	EXPECT_LT(worst(frame.at(3, 3), {1, 1, 1, 1}), 1e-6f);
	ASSERT_EQ(effect.change(named("Extent"), [](PF_ParamDef& value) { value.u.pd.value = 2; }), PF_Err_NONE) << effect.message;
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	std::vector<int> points;
	for (std::size_t i = 1; i < plugin->params.size(); ++i) {
		if (plugin->params[i].param_type == PF_Param_POINT) {
			points.push_back(static_cast<int>(i));
			EXPECT_TRUE(effect.hidden.count(static_cast<int>(i)) == 0);
		}
	}
	ASSERT_EQ(points.size(), 2u);
	const auto place = [&](int at, int x, int y) {
		effect.state.values[static_cast<std::size_t>(at)].u.td.x_value = x << 16;
		effect.state.values[static_cast<std::size_t>(at)].u.td.y_value = y << 16;
	};
	place(points[0], 5, 25);
	place(points[1], 15, 10);
	frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.largest, (PixelRect{5, 10, 15, 25}));
}

TEST_F(OfxGripComponent, AnAnalysisKeepsARecordForEachFrame)
{
	static Analysis* analysis;
	script.context = [](ContextDescriptor& context) {
		context.params().addDouble("gain").id(1).defaultValue(1).range(0, 10);
		context.params().addPushButton("go").id(2);
		analysis = &context.add<Analysis>();
	};
	std::vector<AnalysisResult> results;
	script.changed = [&](ImageEffect& effect, const InstanceChangedArgs& change) {
		if (change.name != "go") {
			return Error::none();
		}
		AnalysisRequest request;
		request.last = 3;
		results.push_back(analysis->run(effect, request, [](const ImageView& frame, Time, long index, Bytes& record, bool& store) {
			EXPECT_EQ(frame.desc.channelOrder, aegrip::ChannelOrder::RGBA);
			record = Bytes{static_cast<std::uint8_t>(index + 1)};
			store = true;
			return Error::none();
		}));
		EXPECT_EQ(analysis->recordAt(9), Bytes{4});
		request.clip = "Other";
		EXPECT_EQ(analysis->run(effect, request, Analysis::AnalyzeFrame{}).error.code(), ErrorCode::Unsupported);
		return Error::none();
	};
	std::vector<std::optional<Bytes>> found;
	script.identity = [&](const RenderSnapshot& snapshot) -> std::optional<Identical> {
		found.push_back(analysis->recordAt(snapshot.info().time));
		return std::nullopt;
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(2)), PF_Err_NONE) << effect.message;
	ASSERT_EQ(results.size(), 1u);
	EXPECT_EQ(results[0].framesStored, 4);
	RenderSettings settings;
	settings.time = 2 * 1001;
	ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	ASSERT_FALSE(found.empty());
	EXPECT_EQ(found.front(), Bytes{3});
}

// ---- pictures over a frame, and a frame in a window ---------------------------------------------------------------

namespace {

struct FakeWindow final : aegrip::NativeWindow {
	FakeWindow() { ++open; }
	~FakeWindow() override { --open; }
	void show() override {}
	void* parentView() const noexcept override { return nullptr; }
	void setContent(aegrip::NativeView) override {}
	static inline int open{0};
	static inline std::string title;
};

}  // namespace

TEST_F(OfxGripComponent, APictureLandsOnTheOutputYUpAndOnlyInTheWindow)
{
	aegrip::ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = {4, 2, 10, 6};
	desc.depth = aegrip::BitDepth::Float;
	desc.components = aegrip::Components::RGBA;
	aegrip::ImageBuffer picture(desc);
	for (int y = 2; y < 6; ++y) {
		for (int x = 4; x < 10; ++x) {
			auto* p = reinterpret_cast<float*>(picture.view().pixel(x, y));
			p[1] = p[3] = 1;
		}
	}
	script.describe = [](EffectDescriptor& effect) { effect.metalRender = true; };
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		const Error error = clearOutput(frame);
		return error ? error : compositeOver(frame, picture.view(), 0.5f);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const bool hasGpu = plugin->setUpGpu();
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.requested = PixelRect{6, 0, 40, 30};
	for (const bool gpu : {false, true}) {
		settings.gpu = gpu && hasGpu;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_NEAR(frame.at(7, 25).a, 0.5, 1e-4) << "rows 2 to 6 from the bottom";
		EXPECT_NEAR(frame.at(7, 25).g, 1, 1e-4) << "straight color";
		EXPECT_EQ(frame.at(7, 23).a, 0);
		EXPECT_EQ(frame.at(12, 25).a, 0);
	}
	if (hasGpu) {
		plugin->tearDownGpu();
	}
}

TEST_F(OfxGripComponent, AWindowShowsTheOutputOfWholeFrames)
{
	const auto feed = std::make_shared<LiveImageFeed>(2);
	LiveImagePublisher publisher(feed);
	std::vector<bool> published;
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		publisher.publish(0, *frame.source());
		const Error error = scale(frame, 1);
		published.push_back(publisher.publishOutput(1, frame));
		return error;
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	aegrip::LiveImageView view(feed);
	view.movedToWindow(true);
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	RenderSettings settings;
	settings.requested = PixelRect{6, 0, 40, 30};
	ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	EXPECT_EQ(published, (std::vector<bool>{false, true, false})) << "no window, a whole frame, a part";
	EXPECT_NE(feed->frame(0), nullptr);
	EXPECT_NE(feed->frame(1), nullptr);
}

TEST_F(OfxGripComponent, AButtonOpensTheEffectsWindowWhichEndsWithIt)
{
	aegrip::setNativeWindowFactory([](const aegrip::WindowRequest& request, std::function<void()>) -> std::unique_ptr<aegrip::NativeWindow> {
		FakeWindow::title = request.title;
		return std::make_unique<FakeWindow>();
	});
	EffectWindow* window = nullptr;
	script.context = [&](ContextDescriptor& context) {
		context.params().addPushButton("open").id(9);
		EffectWindow& made = context.add<EffectWindow>();
		window = context.purpose() == DescribePurpose::Instance ? &made : window;
	};
	script.changed = [&](ImageEffect&, const InstanceChangedArgs&) { return window->present({320, 200}); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.change(index(9)), PF_Err_NONE) << effect.message;
		EXPECT_EQ(FakeWindow::open, 1);
		EXPECT_EQ(FakeWindow::title, "Model");
	}
	EXPECT_EQ(FakeWindow::open, 0);
	aegrip::setNativeWindowFactory(nullptr);
}

TEST_F(OfxGripComponent, TheRulesFollowThePanelWhenARenderMadeTheObject)
{
	script.context = [](ContextDescriptor& context) {
		context.params().addDouble("gain").id(1).defaultValue(1).range(0, 10);
		context.params().addDouble("detail").id(2).defaultValue(0);
		context.add<Visibility>(std::vector<VisibilityRule>{{"detail", "gain > 2", {}}});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	// Keyframes: 1 at the start, 5 from the first second on.
	effect.state.animated[index(1)] = [](double seconds, PF_ParamDef& value) { value.u.fs_d.value = seconds < 1 ? 1 : 5; };
	effect.state.keys[index(1)] = {0, 1};
	RenderSettings settings;
	settings.time = 0;
	ASSERT_EQ(effect.render(settings).error, PF_Err_NONE);
	effect.time = 24024 * 2;  // The panel stands at two seconds.
	def(effect, 1).u.fs_d.value = 5;
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE) << effect.message;
	EXPECT_TRUE(effect.hidden.count(index(2)) == 0) << "gain is 5, and the rule shows the parameter";
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(index(2)) == 0) << "at the second refresh";
}
