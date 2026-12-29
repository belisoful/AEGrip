// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Effects in OfxGrip's model, run by the bridge in the mini host.
#include "OfxModel.hpp"

#include "../minihost/Premiere.hpp"

#include "adapters/ofxgrip/Objects.hpp"

#include <aegrip/adapters/ofxgrip/FontMenu.hpp>
#include <aegrip/adapters/ofxgrip/KernelImageEffect.hpp>
#include <aegrip/adapters/ofxgrip/MaskMix.hpp>
#include <aegrip/adapters/ofxgrip/RetimerEffect.hpp>
#include <aegrip/adapters/ofxgrip/TransitionEffect.hpp>
#include <aegrip/adapters/ofxgrip/Unpremultiply.hpp>

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalKernelBackend.hpp>
#endif

#include <thread>

AEGRIP_DECLARE_KERNEL(GripTrail);
AEGRIP_DECLARE_KERNEL(GripCurves);

using namespace ofxmodel;

namespace {

/*! One parameter of every type. The identifiers count from 1. */
void everything(ContextDescriptor& context)
{
	ParamSetDescriptor& p = context.params();
	p.addDouble("gain").id(1).defaultValue(1.5).range(0, 10).displayRange(0, 4);
	p.addDouble("turn").id(2).doubleType(DoubleType::Angle).defaultValue(30);
	p.addDouble2D("center").id(3).doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.25, 0.75});
	p.addDouble2D("size").id(4).defaultValue({3, 4}).range({0, 0}, {9, 9});
	p.addInteger("count").id(5).defaultValue(7).range(0, 20);
	p.addRGB("tint").id(6).defaultValue({1, 0, 0});
	p.addRGBA("wash").id(7).defaultValue({0, 1, 0, 0.5});
	p.addBoolean("flip").id(8).label("Flip").defaultValue(true);
	p.addChoice("look").id(9).option("Plain").option("Strong").defaultIndex(1);
	p.addStrChoice("mode").id(10).option("a", "Mode A").option("b", "Mode B").defaultValue("b");
	p.addString("title").id(11).defaultValue("Hello");
	p.addBytes("data").id(12).defaultValue({1, 2, 3});
	p.addParametric("curve").id(13).curves(1).range(0, 1).point(0, 0, 0).point(0, 1, 0.5);
	const GroupParam group = p.addGroup("shape").id(14);
	p.addPushButton("go").id(15).parent(group);
	p.addInteger2D("grid").id(16).defaultValue({2, 5}).parent(group);
}

/*! The gradient, times a gain. */
PixelF scaled(double x, double y, float gain, double seconds = 0)
{
	const PixelF c = gradient(x, y, seconds);
	return {c.r * gain, c.g * gain, c.b * gain, c.a};
}

class OfxGripEffect : public OfxModel {
};

}  // namespace

TEST_F(OfxGripEffect, EveryParameterTypeReachesTheRenderWithItsDefault)
{
	script.context = everything;
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(30, 4), scaled(30.5, 4.5, 1.5f)), 1e-5f);
	ASSERT_EQ(seen.size(), 1u);
	const RenderSnapshot& s = seen.back();
	EXPECT_EQ(s.number(1), 1.5);
	EXPECT_NEAR(s.number(2), 30, 1e-4) << "counterclockwise";
	EXPECT_EQ(s.point(3), (Point2D{10, 22.5})) << "from the bottom left";
	EXPECT_EQ(s.point(4), (Point2D{3, 4}));
	EXPECT_EQ(s.integer(5), 7);
	EXPECT_EQ(s.rgb(6), (RGB{1, 0, 0}));
	EXPECT_NEAR(s.rgba(7).g, 1, 1e-9);
	EXPECT_NEAR(s.rgba(7).a, 0.5, 1e-9);
	EXPECT_TRUE(s.boolean(8));
	EXPECT_EQ(s.integer(9), 1);
	EXPECT_EQ(s.string(10), "b");
	EXPECT_EQ(s.string(11), "Hello");
	ASSERT_NE(s.value(12), nullptr);
	EXPECT_EQ(s.value(12)->as<Bytes>(), (Bytes{1, 2, 3}));
	EXPECT_FALSE(s.has(15)) << "a button has no value";
	EXPECT_EQ(s.point(16), (Point2D{2, 5}));
}

