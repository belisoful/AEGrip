// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The bridge in the mini host's Premiere Pro, with an effect whose values a test can state exactly.
#include "../ae/Sample.hpp"
#include "../minihost/Memory.hpp"
#include "../minihost/Premiere.hpp"

#include <aegrip/ae/bridge/EntryPoint.hpp>
#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <stdexcept>
#include <thread>

using namespace minihost;
using aegrip::Error;
using aegrip::ErrorCode;
using aegrip::HostTime;
using aegrip::Instance;
using aegrip::ParamChange;
using aegrip::PreRender;
using aegrip::RenderFrame;
using aegrip::RenderInfo;
using sample::Gradient;
using sample::Note;

namespace {

class Probe;

/*! What a test wants the effect to do. The effect renders on the GPU unless the test says otherwise. */
struct Script {
	bool hasColor{false};
	bool keepsData{true};
	std::function<void(aegrip::EffectDescriptor&)> describe;
	std::function<Error(const Probe&, PreRender&)> pre;
	std::function<Error(const Probe&, const RenderFrame&)> render;
	std::function<Error(ParamChange&)> changed;
	std::function<Error(Instance&)> created;
};

Script script;
std::mutex livesMutex;
std::vector<std::string> lives;

void live(std::string text)
{
	const std::lock_guard lock(livesMutex);
	lives.push_back(std::move(text));
}

class Probe final : public aegrip::Effect {
public:
	static constexpr aegrip::LayerRequest kSource{1};
	static constexpr aegrip::LayerRequest kOther{2};
	[[maybe_unused]] static constexpr aegrip::LayerRequest kThird{3};

	aegrip::FloatSliderParam amount;
	aegrip::PopupParam mode;
	aegrip::CheckboxParam invert;
	aegrip::AngleParam angle;
	aegrip::PointParam center;
	aegrip::LayerParam matte;
	aegrip::ArbitraryParam<Gradient> gradient;
	aegrip::ButtonParam reset;

	void setup(aegrip::EffectDescriptor& descriptor) override
	{
		descriptor.name = "Probe";
		descriptor.matchName = "com.example.probe";
		descriptor.category = "Samples";
		descriptor.rendersOnGpu = true;
		descriptor.readsOtherTimes = true;
		if (script.keepsData) {
			descriptor.sequenceData<Note>();
		}
		if (script.describe) {
			script.describe(descriptor);
		}
	}
	void declareParams(aegrip::ParamDeclarations& params) override
	{
		amount = params.floatSlider(1, "Amount").range(0, 1000).slider(0, 100).defaultValue(10);
		params.topic(20, 21, "Look", [&] {
			mode = params.popup(2, "Mode", {{"soft", "Soft"}, {"hard", "Hard"}}).defaultEntry("hard");
			invert = params.checkbox(3, "Invert").label("On").notifies();
		});
		angle = params.angle(4, "Angle").defaultValue(45.0);
		center = params.point(5, "Center");
		matte = params.layer(6, "Matte");
		gradient = params.arbitrary<Gradient>(7, "Gradient");
		reset = params.button(8, "Reset");
		if (script.hasColor) {
			params.color(9, "Tint").defaultValue(aegrip::RGB{1, 0.5, 0});
		}
	}
	Error preRender(PreRender& pre) const override { return script.pre ? script.pre(*this, pre) : Effect::preRender(pre); }
	Error render(const RenderFrame& frame) const override { return script.render ? script.render(*this, frame) : Error::none(); }
	Error paramChanged(ParamChange& change) const override { return script.changed ? script.changed(change) : Error::none(); }
	Error sequenceCreated(Instance& instance) const override
	{
		live("created");
		return script.created ? script.created(instance) : Error::none();
	}
	Error sequenceRestored(Instance& instance) const override
	{
		live("restored " + instance.data<Note>().text);
		return Error::none();
	}
	void sequenceDestroyed(const Instance& instance) const override { live("destroyed " + instance.data<Note>().text); }
};

PixelF ramp(double x, double y, double seconds)
{
	return {static_cast<float>(x / 40), static_cast<float>(y / 30), static_cast<float>(seconds / 4), 1.0f};
}

Picture layer()
{
	return {40, 30, &ramp};
}

class Premiere : public ::testing::Test {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		script = {};
		lives.clear();
		make();
	}
	void TearDown() override
	{
		plugin.reset();
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
		EXPECT_EQ(premiere::sharedData(), 0u) << "the host still shares data of an effect";
		EXPECT_EQ(premiere::liveStrings(), 0u) << "a string of the host leaked";
		premiere::setClip({});
		script = {};
	}
	void make() { module_ = std::make_unique<aegrip::EffectModule>([]() -> std::unique_ptr<aegrip::Effect> { return std::make_unique<Probe>(); }); }
	PF_Err load(std::set<std::string> missing = {})
	{
		plugin.reset();
		make();
		plugin = std::make_unique<Plugin>(
			[module = module_.get()](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) { return module->handle(command, in, out, params, world, extra); },
			premiere::options(std::move(missing)));
		return plugin->setUp();
	}
	/*! The place of a parameter with this type. */
	int indexOf(PF_ParamType type) const
	{
		for (std::size_t i = 1; i < plugin->params.size(); ++i) {
			if (plugin->params[i].param_type == type) {
				return static_cast<int>(i);
			}
		}
		ADD_FAILURE() << "no such parameter";
		return 0;
	}
	/*! Gives every parameter another value than its default. */
	void setValues(AppliedEffect& effect) const
	{
		std::vector<PF_ParamDef>& v = effect.state.values;
		v[static_cast<std::size_t>(indexOf(PF_Param_FLOAT_SLIDER))].u.fs_d.value = 12.25;
		v[static_cast<std::size_t>(indexOf(PF_Param_POPUP))].u.pd.value = 1;
		v[static_cast<std::size_t>(indexOf(PF_Param_CHECKBOX))].u.bd.value = 1;
		v[static_cast<std::size_t>(indexOf(PF_Param_ANGLE))].u.ad.value = -400 * 65536 - 32768;
		PF_ParamDef& point = v[static_cast<std::size_t>(indexOf(PF_Param_POINT))];
		point.u.td.x_value = 10 * 65536;
		point.u.td.y_value = 15 * 65536;
		const int index = indexOf(PF_Param_ARBITRARY_DATA);
		const Arbitrary gradient(*plugin, index);
		PF_ArbitraryH& value = v[static_cast<std::size_t>(index)].u.arb_d.value;
		gradient.dispose(value);
		value = gradient.scan("0.25 0.5");
	}
#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
	premiere::FilterEntry filterEntry() const
	{
		return [module = module_.get()](std::uint32_t version, std::int32_t* index, std::int32_t startup, void* suites, void* filter, void* info) {
			return module->gpuFilter(version, index, startup != 0, suites, filter, info);
		};
	}
#endif

