// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The parameters, the host services, and the lock behind an effect object of OfxGrip's model.
#include "OfxModel.hpp"

#include <chrono>
#include <thread>

using namespace ofxmodel;

namespace {

ParametricParam curve;
Double2DParam center;
DoubleParam gain;

void declare(ContextDescriptor& context)
{
	ParamSetDescriptor& p = context.params();
	gain = p.addDouble("gain").id(1).label("Gain").defaultValue(1).range(0, 10);
	p.addDouble("copy").id(2).defaultValue(0).range(0, 10);
	center = p.addDouble2D("center").id(3).doubleType(DoubleType::XYAbsolute).defaultCoordinates(CoordinateSystem::Normalised).defaultValue({0.5, 0.5});
	curve = p.addParametric("curve").id(4).curves(2).range(0, 1).point(0, 0, 0).point(0, 1, 0.5);
	p.addPushButton("go").id(5);
	p.addChoice("look").id(6).option("A").option("B");
	context.addClip("Matte").optional();
}

class OfxGripParamSet : public OfxModel {
protected:
	/*! Runs `work` in the change that a click on the button reports. */
	void click(const std::function<void(ImageEffect&)>& work)
	{
		script.context = [this](ContextDescriptor& context) {
			declare(context);
			if (pairs) {
				context.params().addDouble2D("size").id(20).defaultValue({3, 4});
			}
		};
		int runs = 0;
		script.changed = [&](ImageEffect& effect, const InstanceChangedArgs& change) {
			if (change.name == "go") {
				++runs;
				work(effect);
			}
			return Error::none();
		};
		if (plugin == nullptr) {
			ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
			applied = std::make_unique<AppliedEffect>(*plugin, layer());
		}
		if (before) {
			before(*applied);
		}
		ASSERT_EQ(applied->change(index(5)), PF_Err_NONE) << applied->message;
		EXPECT_EQ(runs, 1);
	}
	void TearDown() override
	{
		applied.reset();
		OfxModel::TearDown();
	}

	std::unique_ptr<AppliedEffect> applied;
	std::function<void(AppliedEffect&)> before;
	/*! Declares a parameter that Adobe holds as two. */
	bool pairs{false};
};

}  // namespace

TEST_F(OfxGripParamSet, ACurveIsEditedPointByPointAndSampledForTheRender)
{
	click([](ImageEffect& effect) {
		ParamSet& p = effect.params();
		std::vector<Point2D> points;
		EXPECT_TRUE(p.curvePoints(curve, 0, 0, points).ok());
		EXPECT_EQ(points, (std::vector<Point2D>{{0, 0}, {1, 0.5}}));
		double value = 0;
		EXPECT_TRUE(p.curveValue(curve, 0, 0, 0.5, value).ok());
		EXPECT_NEAR(value, 0.25, 1e-9);
		EXPECT_TRUE(p.addCurvePoint(curve, 0, 0, {0.5, 1}).ok());
		EXPECT_TRUE(p.setCurvePoint(curve, 0, 0, 0, {0, 0.125}).ok());
		EXPECT_TRUE(p.curveValue(curve, 0, 0, 0.5, value).ok());
		EXPECT_NEAR(value, 1, 1e-9);
		EXPECT_EQ(p.setCurvePoint(curve, 0, 0, 9, {0, 0}).code(), ErrorCode::BadIndex);
		EXPECT_EQ(p.deleteCurvePoint(curve, 0, 9).code(), ErrorCode::BadIndex);
		EXPECT_FALSE(p.addCurvePoint(curve, 2, 0, {0, 0}).ok()) << "there are two curves";
		EXPECT_FALSE(p.curvePoints(ParametricParam{{"gain", 1}}, 0, 0, points).ok());
	});
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	EXPECT_NEAR(curve.in(seen.back(), 0, 0), 0.125, 1e-4);
	EXPECT_NEAR(curve.in(seen.back(), 0, 0.5), 1, 1e-2);
	EXPECT_NEAR(curve.in(seen.back(), 1, 0.3), 0.3, 1e-4) << "the other curve is the identity";
	click([](ImageEffect& effect) {
		ParamSet& p = effect.params();
		std::vector<Point2D> points;
		EXPECT_TRUE(p.curvePoints(curve, 0, 0, points).ok());
		EXPECT_EQ(points.size(), 3u) << "the project keeps the curve";
		EXPECT_TRUE(p.deleteCurvePoint(curve, 0, 0).ok());
		EXPECT_TRUE(p.curvePoints(curve, 0, 0, points).ok());
		EXPECT_EQ(points.size(), 2u);
		EXPECT_TRUE(p.deleteCurvePoints(curve, 0).ok());
		double value = 0;
		EXPECT_TRUE(p.curveValue(curve, 0, 0, 0.75, value).ok());
		EXPECT_NEAR(value, 0.75, 1e-9) << "without a point it is the identity";
	});
}