TEST_F(OfxGripEffect, AdobesControlsCarryTheDeclaration)
{
	script.context = everything;
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(declared(1).param_type, PF_Param_FLOAT_SLIDER);
	EXPECT_EQ(declared(1).u.fs_d.slider_max, 4);
	EXPECT_EQ(declared(1).u.fs_d.valid_max, 10);
	EXPECT_EQ(declared(2).param_type, PF_Param_ANGLE);
	EXPECT_EQ(declared(2).u.ad.dephault, -30 * 65536) << "Adobe turns clockwise";
	EXPECT_EQ(declared(3).param_type, PF_Param_POINT);
	EXPECT_EQ(declared(3).u.td.y_dephault, 25 << 16) << "a percentage from the top";
	EXPECT_EQ(declared(6).param_type, PF_Param_COLOR);
	EXPECT_EQ(declared(8).param_type, PF_Param_CHECKBOX);
	EXPECT_EQ(declared(9).param_type, PF_Param_POPUP);
	EXPECT_EQ(declared(9).u.pd.dephault, 2);
	EXPECT_EQ(declared(14).param_type, PF_Param_GROUP_START);
	EXPECT_EQ(declared(15).param_type, PF_Param_BUTTON);
}

TEST_F(OfxGripEffect, AnIdentifierFromANameStaysTheSame)
{
	script.context = [](ContextDescriptor& context) {
		context.params().addDouble("first");
		context.params().addDouble("second");
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const A_long first = plugin->params.at(static_cast<std::size_t>(named("first"))).uu.id;
	EXPECT_GE(first, 5000);
	EXPECT_LE(first, 9990);
	script.context = [](ContextDescriptor& context) {
		context.params().addDouble("second");
		context.params().addDouble("third");
		context.params().addDouble("first");
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(plugin->params.at(static_cast<std::size_t>(named("first"))).uu.id, first) << "the order does not matter";
}

TEST_F(OfxGripEffect, TwoNamesWithOneIdentifierAreRefusedUntilOneGetsItsOwn)
{
	const auto hash = [](const std::string& name) {
		std::uint32_t value = 2166136261u;
		for (const char c : name) {
			value = (value ^ static_cast<std::uint8_t>(c)) * 16777619u;
		}
		return value % 4991;
	};
	std::map<std::uint32_t, std::string> names;
	std::string a;
	std::string b;
	for (int i = 0; b.empty(); ++i) {
		const std::string name = "p" + std::to_string(i);
		const auto [found, isNew] = names.emplace(hash(name), name);
		if (!isNew) {
			a = found->second;
			b = name;
		}
	}
	script.context = [&](ContextDescriptor& context) {
		context.params().addDouble(a);
		context.params().addDouble(b);
	};
	EXPECT_NE(load(), PF_Err_NONE);
	EXPECT_NE(plugin->message.find(b), std::string::npos) << plugin->message;
	script.registration.parameterIds = {{b, 77}};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_NE(index(77), -1);
}

TEST_F(OfxGripEffect, AnImageIsPremultipliedAndStandsOnItsBottomRow)
{
	std::vector<float> read;
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		const auto* pixel = reinterpret_cast<const float*>(frame.input("Source")->view.pixel(20, 10));
		read.assign(pixel, pixel + 4);
		return scale(frame, 1);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const PixelF color = gradient(20.5, 19.5, 0).premultiplied();
	for (const auto& [bits, step] : {std::pair{8, 1.0f / 255}, std::pair{16, 1.0f / 32768}, std::pair{32, 1e-6f}}) {
		RenderSettings settings;
		settings.bits = bits;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_NEAR(read[0], color.r, step * 1.5f);
		EXPECT_NEAR(read[3], color.a, step * 1.5f);
		EXPECT_LT(worst(frame.at(20, 19), gradient(20.5, 19.5, 0)), step * 1.5f);
	}
}

TEST_F(OfxGripEffect, APointIsInSquarePixels)
{
	script.context = everything;
	RectD definition;
	script.interest = [&](ImageEffect& effect, const RegionArgs& args) {
		definition = effect.clip("Source").regionOfDefinition(args.time).value_or(RectD{});
		return std::optional<ClipRegions>();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.pixelAspect = {2, 1};
	for (const int down : {1, 2}) {
		settings.downsampleX = down;
		settings.downsampleY = down;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_NEAR(seen.back().point(3).x, 20, 1e-3);
		EXPECT_NEAR(seen.back().point(3).y, 22.5, 1e-3);
		EXPECT_EQ(definition, (RectD{0, 0, 80, 30}));
		EXPECT_EQ(seen.back().info().pixelAspect, 2);
		EXPECT_EQ(seen.back().info().renderScale.x, 1.0 / down);
	}
}

TEST_F(OfxGripEffect, AnEffectGrowsItsOutputAndReadsAWiderSource)
{
	script.definition = [](ImageEffect& effect, const RegionArgs& args) {
		const RectD r = effect.clip("Source").regionOfDefinition(args.time).value();
		return RectD{r.x1 - 5, r.y1 - 2, r.x2, r.y2};
	};
	script.interest = [](ImageEffect&, const RegionArgs& args) {
		const RectD r = args.regionOfInterest;
		return ClipRegions{{"Source", {r.x1 - 3, r.y1, r.x2, r.y2}}};
	};
	script.render = [](ImageEffect&, RenderFrame& frame) {
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					auto* out = reinterpret_cast<float*>(frame.output.pixel(x, y));
					std::fill(out, out + 4, 1.0f);
				}
			}
		});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.largest, (PixelRect{-5, 0, 40, 32})) << "the bottom is down in Adobe's pixels";
	RenderSettings settings;
	settings.requested = PixelRect{10, 6, 20, 16};
	frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.result, (PixelRect{10, 6, 20, 16}));
	EXPECT_TRUE(std::any_of(frame.checkouts.begin(), frame.checkouts.end(), [](const Checkout& each) { return each.asked == PixelRect{7, 6, 20, 16}; }));
}