	std::unique_ptr<Plugin> plugin;

private:
	std::unique_ptr<aegrip::EffectModule> module_;
	std::size_t handles_{0};
};

/*! Notes in `wrong` each value that is not the one `setValues` gave. */
std::function<Error(const Probe&, const RenderFrame&)> checkValues(std::vector<std::string>& wrong, std::atomic<int>& renders, double centerY = 15)
{
	return [&wrong, &renders, centerY](const Probe& e, const RenderFrame& frame) {
		const auto check = [&wrong](bool good, const char* what) {
			if (!good) {
				wrong.emplace_back(what);
			}
		};
		++renders;
		check(frame.value(e.amount) == 12.25, "amount");
		check(frame.entry(e.mode) == "soft", "mode");
		check(frame.value(e.invert), "invert");
		check(frame.value(e.angle) == -400.5, "angle");
		check(frame.value(e.center) == aegrip::Point2D{10, centerY}, "center");
		check(frame.value(e.gradient) == Gradient{0.25, 0.5}, "gradient");
		check(frame.instanceData<Note>().text == "new", "note");
		return Error::none();
	};
}

}  // namespace

// ---- software ---------------------------------------------------------------------------------------

TEST_F(Premiere, EveryValueArrivesInASoftwareRender)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_FALSE(has(plugin->flags2, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32)) << "the GPU filter renders there";
	std::vector<std::string> wrong;
	std::atomic<int> renders{0};
	script.render = checkValues(wrong, renders);
	AppliedEffect effect(*plugin, layer());
	setValues(effect);
	const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
	EXPECT_EQ(premiere::render(*copy).error, PF_Err_NONE);
	script.render = checkValues(wrong, renders, 7.5);
	premiere::FrameSettings field;
	field.field = PF_Field_LOWER;
	EXPECT_EQ(premiere::render(*copy, field).error, PF_Err_NONE);
	EXPECT_EQ(wrong, std::vector<std::string>{});
	EXPECT_EQ(renders, 2);
}