TEST_F(OfxGripParamSet, AKeyframedParameterTakesAndLosesKeyframes)
{
	before = [this](AppliedEffect& effect) {
		effect.state.animated[index(1)] = [](double seconds, PF_ParamDef& value) { value.u.fs_d.value = seconds; };
		effect.state.keys[index(1)] = {0, 1001.0 / 24000 * 48};
	};
	click([](ImageEffect& effect) {
		ParamSet& p = effect.params();
		std::vector<Time> times;
		EXPECT_TRUE(p.keyTimes(gain, times).ok());
		ASSERT_EQ(times.size(), 2u);
		EXPECT_NEAR(times[1], 48, 1e-3);
		unsigned count = 0;
		EXPECT_TRUE(p.keyCount(p.handle("copy"), count).ok());
		EXPECT_EQ(count, 0u);
		EXPECT_NEAR(p.get(gain, 24), 1.001, 1e-6) << "a value at another time";
		EXPECT_TRUE(p.set(gain, 3, 24).ok());
		EXPECT_NEAR(p.get(gain, 24), 3, 1e-6);
		EXPECT_TRUE(p.keyTimes(gain, times).ok());
		EXPECT_EQ(times.size(), 3u) << "a value at another time is a keyframe";
		EXPECT_TRUE(p.write(2, 24, Value(3.0)).ok()) << "a value without keyframes is the same at every time";
		EXPECT_EQ(p.copy(p.handle("copy"), gain).code(), ErrorCode::Unsupported);
		EXPECT_TRUE(p.deleteKey(gain, 0).ok());
		EXPECT_TRUE(p.keyTimes(gain, times).ok());
		EXPECT_EQ(times.size(), 2u);
		EXPECT_TRUE(p.deleteAllKeys(gain).ok());
		EXPECT_TRUE(p.keyCount(gain, count).ok());
		EXPECT_EQ(count, 0u);
		EXPECT_EQ(p.deleteAllKeys(curve).code(), ErrorCode::Unsupported) << "a value of the framework's own";
		EXPECT_EQ(p.deleteAllKeys({"none", 99}).code(), ErrorCode::NotFound);
	});
	EXPECT_EQ(def(*applied, 2).u.fs_d.value, 3);
}

TEST_F(OfxGripParamSet, AKeyframeBetweenTwoFramesIsFoundByItsOwnTime)
{
	before = [this](AppliedEffect& effect) { effect.state.keys[index(1)] = {0, 0.3}; };
	click([](ImageEffect& effect) {
		ParamSet& p = effect.params();
		std::vector<Time> times;
		EXPECT_TRUE(p.keyTimes(gain, times).ok());
		ASSERT_EQ(times.size(), 2u);
		EXPECT_TRUE(p.set(gain, 4, times[1]).ok());
		EXPECT_TRUE(p.keyTimes(gain, times).ok());
		ASSERT_EQ(times.size(), 2u);
		EXPECT_TRUE(p.deleteKey(gain, times[1]).ok());
		EXPECT_TRUE(p.keyTimes(gain, times).ok());
		EXPECT_EQ(times.size(), 1u);
	});
}

TEST_F(OfxGripParamSet, EveryPartOfAPairCountsForItsKeyframes)
{
	int second = 0;
	before = [&](AppliedEffect& effect) {
		second = index(20) + 1;
		effect.state.keys[second] = {0, 1};
	};
	pairs = true;
	click([](ImageEffect& effect) {
		ParamSet& p = effect.params();
		EXPECT_EQ(p.write(20, 12, Value(Point2D{3, std::nan("")})).code(), ErrorCode::Value);
		EXPECT_TRUE(p.write(20, 12, Value(Point2D{3, 4})).ok());
	});
	EXPECT_EQ(applied->state.keys[second - 1].size(), 1u) << "a refused pair changes neither part";
	EXPECT_EQ(applied->state.keys[second].size(), 3u);
}