TEST_F(OfxGripEffect, TheFramesAnEffectNamesAreThereToRead)
{
	script.describe = [](EffectDescriptor& effect) { effect.temporalAccess = true; };
	script.context = [](ContextDescriptor& context) { context.clip("Source").temporalAccess(); };
	script.frames = [](Time time) { return ClipFrames{{"Source", {{time - 1, time + 1}}}}; };
	std::vector<float> blues;
	bool other = true;
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		blues.clear();
		for (const Time t : {-1.0, 0.0, 1.0}) {
			const InputImage* image = frame.inputAt("Source", frame.args.time + t);
			blues.push_back(image == nullptr ? -1 : reinterpret_cast<const float*>(image->view.pixel(39, 15))[2]);
		}
		other = frame.inputAt("Source", frame.args.time + 5) != nullptr;
		return scale(frame, 1);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.time = 1001 * 48;
	const Rendered frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	ASSERT_EQ(blues.size(), 3u);
	const double alpha = 0.5 + 39.5 / 80;
	for (int i = 0; i < 3; ++i) {
		EXPECT_NEAR(blues[static_cast<std::size_t>(i)], (47 + i) * 1001.0 / 24000 / 10 * alpha, 1e-4) << i;
	}
	EXPECT_FALSE(other) << "a frame the effect did not name";
}

TEST_F(OfxGripEffect, TooManyFramesFailTheRender)
{
	// Steps of one frame no longer change a number of the second size.
	for (const FrameRange range : {FrameRange{0, 1e9}, FrameRange{1e17, 1e17 + 64}}) {
		script.frames = [range](Time) { return ClipFrames{{"Source", {range}}}; };
		ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
		AppliedEffect effect(*plugin, layer());
		const Rendered frame = effect.render();
		EXPECT_NE(frame.preRenderError, PF_Err_NONE);
		EXPECT_NE(frame.message.find("too many frames"), std::string::npos) << frame.message;
	}
}

TEST_F(OfxGripEffect, AnIdentityPassesTheFrameItNames)
{
	script.identity = [](const RenderSnapshot& snapshot) -> std::optional<Identical> {
		if (snapshot.number(1) != 1) {
			return std::nullopt;
		}
		return Identical{"Source", snapshot.info().time + 24};
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(30, 4), gradient(30.5, 4.5, 1.001)), 1e-5f);
	EXPECT_TRUE(seen.empty()) << "nothing rendered";
	def(effect, 1).u.fs_d.value = 2;
	frame = effect.render();
	EXPECT_EQ(seen.size(), 1u);
	EXPECT_LT(worst(frame.at(30, 4), scaled(30.5, 4.5, 2)), 1e-5f);
}