TEST_F(Premiere, TheRenderInfoDescribesTheSoftwareFrame)
{
	RenderInfo info;
	script.pre = [&info](const Probe&, PreRender& pre) {
		info = pre.info();
		pre.request(Probe::kSource, pre.requested());
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	script.render = [](const Probe&, const RenderFrame& frame) { return frame.copy(Probe::kSource); };
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
	premiere::FrameSettings settings;
	settings.time = 2002;
	settings.downsample = 2;
	settings.field = PF_Field_UPPER;
	ASSERT_EQ(premiere::render(*copy, settings).error, PF_Err_NONE);
	EXPECT_EQ(info.time, HostTime(2002, 24000));
	EXPECT_EQ(info.frameRate.num, 24000);
	EXPECT_EQ(info.layerWidth, 20);
	EXPECT_EQ(info.layerHeight, 8);
	EXPECT_EQ(info.downsample, (aegrip::Point2D{0.5, 0.25}));
	EXPECT_EQ(info.field, aegrip::Field::Upper);
	EXPECT_EQ(info.depth, aegrip::BitDepth::Float);
	EXPECT_FALSE(info.gpu);
	settings.format = PrPixelFormat_ARGB_4444_8u;
	ASSERT_EQ(premiere::render(*copy, settings).error, PF_Err_NONE);
	EXPECT_EQ(info.layerHeight, 15) << "the whole frame";
	EXPECT_EQ(info.downsample, (aegrip::Point2D{0.5, 0.5}));
	EXPECT_EQ(info.depth, aegrip::BitDepth::UInt8);
}

TEST_F(Premiere, OtherLayersAndTimesArriveInASoftwareRender)
{
	bool connected = true;
	std::vector<double> amounts;
	std::vector<PixelF> pixels;
	script.pre = [&](const Probe& e, PreRender& pre) {
		amounts = {pre.value(e.amount), pre.valueAt(e.amount, HostTime(1, 2))};
		pre.request(Probe::kSource, pre.requested(), HostTime(1, 2));
		connected = pre.request(Probe::kOther, e.matte, pre.requested()).connected;
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	script.render = [](const Probe&, const RenderFrame& frame) { return frame.copy(Probe::kSource); };
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	effect.state.animated[indexOf(PF_Param_FLOAT_SLIDER)] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = seconds * 100; };
	premiere::FrameSettings settings;
	settings.time = 6000;
	for (const bool hasMatte : {false, true}) {
		if (hasMatte) {
			effect.state.layers[indexOf(PF_Param_LAYER)] = {5, 5, &ramp};
		}
		const Rendered frame = premiere::render(*premiere::renderCopy(effect), settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_EQ(connected, hasMatte);
		EXPECT_EQ(amounts, (std::vector<double>{25, 50}));
		EXPECT_EQ(frame.at(3, 4).b, 0.125f) << "the layer half a second into the clip";
	}
}

TEST_F(Premiere, AResultSmallerThanTheFrameIsClearedAround)
{
	script.pre = [](const Probe&, PreRender& pre) {
		pre.request(Probe::kSource, {10, 5, 20, 12});
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	script.render = [](const Probe&, const RenderFrame& frame) { return frame.copy(Probe::kSource); };
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
	const auto isInside = [](int x, int y) { return x >= 10 && x < 20 && y >= 5 && y < 12; };
	for (const bool negativeRows : {false, true}) {
		premiere::FrameSettings settings;
		settings.negativeRows = negativeRows;
		const Rendered frame = premiere::render(*copy, settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		for (int y = 0; y < 30; ++y) {
			for (int x = 0; x < 40; ++x) {
				ASSERT_EQ(frame.at(x, y), isInside(x, y) ? ramp(x + 0.5, y + 0.5, 0) : PixelF{}) << x << "," << y;
			}
		}
	}
}

#if defined(AEGRIP_HAS_PPRO_SDK)

TEST_F(Premiere, AnEffectReadsItsClipInARenderAndInAChange)
{
	std::optional<aegrip::ClipInfo> inRender;
	std::optional<aegrip::ClipInfo> inChange;
	script.describe = [](auto& d) { d.readsClip = true; };
	script.pre = [&](const Probe& effect, PreRender& pre) {
		inRender = pre.clip();
		return effect.aegrip::Effect::preRender(pre);
	};
	script.changed = [&](ParamChange& change) {
		inChange = change.clip();
		return Error::none();
	};
	premiere::Clip clip;
	clip.name = "Häfen am Abend, eine lange Einstellung mit einem langen Namen";
	clip.speed = 2;
	clip.display = PF_TimeDisplay_30Drop;
	clip.ticksPerFrame = premiere::kTicks / 30000 * 1001;
	clip.sequenceTime = premiere::kTicks * 5 / 2;
	premiere::setClip(clip);
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_TRUE(premiere::dependsOnClipName());
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_NON_PARAM_VARY)) << "the timecode moves on without a parameter";
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(premiere::render(*premiere::renderCopy(effect)).error, PF_Err_NONE);
	EXPECT_EQ(effect.change(indexOf(PF_Param_CHECKBOX)), PF_Err_NONE);
	for (const std::optional<aegrip::ClipInfo>& found : {inRender, inChange}) {
		ASSERT_TRUE(found);
		EXPECT_EQ(found->name, clip.name);
		EXPECT_EQ(found->fileName, "A001_C002.mov");
		EXPECT_EQ(found->speed, 2);
		EXPECT_EQ(found->start, 10);
		EXPECT_EQ(found->duration, 240);
		EXPECT_EQ(found->trackStart, 100);
		EXPECT_EQ(found->mediaFrame, 86410);
		EXPECT_EQ(found->mediaFrameRate, (aegrip::Rational{30000, 1001}));
		EXPECT_TRUE(found->dropFrame);
		EXPECT_EQ(found->sequenceTime, HostTime(5, 2));
	}
	clip.synthetic = true;
	premiere::setClip(clip);
	ASSERT_EQ(premiere::render(*premiere::renderCopy(effect)).error, PF_Err_NONE);
	ASSERT_TRUE(inRender) << "a color matte is a clip too";
	EXPECT_EQ(inRender->fileName, "");
	EXPECT_EQ(inRender->mediaFrameRate.num, 0);
}

TEST_F(Premiere, AHostWithoutTheClipSuiteGivesNoClip)
{
	bool found = true;
	script.describe = [](auto& d) { d.readsClip = true; };
	script.pre = [&](const Probe& effect, PreRender& pre) {
		found = pre.clip().has_value();
		return effect.aegrip::Effect::preRender(pre);
	};
	ASSERT_EQ(load({kPrSDKStringSuite}), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	EXPECT_EQ(premiere::render(*premiere::renderCopy(effect)).error, PF_Err_NONE);
	EXPECT_FALSE(found);
}

#endif

TEST_F(Premiere, ACancelledSoftwareRenderStops)
{
	script.render = [](const Probe&, const RenderFrame& frame) { return frame.copy(Probe::kSource); };
	script.pre = [](const Probe&, PreRender& pre) {
		pre.request(Probe::kSource, pre.requested());
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	premiere::FrameSettings settings;
	settings.cancelAfter = 0;
	const Rendered frame = premiere::render(*premiere::renderCopy(effect), settings);
	EXPECT_EQ(frame.error, PF_Interrupt_CANCEL);
	EXPECT_EQ(frame.message, "");
}

TEST_F(Premiere, AHostWithoutThePixelFormatSuiteIsRefusedAtSetup)
{
	EXPECT_NE(load({kPFPixelFormatSuite}), PF_Err_NONE);
	EXPECT_NE(plugin->message, "");
}

#if defined(AEGRIP_HAS_PPRO_SDK)

// ---- shared sequence data ---------------------------------------------------------------------------

TEST_F(Premiere, CopiesShareTheDataAndTheHooksRunOnce)
{
	std::string rendered;
	script.render = [&rendered](const Probe&, const RenderFrame& frame) {
		rendered = frame.instanceData<Note>().text;
		return Error::none();
	};
	script.created = [](Instance& instance) {
		instance.edit<Note>().text = "first";
		return Error::none();
	};
	script.changed = [](ParamChange& change) {
		change.instance().edit<Note>().text = "edited";
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	Bytes saved;
	{
		auto effect = std::make_unique<AppliedEffect>(*plugin, layer());
		const std::shared_ptr<const Scene> copy = premiere::renderCopy(*effect);
		EXPECT_EQ(premiere::render(*copy).error, PF_Err_NONE);
		EXPECT_EQ(rendered, "first");
		EXPECT_EQ(effect->change(indexOf(PF_Param_CHECKBOX)), PF_Err_NONE);
		EXPECT_EQ(premiere::render(*copy).error, PF_Err_NONE);
		EXPECT_EQ(rendered, "edited") << "a copy from before the change sees it";
		saved = effect->save();
		EXPECT_EQ(effect->flatten(), saved);
		effect.reset();
		EXPECT_EQ(premiere::sharedData(), 1u) << "the copy still refers to the data";
		EXPECT_EQ(lives.back(), "created");
	}
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed edited"}));
	lives.clear();
	script.created = {};
	{
		AppliedEffect opened(*plugin, layer(), saved);
		const std::shared_ptr<const Scene> copy = premiere::renderCopy(opened);
		EXPECT_EQ(premiere::render(*copy).error, PF_Err_NONE);
		EXPECT_EQ(rendered, "edited");
	}
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed new", "restored edited", "destroyed edited"}));
}

namespace {

/*! Each click on the checkbox writes this into the sequence data. */
std::string nextText;

void editsWithEachClick()
{
	script.changed = [](ParamChange& change) {
		change.instance().edit<Note>().text = nextText;
		return Error::none();
	};
}

std::string renderedText(const Scene& copy)
{
	std::string text;
	script.render = [&text](const Probe&, const RenderFrame& frame) {
		text = frame.instanceData<Note>().text;
		return Error::none();
	};
	EXPECT_EQ(premiere::render(copy).error, PF_Err_NONE);
	script.render = {};
	return text;
}

}  // namespace

TEST_F(Premiere, ACopyMadeDuringASaveKeepsTheData)
{
	editsWithEachClick();
	nextText = "edited";
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(indexOf(PF_Param_CHECKBOX)), PF_Err_NONE);
	ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_FLATTEN), PF_Err_NONE);
	{
		const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
		EXPECT_EQ(renderedText(*copy), "edited");
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_NONE);
	}
	EXPECT_EQ(renderedText(*premiere::renderCopy(effect)), "edited");
	EXPECT_EQ(lives, std::vector<std::string>{"created"}) << "the effect lives on";
}

TEST_F(Premiere, ACopySetUpBeforeItsEffectTakesTheDataLater)
{
	editsWithEachClick();
	nextText = "edited";
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(indexOf(PF_Param_CHECKBOX)), PF_Err_NONE);
	const Bytes saved = effect.save();
	ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_SETDOWN), PF_Err_NONE);
	const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
	EXPECT_EQ(renderedText(*copy), "new");
	effect.state.sequence = newHandle(saved, 0);
	ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_NONE);
	EXPECT_EQ(renderedText(*copy), "edited");
}