TEST_F(OfxGripParamSet, ACopyLabelsAndFlagsReachThePanel)
{
	click([](ImageEffect& effect) {
		ParamSet& p = effect.params();
		EXPECT_TRUE(p.set(gain, 7).ok());
		EXPECT_TRUE(p.copy(p.handle("copy"), gain).ok());
		EXPECT_TRUE(p.setLabel(gain, "Power").ok());
		EXPECT_TRUE(p.setFlags(p.handle("copy"), true, false).ok());
		std::string label;
		EXPECT_TRUE(p.label(gain, label).ok());
		EXPECT_EQ(label, "Power");
		bool secret = false;
		bool enabled = true;
		EXPECT_TRUE(p.flags(p.handle("copy"), secret, enabled).ok());
		EXPECT_TRUE(secret);
		EXPECT_FALSE(enabled);
		EXPECT_EQ(p.setOptions(p.handle("look"), {}).code(), ErrorCode::Unsupported);
		EXPECT_EQ(p.setRange(gain, 0, 1).code(), ErrorCode::Unsupported);
		EXPECT_EQ(p.setLabel({"none", 99}, "x").code(), ErrorCode::NotFound);
		Value value;
		EXPECT_EQ(p.read(5, std::nullopt, value).code(), ErrorCode::Unsupported) << "a button";
	});
	EXPECT_EQ(def(*applied, 2).u.fs_d.value, 7);
	ASSERT_EQ(applied->updateUI(), PF_Err_NONE);
	EXPECT_EQ(std::string(applied->shown[index(1)].PF_DEF_NAME), "Power");
	EXPECT_TRUE(applied->hidden.count(index(2)) != 0);
	EXPECT_TRUE(has(applied->shown[index(2)].ui_flags, PF_PUI_DISABLED));
}

TEST_F(OfxGripParamSet, AnObserverSeesAndChangesTheTraffic)
{
	class Observer final : public ParamObserver {
	public:
		Error beforeWrite(const ParamDeclaration& param, std::optional<Time>, Value& value, bool& answered) override
		{
			if (param.name == "copy") {
				return Error::make(ErrorCode::Unsupported, "Not this one");
			}
			answered = value.toDouble() > 8;
			value = Value(value.toDouble() + 1);
			return Error::none();
		}
		void afterWrite(const ParamDeclaration& param, std::optional<Time>, const Value&) override { written.push_back(param.name); }
		void afterRead(const ParamDeclaration&, std::optional<Time>, Value& value) override
		{
			if (doubles) {
				value = Value(value.toDouble() * 2);
			}
		}
		Error beforeControlChange(const ParamDeclaration&, ParamControlChange& change, bool&) override
		{
			change.label = *change.label + "!";
			return Error::none();
		}
		void afterControlChange(const ParamDeclaration&, const ParamControlChange& change) override { written.push_back(*change.label); }

		std::vector<std::string> written;
		bool doubles{false};
	};
	Observer observer;
	script.created = [&](ImageEffect& effect) {
		effect.params().addObserver(observer);
		return Error::none();
	};
	click([&](ImageEffect& effect) {
		ParamSet& p = effect.params();
		EXPECT_TRUE(p.set(gain, 4).ok());
		EXPECT_TRUE(p.set(gain, 9).ok()) << "answered, and not written";
		EXPECT_EQ(p.write(2, std::nullopt, Value(1.0)).code(), ErrorCode::Unsupported);
		observer.doubles = true;
		EXPECT_EQ(p.get(gain), 10);
		observer.doubles = false;
		EXPECT_TRUE(p.setLabel(gain, "Hey").ok());
	});
	EXPECT_EQ(observer.written, (std::vector<std::string>{"gain", "Hey!"}));
	EXPECT_EQ(def(*applied, 1).u.fs_d.value, 5);
}

TEST_F(OfxGripParamSet, StoredDataIsSavedWithTheProject)
{
	click([](ImageEffect& effect) {
		PersistenceService& state = effect.host().state();
		Bytes bytes;
		EXPECT_EQ(state.load("note", bytes).code(), ErrorCode::NotFound);
		EXPECT_TRUE(state.store("note", {1, 2, 3}).ok());
		EXPECT_TRUE(state.store("gone", {4}).ok());
		EXPECT_TRUE(state.remove("gone").ok());
	});
	const Project project = applied->project();
	applied.reset();
	AppliedEffect opened(*plugin, layer(), project);
	int reads = 0;
	Error write;
	script.changed = [&](ImageEffect& effect, const InstanceChangedArgs&) {
		PersistenceService& state = effect.host().state();
		Bytes bytes;
		EXPECT_TRUE(state.load("note", bytes).ok());
		EXPECT_EQ(bytes, (Bytes{1, 2, 3}));
		EXPECT_EQ(state.keys(), (std::vector<std::string>{"note"}));
		++reads;
		return Error::none();
	};
	script.definition = [&](ImageEffect& effect, const RegionArgs&) {
		write = effect.host().state().store("note", {});
		return std::nullopt;
	};
	ASSERT_EQ(opened.change(index(5)), PF_Err_NONE) << opened.message;
	EXPECT_EQ(reads, 1);
	ASSERT_EQ(opened.render().error, PF_Err_NONE);
	EXPECT_EQ(write.code(), ErrorCode::WrongPhase);
}