TEST_F(OfxGripEffect, AMaskIsALayerTheUserPicks)
{
	script.context = [](ContextDescriptor& context) {
		context.params().addDouble("gain").id(1).defaultValue(0).range(0, 10);
		context.add<MaskMix>();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const int mask = named("Mask");
	ASSERT_NE(mask, -1);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(mask)].param_type, PF_Param_LAYER);
	AppliedEffect effect(*plugin, layer());
	Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(30, 4), scaled(30.5, 4.5, 0)), 1e-5f) << "no mask, the whole effect";
	effect.state.layers[mask] = {40, 30, [](double x, double, double) { return PixelF{1, 1, 1, x < 20 ? 1.0f : 0.0f}; }};
	frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(10, 4), scaled(10.5, 4.5, 0)), 1e-5f);
	EXPECT_LT(worst(frame.at(30, 4), scaled(30.5, 4.5, 1)), 1e-5f);
}

TEST_F(OfxGripEffect, AChangeWritesOtherParametersAndNamesItsOwn)
{
	script.context = everything;
	std::vector<InstanceChangedArgs> changes;
	script.changed = [&](ImageEffect& effect, const InstanceChangedArgs& change) {
		changes.push_back(change);
		if (change.name != "look") {
			return Error::none();
		}
		ParamSet& params = effect.params();
		EXPECT_TRUE(params.write(1, std::nullopt, Value(4.0)).ok());
		EXPECT_TRUE(params.write(3, std::nullopt, Value(Point2D{8, 5})).ok());
		EXPECT_TRUE(params.write(7, std::nullopt, Value(RGBA{0, 0, 1, 0.25})).ok());
		EXPECT_TRUE(params.write(10, std::nullopt, Value(std::string("a"))).ok());
		EXPECT_TRUE(params.write(11, std::nullopt, Value(std::string("New"))).ok());
		EXPECT_TRUE(params.setSecret(params.handle("flip"), true).ok());
		Value gain;
		EXPECT_TRUE(params.read(1, std::nullopt, gain).ok());
		EXPECT_EQ(gain.toDouble(), 4) << "a read sees the write";
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(9), [](PF_ParamDef& value) { value.u.pd.value = 1; }), PF_Err_NONE) << effect.message;
	ASSERT_EQ(changes.size(), 1u);
	EXPECT_EQ(changes[0].reason, ChangeReason::UserEdited);
	EXPECT_FALSE(changes[0].isClip);
	EXPECT_EQ(def(effect, 3).u.td.y_value, 25 << 16);
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(index(8)) != 0);
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	const RenderSnapshot& s = seen.back();
	EXPECT_EQ(s.number(1), 4);
	EXPECT_EQ(s.point(3), (Point2D{8, 5}));
	EXPECT_NEAR(s.rgba(7).a, 0.25, 1e-9);
	EXPECT_EQ(s.integer(9, -1), 0);
	EXPECT_EQ(s.string(10), "a");
	EXPECT_EQ(s.string(11), "New");
	EXPECT_EQ(changes.size(), 1u) << "the effect's own writes are no change";
	ASSERT_EQ(effect.change(index(15)), PF_Err_NONE);
	EXPECT_EQ(changes.back().name, "go");
}

TEST_F(OfxGripEffect, AnUndoIsReportedAtTheNextRefresh)
{
	std::vector<InstanceChangedArgs> changes;
	Error write;
	script.changed = [&](ImageEffect& effect, const InstanceChangedArgs& change) {
		changes.push_back(change);
		if (change.reason == ChangeReason::TimeChanged) {
			write = effect.params().write(1, std::nullopt, Value(9.0));
		}
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(changes.empty());
	ASSERT_EQ(effect.change(index(1), [](PF_ParamDef& value) { value.u.fs_d.value = 3; }), PF_Err_NONE);
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	ASSERT_EQ(changes.size(), 1u) << "a change that was reported";
	def(effect, 1).u.fs_d.value = 1;
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	ASSERT_EQ(changes.size(), 2u);
	EXPECT_EQ(changes[1].name, "gain");
	EXPECT_EQ(changes[1].reason, ChangeReason::TimeChanged);
	EXPECT_EQ(write.code(), ErrorCode::WrongPhase);
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_EQ(changes.size(), 2u);
}

TEST_F(OfxGripEffect, ANewObjectReadsItsParametersAndWritesNone)
{
	double gain = 0;
	Error write;
	script.created = [&](ImageEffect& effect) {
		Value value;
		EXPECT_TRUE(effect.params().read(1, std::nullopt, value).ok());
		gain = value.toDouble();
		write = effect.params().write(1, std::nullopt, Value(2.0));
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_EQ(gain, 1);
	EXPECT_EQ(write.code(), ErrorCode::WrongPhase);
}

TEST_F(OfxGripEffect, AnObjectEndsWithTheLastCopyOfItsEffect)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		EXPECT_EQ(creations, 1);
		EXPECT_EQ(living, 1);
		AppliedEffect other(*plugin, layer());
		ASSERT_EQ(other.render().error, PF_Err_NONE);
		EXPECT_EQ(living, 2);
	}
	EXPECT_EQ(living, 0);
}