TEST_F(Premiere, DataTheHostBringsBackReachesEveryCopy)
{
	editsWithEachClick();
	nextText = "before";
	ASSERT_EQ(load(), PF_Err_NONE);
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.change(indexOf(PF_Param_CHECKBOX)), PF_Err_NONE);
		const Bytes earlier = effect.save();
		nextText = "after";
		ASSERT_EQ(effect.change(indexOf(PF_Param_CHECKBOX)), PF_Err_NONE);
		const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_FLATTEN), PF_Err_NONE);
		dispose(effect.state.sequence);
		effect.state.sequence = newHandle(earlier, 0);
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_NONE);
		EXPECT_EQ(renderedText(*copy), "before");
	}
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "restored before", "destroyed after", "destroyed before"}));
}

TEST_F(Premiere, CopiesComeAndGoOnOtherThreadsDuringSaves)
{
	editsWithEachClick();
	nextText = "edited";
	std::atomic<int> wrong{0};
	script.render = [&wrong](const Probe&, const RenderFrame& frame) {
		if (frame.instanceData<Note>().text != "edited") {
			++wrong;
		}
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.change(indexOf(PF_Param_CHECKBOX)), PF_Err_NONE);
		std::vector<std::thread> threads;
		for (int thread = 0; thread < 4; ++thread) {
			threads.emplace_back([&] {
				for (int i = 0; i < 20; ++i) {
					if (premiere::render(*premiere::renderCopy(effect)).error != PF_Err_NONE) {
						++wrong;
					}
				}
			});
		}
		for (int i = 0; i < 40; ++i) {
			effect.flatten();
		}
		for (std::thread& thread : threads) {
			thread.join();
		}
	}
	EXPECT_EQ(wrong, 0);
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed edited"}));
}