TEST_F(OfxGripParamSet, TheHostStatesTheTimeTheLayerAndTheClips)
{
	click([](ImageEffect& effect) {
		HostInstance& host = effect.host();
		EXPECT_NEAR(host.time().frameRate(), 24000.0 / 1001, 1e-9);
		EXPECT_EQ(host.time().projectSize(), (Point2D{40, 30}));
		EXPECT_EQ(host.time().timeBounds().first, 0);
		EXPECT_GT(host.time().timeBounds().second, 0);
		EXPECT_EQ(host.pluginId(), "org.belisoful.aegrip.ofxmodel");
		EXPECT_EQ(host.effectLabel(), "Model");
		EXPECT_FALSE(host.paths().userSupportDirectory().empty());
		EXPECT_TRUE(effect.clip("Source").connected());
		EXPECT_FALSE(effect.clip("Nothing").exists());
		EXPECT_EQ(effect.clip("Source").regionOfDefinition(0), std::nullopt) << "the host tells it in a render";
		int bands = 0;
		EXPECT_TRUE(host.threading().parallelFor(3, [&](unsigned, unsigned) { ++bands; }).ok());
		EXPECT_EQ(bands, 3);
		EXPECT_EQ(host.feedback().message(MessageKind::Question, "q", "Really?").code(), ErrorCode::Unsupported);
		EXPECT_TRUE(host.feedback().message(MessageKind::Message, "m", "Done").ok());
	});
	EXPECT_NE(applied->message.find("Done"), std::string::npos) << applied->message;
	bool matte = true;
	script.definition = [&](ImageEffect& effect, const RegionArgs&) {
		matte = effect.clip("Matte").connected();
		EXPECT_TRUE(effect.clip("Source").connected());
		return std::nullopt;
	};
	ASSERT_EQ(applied->render().error, PF_Err_NONE);
	EXPECT_FALSE(matte) << "the user picked no layer";
	std::vector<InstanceChangedArgs> changes;
	script.changed = [&](ImageEffect&, const InstanceChangedArgs& change) {
		changes.push_back(change);
		return Error::none();
	};
	ASSERT_EQ(applied->change(named("Matte")), PF_Err_NONE);
	ASSERT_EQ(changes.size(), 1u);
	EXPECT_TRUE(changes[0].isClip);
	EXPECT_EQ(changes[0].name, "Matte");
}

TEST_F(OfxGripParamSet, ARenderReadsTheSnapshotAndNothingElse)
{
	script.context = declare;
	Error other;
	Error write;
	script.render = [&](ImageEffect& effect, RenderFrame& frame) {
		EXPECT_EQ(effect.params().get(gain), 1);
		Value value;
		other = effect.params().read(1, frame.args.time + 3, value);
		write = effect.params().set(gain, 2);
		return scale(frame, 1);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_EQ(other.code(), ErrorCode::WrongPhase);
	EXPECT_EQ(write.code(), ErrorCode::WrongPhase);
}

TEST_F(OfxGripParamSet, AnUnsafeEffectRendersOneFrameAtATimeInAllItsInstances)
{
	script.describe = [](EffectDescriptor& effect) { effect.threadSafety = ThreadSafety::Unsafe; };
	int members = 0;
	int most = 0;
	script.render = [&](ImageEffect&, RenderFrame& frame) {
		most = std::max(most, ++members);
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
		const Error error = scale(frame, 1);
		--members;
		return error;
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect first(*plugin, layer());
	AppliedEffect second(*plugin, layer());
	const std::vector<std::shared_ptr<const Scene>> scenes{first.scene(), second.scene()};
	std::vector<std::thread> threads;
	for (int i = 0; i < 6; ++i) {
		threads.emplace_back([&scenes, i] { EXPECT_EQ(scenes[static_cast<std::size_t>(i % 2)]->render().error, PF_Err_NONE); });
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(most, 1);
	EXPECT_EQ(living, 2);
}