TEST_F(OfxGripEffect, TheObjectUsedLongestAgoLeavesAFullTable)
{
	Objects objects;
	const std::shared_ptr<ImageEffect> first = objects.keep("0", std::make_shared<Author>());
	const std::shared_ptr<ImageEffect> second = objects.keep("1", std::make_shared<Author>());
	EXPECT_EQ(objects.keep("1", std::make_shared<Author>()), second) << "the first one stays";
	for (std::size_t i = 2; i < Objects::kMost; ++i) {
		objects.keep(std::to_string(i), std::make_shared<Author>());
	}
	EXPECT_EQ(objects.find("0"), first);
	objects.keep("one more", std::make_shared<Author>());
	EXPECT_EQ(objects.size(), Objects::kMost);
	EXPECT_EQ(objects.find("0"), first);
	EXPECT_EQ(objects.find("1"), nullptr);
}

TEST_F(OfxGripEffect, ThreadsShareOneObject)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const std::shared_ptr<const Scene> scene = effect.scene();
	std::vector<Rendered> frames(8);
	std::vector<std::thread> threads;
	for (Rendered& frame : frames) {
		threads.emplace_back([&scene, &frame] { frame = scene->render(); });
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	for (const Rendered& frame : frames) {
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_TRUE(frame == frames[0]);
	}
	EXPECT_EQ(living, 1) << "the objects of the slower threads ended";
}

TEST_F(OfxGripEffect, AnUnsafeEffectRendersOneFrameAtATime)
{
	script.describe = [](EffectDescriptor& effect) { effect.threadSafety = ThreadSafety::InstanceSafe; };
	std::atomic<int> running{0};
	std::atomic<int> most{0};
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		most = std::max(most.load(), ++running);
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
		const Error error = scale(frame, 1);
		--running;
		return error;
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const std::shared_ptr<const Scene> scene = effect.scene();
	std::vector<std::thread> threads;
	for (int i = 0; i < 4; ++i) {
		threads.emplace_back([&scene] { EXPECT_EQ(scene->render().error, PF_Err_NONE); });
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(most, 1);
}

TEST_F(OfxGripEffect, TheCacheKeyFollowsWhatTheSnapshotHolds)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered first = effect.render();
	RenderSettings later;
	later.time = 1001 * 5;
	EXPECT_EQ(effect.render(later).dependencies, first.dependencies) << "a still frame stays cached";
	def(effect, 1).u.fs_d.value = 2;
	EXPECT_NE(effect.render().dependencies, first.dependencies);
}

TEST_F(OfxGripEffect, AGeneratorCoversTheLayer)
{
	script.describe = [](EffectDescriptor& effect) { effect.contexts = {EffectKind::Generator}; };
	script.context = [](ContextDescriptor&) {};
	script.render = [](ImageEffect& effect, RenderFrame& frame) {
		EXPECT_EQ(effect.context(), EffectKind::Generator);
		EXPECT_EQ(frame.source(), nullptr);
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					auto* out = reinterpret_cast<float*>(frame.output.pixel(x, y));
					out[0] = out[1] = out[2] = static_cast<float>(y) / 30;
					out[3] = 1;
				}
			}
		});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.result, (PixelRect{0, 0, 40, 30}));
	EXPECT_NEAR(frame.at(5, 29).r, 0, 1e-6);
	EXPECT_NEAR(frame.at(5, 0).r, 29.0 / 30, 1e-6);
	EXPECT_TRUE(frame.checkouts.empty()) << "a generator reads no layer";
}

namespace {

class Dissolve final : public TransitionEffect {
protected:
	void configure(EffectDescriptor& effect) override { effect.label = "Dissolve"; }
	Error blend(RenderFrame& frame, const InputImage& from, const InputImage& to, double amount) override
	{
		const auto t = static_cast<float>(amount);
		return frame.forEachBand([&](const RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					auto* out = reinterpret_cast<float*>(frame.output.pixel(x, y));
					const auto* a = reinterpret_cast<const float*>(from.view.pixel(x, y));
					const auto* b = reinterpret_cast<const float*>(to.view.pixel(x, y));
					for (int c = 0; c < 4; ++c) {
						out[c] = a[c] * (1 - t) + b[c] * t;
					}
				}
			}
		});
	}
};

}  // namespace