TEST_F(Premiere, AnotherSetupOfLiveDataTakesNoSecondReference)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	{
		AppliedEffect effect(*plugin, layer());
		const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_NONE);
	}
	EXPECT_EQ(premiere::sharedData(), 0u);
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed new"}));
}

namespace {

PF_Handle noHandle(A_HandleSize)
{
	return nullptr;
}

}  // namespace

TEST_F(Premiere, ASetupWithoutMemoryKeepsNothing)
{
	aegrip::EffectModule module([]() -> std::unique_ptr<aegrip::Effect> { return std::make_unique<Probe>(); });
	bool isFull = true;
	Plugin host([&](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) {
		auto& data = *static_cast<PF_InData*>(in);
		_PF_UtilCallbacks utils = *data.utils;
		if (isFull && (command == PF_Cmd_SEQUENCE_SETUP || command == PF_Cmd_SEQUENCE_RESETUP)) {
			utils.host_new_handle = &noHandle;
			data.utils = &utils;
		}
		return module.handle(command, in, out, params, world, extra);
	}, premiere::options());
	ASSERT_EQ(host.setUp(), PF_Err_NONE) << host.message;
	{
		AppliedEffect effect(host, layer());
		EXPECT_EQ(premiere::sharedData(), 0u);
		EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed new"}));
		isFull = false;
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_SETUP), PF_Err_NONE);
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_FLATTEN), PF_Err_NONE);
		isFull = true;
		EXPECT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_OUT_OF_MEMORY);
		EXPECT_EQ(premiere::sharedData(), 1u) << "the flattened data still belongs to the effect";
	}
}

namespace {

/*! Data whose decoder fails without an answer. */
struct Throwing {
	static constexpr std::uint16_t kVersion = 1;
	static inline bool fails = false;
	bool operator==(const Throwing&) const = default;
	void encode(aegrip::ByteWriter& writer) const { writer.u8(1); }
	static bool decode(aegrip::ByteReader& reader, std::uint16_t, Throwing&)
	{
		if (fails) {
			throw std::runtime_error("no light");
		}
		std::uint8_t byte = 0;
		return reader.u8(byte);
	}
};

}  // namespace

TEST_F(Premiere, ADecoderThatThrowsLeavesNothingBehindAtTheEnd)
{
	script.keepsData = false;
	script.describe = [](auto& d) { d.template sequenceData<Throwing>(); };
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	Throwing::fails = true;
	EXPECT_NE(effect.send(PF_Cmd_SEQUENCE_SETDOWN), PF_Err_NONE);
	Throwing::fails = false;
	EXPECT_EQ(effect.state.sequence, nullptr);
	EXPECT_EQ(premiere::sharedData(), 0u);
}

TEST_F(Premiere, FlattenedDataThatIsNotSetUpAgainEndsTheEffect)
{
	ASSERT_EQ(load(), PF_Err_NONE);
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_FLATTEN), PF_Err_NONE);
		EXPECT_EQ(premiere::sharedData(), 1u);
	}
	EXPECT_EQ(premiere::sharedData(), 0u);
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed new"}));
}

#endif

#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)

// ---- GPU filter -------------------------------------------------------------------------------------

namespace {

/*! Whether this Mac has a device the filter takes. */
#define AEGRIP_NEEDS_METAL()                                      \
	if (aegrip::metal::MetalContext::systemDefault() == nullptr) { \
		GTEST_SKIP() << "No Metal device";                         \
	}

}  // namespace

TEST_F(Premiere, EveryValueArrivesInTheGpuFilter)
{
	AEGRIP_NEEDS_METAL();
	std::vector<std::string> wrong;
	std::atomic<int> renders{0};
	script.render = checkValues(wrong, renders);
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	setValues(effect);
	const premiere::GpuFilter filter(filterEntry());
	ASSERT_EQ(filter.started, suiteError_NoError);
	EXPECT_EQ(static_cast<csSDK_uint32>(filter.info.outInterfaceVersion), static_cast<csSDK_uint32>(PrSDKGPUFilterInterfaceVersion));
	const premiere::GpuInstance instance(filter, effect.values());
	ASSERT_EQ(instance.created, suiteError_NoError);
	EXPECT_EQ(instance.render().error, PF_Err_NONE);
	EXPECT_EQ(wrong, std::vector<std::string>{});
	EXPECT_EQ(renders, 1);
}

TEST_F(Premiere, TheGpuFilterReadsAKeyframedParameterAtItsOwnTimes)
{
	AEGRIP_NEEDS_METAL();
	std::vector<double> amounts;
	RenderInfo info;
	script.pre = [&](const Probe& e, PreRender& pre) {
		info = pre.info();
		amounts = {pre.value(e.amount), pre.valueAt(e.amount, HostTime(1, 2))};
		pre.request(Probe::kSource, pre.requested());
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	effect.state.animated[indexOf(PF_Param_FLOAT_SLIDER)] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = seconds * 100; };
	const premiere::GpuFilter filter(filterEntry());
	const premiere::GpuInstance instance(filter, effect.values());
	ASSERT_EQ(instance.created, suiteError_NoError);
	premiere::GpuSettings settings;
	settings.time = premiere::kTicks / 4;
	settings.clipStart = premiere::kTicks * 100;
	settings.ticksPerFrame = premiere::kTicks / 30000 * 1001;
	settings.half = true;
	ASSERT_EQ(instance.render(settings).error, PF_Err_NONE);
	EXPECT_EQ(amounts, (std::vector<double>{25, 50})) << "times of the clip, not of the sequence";
	EXPECT_EQ(info.time, HostTime(1, 4));
	EXPECT_EQ(info.frameRate.num, 30000);
	EXPECT_EQ(info.frameRate.den, 1001);
	EXPECT_EQ(info.layerWidth, 40);
	EXPECT_EQ(info.depth, aegrip::BitDepth::Half);
	EXPECT_TRUE(info.gpu);
}

TEST_F(Premiere, TheGpuFilterAsksForEachOtherFrameOnce)
{
	AEGRIP_NEEDS_METAL();
	std::vector<bool> connected;
	script.pre = [&](const Probe& e, PreRender& pre) {
		connected = {pre.request(Probe::kSource, pre.requested()).connected, pre.request(Probe::kOther, pre.requested(), HostTime(1, 2)).connected,
		             pre.request(Probe::kThird, e.matte, pre.requested()).connected};
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	premiere::GpuFilter filter(filterEntry());
	premiere::GpuSettings settings;
	settings.clipStart = premiere::kTicks * 3;
	{
		const premiere::GpuInstance instance(filter, effect.values());
		const Rendered frame = instance.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE);
		EXPECT_EQ(connected, (std::vector<bool>{true, true, false})) << "the matte is None";
		ASSERT_EQ(frame.checkouts.size(), 1u);
		EXPECT_EQ(frame.checkouts[0].index, 0);
		EXPECT_EQ(frame.checkouts[0].seconds, 3.5);
	}
	const int matte = indexOf(PF_Param_LAYER);
	effect.state.layers[matte] = layer();
	const premiere::GpuInstance instance(filter, effect.values());
	const Rendered frame = instance.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE);
	EXPECT_EQ(connected, (std::vector<bool>{true, true, true}));
	ASSERT_EQ(frame.checkouts.size(), 2u);
	EXPECT_EQ(frame.checkouts[1].index, matte);
	EXPECT_EQ(frame.checkouts[1].seconds, 3.0);
	filter.faults.noOtherFrames = true;
	EXPECT_NE(instance.render(settings).error, PF_Err_NONE) << "a frame is missing";
}