TEST_F(OfxGripEffect, ATransitionBlendsTwoLayersAlongASlider)
{
	script.make = makerOf<Dissolve>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	int amount = -1;
	int to = -1;
	for (std::size_t i = 1; i < plugin->params.size(); ++i) {
		if (plugin->params[i].param_type == PF_Param_FLOAT_SLIDER) {
			amount = static_cast<int>(i);
		} else if (plugin->params[i].param_type == PF_Param_LAYER) {
			to = static_cast<int>(i);
		}
	}
	ASSERT_NE(amount, -1);
	ASSERT_NE(to, -1);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(amount)].u.fs_d.valid_max, 100);
	{
		AppliedEffect effect(*plugin, {40, 30, [](double, double, double) { return PixelF{1, 0, 0, 1}; }});
		effect.state.layers[to] = {40, 30, [](double, double, double) { return PixelF{0, 1, 0, 1}; }};
		for (const double percent : {0.0, 25.0, 100.0}) {
			effect.state.values[static_cast<std::size_t>(amount)].u.fs_d.value = percent;
			const Rendered frame = effect.render();
			ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
			const auto t = static_cast<float>(percent / 100);
			EXPECT_LT(worst(frame.at(9, 9), {1 - t, t, 0, 1}), 1e-5f) << percent;
		}
	}
}

TEST_F(OfxGripEffect, ARetimerShowsAnotherTimeAndBlendsTwoFrames)
{
	/*! Plays the source at a speed. */
	class Speed final : public RetimerEffect {
	protected:
		void configure(EffectDescriptor& effect) override { effect.label = "Speed"; }
		void declare(ContextDescriptor& context) override { speed_ = context.params().addDouble("speed").id(1).defaultValue(2).range(0, 10); }
		Time sourceTime(const RenderSnapshot& snapshot) const override { return snapshot.info().time * snapshot.number(speed_.id, 1); }

	private:
		DoubleParam speed_;
	};
	script.make = makerOf<Speed>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_WIDE_TIME_INPUT));
	{
		AppliedEffect effect(*plugin, layer());
		const auto blue = [&](A_long frame, double speed) {
			def(effect, 1).u.fs_d.value = speed;
			RenderSettings settings;
			settings.time = 1001 * frame;
			const Rendered rendered = effect.render(settings);
			EXPECT_EQ(rendered.error, PF_Err_NONE) << rendered.message;
			// The gradient's blue is a tenth of the time in seconds.
			return rendered.at(20, 15).b * 10 * 24000 / 1001;
		};
		EXPECT_NEAR(blue(6, 2), 12, 1e-3) << "a time on a frame";
		EXPECT_NEAR(blue(5, 0.5), 2.5, 1e-3) << "half way between two frames";
		EXPECT_NEAR(blue(7, 1), 7, 1e-3);
	}
}

TEST_F(OfxGripEffect, ARetimerBlendsFramesOfDifferentSizes)
{
	class Half final : public RetimerEffect {
	protected:
		void configure(EffectDescriptor& effect) override { effect.label = "Half"; }
		Time sourceTime(const RenderSnapshot& snapshot) const override { return snapshot.info().time / 2; }
	};
	script.make = makerOf<Half>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	{
		Picture picture = layer();
		picture.color = [](double, double, double) { return PixelF{1, 1, 1, 1}; };
		// The frames 2 and 5 are smaller than the ones before them. There is no frame from 9 on.
		picture.extent = [](double seconds) {
			const long frame = std::lround(seconds * 24000 / 1001);
			return frame > 8 ? PixelRect{} : frame == 2 || frame == 5 ? PixelRect{0, 0, 20, 30} : PixelRect{0, 0, 40, 30};
		};
		AppliedEffect effect(*plugin, picture);
		RenderSettings settings;
		settings.time = 1001 * 3;
		const Rendered whole = effect.render(settings);
		ASSERT_EQ(whole.error, PF_Err_NONE) << whole.message;
		EXPECT_EQ(whole.largest, (PixelRect{0, 0, 40, 30})) << "both frames count";
		EXPECT_NEAR(whole.at(10, 15).a, 1, 1e-5);
		EXPECT_NEAR(whole.at(30, 15).a, 0.5, 1e-5);
		settings.requested = PixelRect{25, 0, 40, 30};
		const Rendered part = effect.render(settings);
		ASSERT_EQ(part.error, PF_Err_NONE) << part.message;
		EXPECT_NEAR(part.at(30, 15).a, 0.5, 1e-5) << "a part looks like the whole";
		settings.time = 1001 * 9;
		EXPECT_NEAR(effect.render(settings).at(30, 15).a, 0.5, 1e-5) << "the later frame is the larger one here";
		settings.time = 1001 * 11;
		EXPECT_NEAR(effect.render(settings).at(30, 15).a, 0.5, 1e-5);
		settings.time = 1001 * 17;
		EXPECT_NEAR(effect.render(settings).at(30, 15).a, 1, 1e-5) << "the last frame stands for the missing one";
	}
}

TEST_F(OfxGripEffect, TheTimeMarkerMovesInAChangeOnly)
{
	script.context = everything;
	ErrorCode inRender = ErrorCode::None;
	script.changed = [](ImageEffect& effect, const InstanceChangedArgs& change) { return change.name == "go" ? effect.host().time().movePlayhead(24) : Error::none(); };
	script.render = [&](ImageEffect& effect, RenderFrame& frame) {
		inRender = effect.host().time().movePlayhead(24).code();
		return scale(frame, 1);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_NE(inRender, ErrorCode::None);
	ASSERT_EQ(effect.change(index(15)), PF_Err_NONE) << effect.message;
	ASSERT_TRUE(effect.state.composition.timeMarker);
	EXPECT_NEAR(*effect.state.composition.timeMarker, 1.001, 1e-4);
}

TEST_F(OfxGripEffect, AFontMenuKeepsItsFamily)
{
	std::string family;
	script.context = [&](ContextDescriptor& context) {
		context.add<FontMenu>(FontMenuOptions{.id = 20});
	};
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		family = frame.snapshot.string(20);
		return scale(frame, 1);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const auto second = [&] {
		const std::string all = plugin->paramTexts.at(static_cast<std::size_t>(index(20)));
		const std::size_t start = all.find('|') + 1;
		return all.substr(start, all.find('|', start) - start);
	};
	std::string expected = second();
	ASSERT_FALSE(expected.empty());
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.change(index(20), [](PF_ParamDef& value) { value.u.pd.value = 2; }), PF_Err_NONE);
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		EXPECT_EQ(family, expected);
		def(effect, 20).u.pd.value = 1;
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		EXPECT_EQ(family, expected) << "another machine lists other fonts, so the saved name counts";
	}
	ASSERT_EQ(load(premiere::options()), PF_Err_NONE) << plugin->message;
	expected = second();
	AppliedEffect effect(*plugin, layer());
	def(effect, 20).u.pd.value = 2;
	ASSERT_EQ(premiere::render(*premiere::renderCopy(effect)).error, PF_Err_NONE);
	EXPECT_EQ(family, expected) << "Premiere takes no write, so the menu counts (Q-PPRO-001)";
}

TEST_F(OfxGripEffect, AFontPlaceBeyondTheListReadsTheStoredName)
{
	std::string family;
	script.context = [&](ContextDescriptor& context) {
		context.params().addDouble("gain").id(1).defaultValue(1).range(0, 10);
		context.add<FontMenu>(FontMenuOptions{.id = 20});
	};
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		family = frame.snapshot.string(20);
		return scale(frame, 1);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.change(index(20), [](PF_ParamDef& value) { value.u.pd.value = 2; }), PF_Err_NONE);
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	const std::string picked = family;
	// On a machine with fewer fonts the saved place is past the last entry.
	def(effect, 20).u.pd.value = plugin->params.at(static_cast<std::size_t>(index(20))).u.pd.num_choices + 5;
	const Rendered frame = effect.render();
	EXPECT_EQ(frame.preRenderError, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(family, picked);
	EXPECT_EQ(effect.updateUI(), PF_Err_NONE) << effect.message;
	EXPECT_EQ(effect.change(index(1)), PF_Err_NONE) << effect.message;
}

TEST_F(OfxGripEffect, PremiereProRendersInSoftware)
{
	script.context = everything;
	ASSERT_EQ(load(premiere::options()), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = premiere::render(*premiere::renderCopy(effect));
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(30, 4), scaled(30.5, 4.5, 1.5f)), 1e-5f);
	EXPECT_EQ(seen.back().string(11), "Hello");
}