TEST_F(Premiere, AGpuResultSmallerThanTheFrameIsClearedAround)
{
	AEGRIP_NEEDS_METAL();
	script.pre = [](const Probe&, PreRender& pre) {
		pre.request(Probe::kSource, {10, 5, 20, 12});
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	const premiere::GpuFilter filter(filterEntry());
	const premiere::GpuInstance instance(filter, effect.values());
	const Rendered frame = instance.render();
	ASSERT_EQ(frame.error, PF_Err_NONE);
	EXPECT_TRUE(std::all_of(frame.pixels.begin(), frame.pixels.end(), [](const PixelF& pixel) { return pixel == PixelF{}; }));
}

TEST_F(Premiere, TheGpuFilterReadsTheDataTheEffectHasNow)
{
	AEGRIP_NEEDS_METAL();
	std::string rendered;
	script.render = [&rendered](const Probe&, const RenderFrame& frame) {
		rendered = frame.instanceData<Note>().text;
		return Error::none();
	};
	script.changed = [](ParamChange& change) {
		change.instance().edit<Note>().text = "edited";
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	const premiere::GpuFilter filter(filterEntry());
	const premiere::GpuInstance instance(filter, effect.values());
	EXPECT_EQ(instance.render().error, PF_Err_NONE);
	EXPECT_EQ(rendered, "new");
	effect.change(indexOf(PF_Param_CHECKBOX));
	EXPECT_EQ(instance.render().error, PF_Err_NONE);
	EXPECT_EQ(rendered, "edited");
}

namespace {

const PrSDKOpaqueEffectDataSuite* hostData = nullptr;
/*! Runs once, while a render holds its reference to the shared data. */
std::function<void()> duringRead;

PF_Err acquireAndPause(csSDK_int32 number, OpaqueEffectDataType** data)
{
	const PF_Err error = hostData->AcquireOpaqueEffectData(number, data);
	if (const auto then = std::exchange(duringRead, {})) {
		then();
	}
	return error;
}

}  // namespace

TEST_F(Premiere, AnEffectRemovedDuringAGpuRenderEnds)
{
	AEGRIP_NEEDS_METAL();
	Options options = premiere::options();
	SuiteTable suites = *options.suites;
	const void*& entry = suites[{kPrSDKOpaqueEffectDataSuite, kPrSDKOpaqueEffectDataSuiteVersion2}];
	hostData = static_cast<const PrSDKOpaqueEffectDataSuite*>(entry);
	PrSDKOpaqueEffectDataSuite pausing = *hostData;
	pausing.AcquireOpaqueEffectData = &acquireAndPause;
	entry = &pausing;
	options.suites = &suites;
	aegrip::EffectModule module([]() -> std::unique_ptr<aegrip::Effect> { return std::make_unique<Probe>(); });
	Plugin host([&](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) { return module.handle(command, in, out, params, world, extra); }, options);
	ASSERT_EQ(host.setUp(), PF_Err_NONE) << host.message;
	auto effect = std::make_unique<AppliedEffect>(host, layer());
	const premiere::GpuFilter filter([&](std::uint32_t version, std::int32_t* index, std::int32_t startup, void* basic, void* functions, void* info) {
		return module.gpuFilter(version, index, startup != 0, basic, functions, info);
	});
	const premiere::GpuInstance instance(filter, effect->values());
	duringRead = [&effect] { effect.reset(); };
	instance.render();
	EXPECT_EQ(lives, (std::vector<std::string>{"created", "destroyed new"}));
}

TEST_F(Premiere, BothPathsNameTheSameEffect)
{
	AEGRIP_NEEDS_METAL();
	script.keepsData = false;
	std::vector<std::string> ids;
	script.render = [&ids](const Probe&, const RenderFrame& frame) {
		ids.push_back(frame.snapshot().instanceId());
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(premiere::render(*premiere::renderCopy(effect)).error, PF_Err_NONE);
	const premiere::GpuFilter filter(filterEntry());
	ASSERT_EQ(premiere::GpuInstance(filter, effect.values()).render().error, suiteError_NoError);
	ASSERT_EQ(ids.size(), 2u);
	EXPECT_EQ(ids[0], ids[1]);
}

TEST_F(Premiere, TheGpuFilterStatesTheField)
{
	AEGRIP_NEEDS_METAL();
	std::vector<aegrip::Field> fields;
	script.render = [&fields](const Probe&, const RenderFrame& frame) {
		fields.push_back(frame.info().field);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	const premiere::GpuFilter filter(filterEntry());
	const premiere::GpuInstance instance(filter, effect.values());
	for (const prFieldType order : {prFieldsNone, prFieldsUpperFirst, prFieldsLowerFirst}) {
		for (const pmFieldDisplay field : {pmFieldDisplay_ShowFirstField, pmFieldDisplay_ShowSecondField, pmFieldDisplay_ShowBothFields}) {
			premiere::GpuSettings settings;
			settings.fieldOrder = order;
			settings.field = field;
			ASSERT_EQ(instance.render(settings).error, suiteError_NoError);
		}
	}
	using aegrip::Field;
	EXPECT_EQ(fields, (std::vector<Field>{Field::None, Field::None, Field::None, Field::Upper, Field::Lower, Field::None, Field::Lower, Field::Upper, Field::None}));
}

TEST_F(Premiere, AGpuRenderDuringASaveHasTheData)
{
	AEGRIP_NEEDS_METAL();
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	const premiere::GpuFilter filter(filterEntry());
	const premiere::GpuInstance instance(filter, effect.values());
	ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_FLATTEN), PF_Err_NONE);
	EXPECT_EQ(instance.render().error, suiteError_NoError);
	ASSERT_EQ(effect.send(PF_Cmd_SEQUENCE_RESETUP), PF_Err_NONE);
}

TEST_F(Premiere, WhatTheGpuFilterCannotServeRendersInSoftware)
{
	AEGRIP_NEEDS_METAL();
	const auto createdWith = [this](const std::function<void(premiere::GpuFaults&)>& spoil) {
		EXPECT_EQ(load(), PF_Err_NONE);
		AppliedEffect effect(*plugin, layer());
		premiere::GpuFilter filter(filterEntry());
		EXPECT_EQ(filter.started, suiteError_NoError);
		spoil(filter.faults);
		return premiere::GpuInstance(filter, effect.values()).created;
	};
	EXPECT_EQ(createdWith([](auto&) {}), suiteError_NoError);
	EXPECT_NE(createdWith([](auto& faults) { faults.weakDevice = true; }), suiteError_NoError);
	EXPECT_NE(createdWith([](auto& faults) { faults.otherFramework = true; }), suiteError_NoError);
	EXPECT_NE(createdWith([](auto& faults) { faults.oneParameterMore = true; }), suiteError_NoError);
	EXPECT_NE(createdWith([](auto& faults) { faults.noNumber = true; }), suiteError_NoError) << "its data is out of reach";
	script.keepsData = false;
	EXPECT_EQ(createdWith([](auto& faults) { faults.noNumber = true; }), suiteError_NoError) << "no data to reach";
	script.hasColor = true;
	EXPECT_NE(createdWith([](auto&) {}), suiteError_NoError) << "the form of a color is unknown";
	script = {};
	script.describe = [](auto& d) { d.rendersOnGpu = false; };
	ASSERT_EQ(load(), PF_Err_NONE);
	EXPECT_NE(premiere::GpuFilter(filterEntry()).started, suiteError_NoError);
	script.describe = [](auto& d) { d.readsClip = true; };
	ASSERT_EQ(load(), PF_Err_NONE);
	EXPECT_NE(premiere::GpuFilter(filterEntry()).started, suiteError_NoError) << "the filter tells nothing about the clip";
}

TEST_F(Premiere, AFailedGpuRenderGivesNoFrameAndLeaksNone)
{
	AEGRIP_NEEDS_METAL();
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	premiere::GpuFilter filter(filterEntry());
	const premiere::GpuInstance instance(filter, effect.values());
	script.render = [](const Probe&, const RenderFrame&) { return Error::make(ErrorCode::Failed, "No light."); };
	EXPECT_NE(instance.render().error, PF_Err_NONE);
	script.render = [](const Probe&, const RenderFrame&) -> Error { throw std::runtime_error("sudden"); };
	EXPECT_NE(instance.render().error, PF_Err_NONE);
	script.render = {};
	filter.faults.noNewFrames = true;
	EXPECT_NE(instance.render().error, PF_Err_NONE);
	filter.faults.noNewFrames = false;
	EXPECT_EQ(instance.render().error, PF_Err_NONE);
}

TEST_F(Premiere, TheFilterWorksBeforeAndAfterTheEffectsOwnCommands)
{
	AEGRIP_NEEDS_METAL();
	script.keepsData = false;
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	// Another module of the same effect, whose global setup never came.
	aegrip::EffectModule other([]() -> std::unique_ptr<aegrip::Effect> { return std::make_unique<Probe>(); });
	const premiere::GpuFilter filter([&other](std::uint32_t version, std::int32_t* index, std::int32_t startup, void* suites, void* functions, void* info) {
		return other.gpuFilter(version, index, startup != 0, suites, functions, info);
	});
	const premiere::GpuInstance instance(filter, effect.values());
	EXPECT_EQ(instance.render().error, PF_Err_NONE);
}

TEST_F(Premiere, SeveralGpuInstancesRenderAtTheSameTime)
{
	AEGRIP_NEEDS_METAL();
	std::atomic<int> wrong{0};
	script.pre = [&wrong](const Probe& e, PreRender& pre) {
		if (pre.value(e.amount) != pre.info().time.seconds() * 8) {
			++wrong;
		}
		pre.request(Probe::kSource, pre.requested());
		pre.resultFrom(Probe::kSource);
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	effect.state.animated[indexOf(PF_Param_FLOAT_SLIDER)] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = seconds * 8; };
	const premiere::GpuFilter filter(filterEntry());
	const premiere::GpuInstance first(filter, effect.values());
	const premiere::GpuInstance second(filter, effect.values());
	ASSERT_EQ(first.created, suiteError_NoError);
	std::vector<std::thread> threads;
	for (int thread = 0; thread < 4; ++thread) {
		threads.emplace_back([&, thread] {
			for (int frame = 0; frame < 8; ++frame) {
				premiere::GpuSettings settings;
				settings.time = premiere::kTicks / 8 * (thread * 8 + frame);
				if ((thread % 2 == 0 ? first : second).render(settings).error != PF_Err_NONE) {
					++wrong;
				}
			}
		});
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(wrong, 0);
}

#endif