TEST_F(OfxGripEffect, ARenderErrorReachesTheUser)
{
	script.render = [](ImageEffect&, RenderFrame&) { return Error::make(ErrorCode::Render, "The film tore"); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	EXPECT_NE(frame.error, PF_Err_NONE);
	EXPECT_NE(frame.message.find("The film tore"), std::string::npos) << frame.message;
}

TEST_F(OfxGripEffect, WhatAdobeCannotDoIsRefusedOrNamed)
{
	script.describe = [](EffectDescriptor& effect) { effect.contexts = {EffectKind::Retimer}; };
	EXPECT_NE(load(), PF_Err_NONE);
	EXPECT_NE(plugin->message.find("retimer"), std::string::npos) << plugin->message;
	script.describe = [](EffectDescriptor& effect) { effect.contexts.clear(); };
	EXPECT_NE(load(), PF_Err_NONE);
	EXPECT_NE(plugin->message.find("context"), std::string::npos) << plugin->message;
	script.describe = [](EffectDescriptor& effect) { effect.contexts = {EffectKind::Filter, EffectKind::Paint}; };
	script.context = [](ContextDescriptor& context) {
		context.params().addPage("Main");
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(native->omissions().size(), 2u);
}

TEST_F(OfxGripEffect, TheLibraryLoadsAndUnloadsOnce)
{
	int loads = 0;
	int unloads = 0;
	script.registration.onLoad = [&](const HostProfile&, LogService&) { ++loads; };
	script.registration.onUnload = [&] { ++unloads; };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(loads, 1);
	EXPECT_EQ(unloads, 0);
	EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
	EXPECT_EQ(unloads, 1);
}

namespace {

struct CurvesEffect final : KernelImageEffect {
	CurvesEffect() : KernelImageEffect(programs()) {}
	void configure(EffectDescriptor& effect) override { effect.label = "Curves"; }
	static const KernelPrograms& programs()
	{
		static const KernelPrograms made({kernelRecordFor(AEGRIP_KERNEL(GripCurves))});
		return made;
	}
};

}  // namespace

TEST_F(OfxModel, EachCurveOfASetHasItsOwnRow)
{
	script.make = makerOf<CurvesEffect>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_NEAR(frame.at(10, 10).r, 0.25f, 1e-4f) << "the first curve is row 0";
	EXPECT_NEAR(frame.at(10, 10).g, 0.5f, 1e-4f);
}

#if defined(AEGRIP_HAS_METAL)

namespace {

/*! Metal on a machine without a device. */
class NoDevice final : public aegrip::KernelBackend {
public:
	aegrip::GpuApi api() const noexcept override { return aegrip::GpuApi::Metal; }
	bool available() const noexcept override { return false; }
	Error dispatch(const aegrip::KernelDispatch&) override { return Error::make(aegrip::ErrorCode::MissingHostFeature, "No device"); }
};

/*! Puts the real backend back. */
struct DeviceReturns {
	~DeviceReturns() { aegrip::KernelEngine::shared().registerBackend(std::make_unique<aegrip::MetalKernelBackend>()); }
};

struct TrailEffect final : KernelImageEffect {
	TrailEffect() : KernelImageEffect(programs()) {}
	void configure(EffectDescriptor& effect) override { effect.label = "Trail"; }
	void declare(ContextDescriptor& context) override { context.add<Unpremultiply>(); }
	static const KernelPrograms& programs()
	{
		static const KernelPrograms made({kernelRecordFor(AEGRIP_KERNEL(GripTrail))});
		return made;
	}
};

}  // namespace

TEST_F(OfxModel, AKernelEffectDeclaresItsGpuRenderOnAMachineWithoutOne)
{
	aegrip::MetalKernelBackend::registerWithEngine();
	const DeviceReturns restore;
	script.make = makerOf<TrailEffect>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	const A_long withDevice = plugin->flags2;
	EXPECT_TRUE(has(withDevice, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32));
	aegrip::KernelEngine::shared().registerBackend(std::make_unique<NoDevice>());
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(plugin->flags2, withDevice) << "the resource was built on another machine";
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No GPU device";
	}
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.gpu = true;
	EXPECT_NE(effect.render(settings).error, PF_Err_NONE);
	plugin->tearDownGpu();
}

#endif
