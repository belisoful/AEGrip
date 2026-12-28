// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The scene an effect's parameters and its composition make, the stage that draws it, and the simulated
// steps that a project keeps.
#include "../TestEnvironment.hpp"
#include "Panel.hpp"

#include <aegrip/ae/features/CompositionScene.hpp>
#include <aegrip/ae/features/SceneReading.hpp>
#include <aegrip/ae/features/SimulationBake.hpp>
#include <aegrip/ae/features/Space.hpp>
#include <aegrip/ae/features/SpaceStage.hpp>
#include <aegrip/ae/host/SystemServices.hpp>

#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

using namespace sample;

namespace {

/*! Values that can change over time. */
struct Table {
	std::map<std::string, std::function<Value(Time)>> values;
	SceneSource source()
	{
		return {[this](const std::string& name) { return values.count(name) != 0; }, [this](const std::string& name, Time time, Value& out) {
			        out = values.at(name)(time);
			        return failure;
		        }};
	}
	template <typename T>
	void put(const std::string& name, T value)
	{
		values[name] = [value](Time) { return Value(value); };
	}
	Error failure;
};

void expectNear(Float3 a, Float3 b, const char* what)
{
	EXPECT_NEAR(a.x, b.x, 1e-5) << what;
	EXPECT_NEAR(a.y, b.y, 1e-5) << what;
	EXPECT_NEAR(a.z, b.z, 1e-5) << what;
}

/*! A camera of the composition at a place, looking at another one, both in its pixels with y down. */
CompositionMatrix looking(Point3D from, Point3D to)
{
	const Float3 eye{static_cast<float>(from.x), static_cast<float>(from.y), static_cast<float>(from.z)};
	const Float3 forward = normalize(Float3{static_cast<float>(to.x), static_cast<float>(to.y), static_cast<float>(to.z)} - eye);
	const Float3 right = normalize(cross(Float3{0, 1, 0}, forward));
	const Float3 down = cross(forward, right);
	CompositionMatrix matrix{};
	int row = 0;
	for (const Float3& axis : {right, down, forward, eye}) {
		matrix[static_cast<std::size_t>(row)] = {axis.x, axis.y, axis.z, row == 3 ? 1.0 : 0.0};
		++row;
	}
	return matrix;
}

ImageBuffer picture(const RectI& bounds)
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = bounds;
	desc.depth = BitDepth::Float;
	desc.components = Components::RGBA;
	ImageBuffer buffer(desc);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			auto* p = reinterpret_cast<float*>(buffer.view().pixel(x, y));
			p[0] = static_cast<float>(x) / 100;
			p[1] = static_cast<float>(y) / 100;
			p[2] = 0.5f;
			p[3] = 1;
		}
	}
	return buffer;
}

BodyTransforms body(float x)
{
	return {{"box", Float4x4::translation({x, 0, 0})}};
}

StoredFrames storage()
{
	return StoredFrames(std::string(SimulationBake::kStateKey), std::make_shared<SystemPaths>("org.belisoful.aegrip.tests"), "physics");
}

}  // namespace

// ---- the parameters -----------------------------------------------------------------------------------

TEST(SceneReading, ReadsTheAnimatedCameraAndTheLitLights)
{
	Table table;
	table.values["cameraPositionX"] = [](Time time) { return Value(time < 10 ? -1.0 : time > 10 ? 2.0 : 0.0); };
	table.put("cameraPositionY", 0.0);
	table.put("cameraPositionZ", 5.0);
	table.put("cameraFocalLength", 35.0);
	table.put("light1Kind", 4);
	table.put("light1Position", Point3D{0, 4, 0});
	table.put("light1Cone", 20.0);
	table.put("light2Kind", 0);
	table.put("light3Kind", 1);
	table.put("light3Color", RGB{0.2, 0.3, 0.4});
	SceneSnapshot scene;
	ASSERT_TRUE(captureScene(table.source(), 10, 25, scene).ok());
	EXPECT_EQ(scene.camera.cameraToWorld.translationPart(), (Float3{0, 0, 5}));
	ASSERT_TRUE(scene.previousCamera && scene.nextCamera);
	EXPECT_EQ(scene.previousCamera->translationPart(), (Float3{-1, 0, 5}));
	EXPECT_EQ(scene.nextCamera->translationPart(), (Float3{2, 0, 5}));
	EXPECT_NEAR(scene.cameraMotion().linearVelocity.x, 37.5, 1e-3);
	EXPECT_EQ(scene.camera.focalLength, 35.0f);
	EXPECT_EQ(scene.camera.nearPlane, SceneCamera{}.nearPlane) << "a parameter that is missing";
	ASSERT_EQ(scene.lights.size(), 2u) << "a light that is off is no light";
	EXPECT_EQ(scene.lights[0].kind, LightKind::Spot);
	EXPECT_EQ(scene.lights[0].direction, (Float3{0, -1, 0}));
	EXPECT_EQ(scene.lights[0].coneAngle, 20.0f);
	EXPECT_EQ(scene.lights[1].kind, LightKind::Ambient);
	EXPECT_EQ(scene.lights[1].color, (RGB{0.2, 0.3, 0.4}));
}

TEST(SceneReading, WithoutParametersTheCameraFramesTheLayer)
{
	Table table;
	SceneSnapshot scene;
	ASSERT_TRUE(captureScene(table.source(), 0, 24, scene).ok());
	EXPECT_FALSE(scene.previousCamera.has_value());
	EXPECT_EQ(scene.camera.cameraToWorld, SceneCamera::lookAt({0, 0, 50.0f / 24.0f}, {0, 0, 0}, 0));
}

TEST(SceneReading, AFailedReadLeavesTheSceneAsItWas)
{
	Table table;
	table.put("cameraNear", 0.5);
	table.failure = Error::make(ErrorCode::Failed, "No");
	SceneSnapshot scene;
	scene.camera.farPlane = 7;
	EXPECT_EQ(captureScene(table.source(), 0, 24, scene).code(), ErrorCode::Failed);
	EXPECT_EQ(scene.camera.farPlane, 7);
}

TEST(SceneReading, TheListHasEveryKeyOnceAndNoMoreThanTheMostLights)
{
	std::set<std::string> keys;
	for (const SceneParameter& each : sceneParameters(20)) {
		EXPECT_TRUE(keys.insert(each.key).second) << each.key;
	}
	EXPECT_EQ(sceneParameters(2).size(), 12u + 2 * 12u);
	EXPECT_EQ(keys.count("light8Falloff"), 1u);
	EXPECT_EQ(keys.count("light9Kind"), 0u);
	EXPECT_EQ(keys.count("sceneComposition"), 1u);
	EXPECT_EQ(Space::parameterCount(1) - Space::parameterCount(0), 13);
}

// ---- the composition ------------------------------------------------------------------------------------

TEST(CompositionScene, ACameraAtTheImagePlanesDistanceFramesTheComposition)
{
	CompositionCamera camera;
	camera.toWorld = looking({100, 50, -250}, {100, 50, 0});
	camera.distanceToImagePlane = 250;
	camera.imageWidth = 200;
	camera.imageHeight = 100;
	const SceneCamera made = sceneCamera(camera, {200, 100}, {});
	expectNear(made.cameraToWorld.translationPart(), {0, 0, 2.5f}, "the place");
	EXPECT_FLOAT_EQ(made.focalLength, 60);
	const Float4 corner = made.projection(2) * (made.cameraToWorld.inverse() * Float4{1, 0.5f, 0, 1});
	EXPECT_NEAR(corner.x / corner.w, 1, 1e-5);
	EXPECT_NEAR(corner.y / corner.w, 1, 1e-5);
}

TEST(CompositionScene, ATurnedCameraLooksWhereTheCompositionsDoes)
{
	CompositionCamera camera;
	camera.toWorld = looking({160, 20, -250}, {90, 70, 30});
	camera.distanceToImagePlane = 250;
	camera.imageWidth = 200;
	camera.imageHeight = 100;
	const Float4x4 made = sceneCamera(camera, {200, 100}, {}).cameraToWorld;
	const Float4x4 wanted = SceneCamera::lookAt({0.6f, 0.3f, 2.5f}, {-0.1f, -0.2f, -0.3f}, 0);
	for (int column = 0; column < 4; ++column) {
		expectNear(made.columns[column].xyz(), wanted.columns[column].xyz(), "a column");
	}
}

TEST(CompositionScene, ALightKeepsItsPlaceItsDirectionAndItsCone)
{
	CompositionLight light;
	light.kind = CompositionLightKind::Spot;
	light.toWorld = looking({100, -50, -100}, {100, 50, 0});
	light.color = {1, 0.5, 0.25};
	light.intensity = 1.5;
	light.coneAngle = 80;
	light.coneFeather = 0.25;
	const SceneLight made = sceneLight(light, {100, 50}, 100);
	EXPECT_EQ(made.kind, LightKind::Spot);
	expectNear(made.position, {0, 1, 1}, "the place");
	expectNear(made.direction, normalize(Float3{0, -1, -1}), "the direction");
	EXPECT_EQ(made.intensity, 1.5f);
	EXPECT_FLOAT_EQ(made.coneAngle, 60);
	EXPECT_FLOAT_EQ(made.falloffAngle, 20);
	light.kind = CompositionLightKind::Parallel;
	EXPECT_EQ(sceneLight(light, {100, 50}, 100).kind, LightKind::Directional);
	light.kind = CompositionLightKind::Ambient;
	EXPECT_EQ(sceneLight(light, {100, 50}, 100).kind, LightKind::Ambient);
}

TEST(CompositionScene, FramesBesideATimeAreExactInLongClips)
{
	// Premiere Pro's ticks at 29.97, up to a day.
	constexpr std::int64_t kTicks = 254016000000;
	const Rational rate{30000, 1001};
	const std::int64_t perFrame = kTicks / 30000 * 1001;
	for (const std::int64_t frame : {0, 1, 36300, 108000, 2592000}) {
		const HostTime at(perFrame * frame, kTicks);
		EXPECT_EQ(framesFrom(at, rate, 1), HostTime(perFrame * (frame + 1), kTicks)) << frame;
		EXPECT_EQ(framesFrom(at, rate, -1), HostTime(perFrame * (frame - 1), kTicks)) << frame;
		EXPECT_EQ(framesFrom(at, rate, 0), at) << frame;
	}
	EXPECT_EQ(framesFrom(HostTime(1, 24), {25, 1}, 1), HostTime(49, 600)) << "a scale that holds neither";
	EXPECT_EQ(framesFrom(HostTime(5, 24), {0, 1}, 1), HostTime(5, 24));
	const HostTime rounded = framesFrom(HostTime(7, 4'611'686'018'427'387'847), {30000, 1001}, 1);
	EXPECT_NEAR(rounded.seconds(), 1001.0 / 30000, 1e-9) << "no common scale fits";
}

// ---- the stage --------------------------------------------------------------------------------------------

TEST(SpaceStage, ALayerThatIsLargerThanTheFrameStaysInPlace)
{
	ImageBuffer source = picture({-10, -6, 50, 44});
	ImageDesc desc = source.desc();
	desc.bounds = desc.regionOfDefinition = {0, 0, 40, 30};
	ImageBuffer out(desc);
	SpaceFrame frame;
	Table table;
	ASSERT_TRUE(captureScene(table.source(), 0, 24, frame.scene).ok());
	frame.source.connected = frame.target.connected = true;
	frame.source.cpu = source.view();
	frame.target.cpu = out.view();
	frame.window = desc.bounds;
	const SpaceStage stage;
	ASSERT_TRUE(stage.render(frame).ok());
	for (int y = 0; y < 30; y += 7) {
		for (int x = 0; x < 40; x += 3) {
			const auto* p = reinterpret_cast<const float*>(out.view().pixel(x, y));
			ASSERT_NEAR(p[0], x / 100.0, 1e-4) << x << ", " << y;
			ASSERT_NEAR(p[1], y / 100.0, 1e-4) << x << ", " << y;
		}
	}
	frame.drawsLayer = false;
	ASSERT_TRUE(stage.render(frame).ok());
	EXPECT_EQ(reinterpret_cast<const float*>(out.view().pixel(20, 15))[3], 0);
}

TEST(SpaceStage, AParticlesFailureFailsTheFrame)
{
	const SpaceStage stage;
	EXPECT_EQ(stage.render({}, [](const SceneSnapshot&, std::vector<ParticleSprite>&) { return Error::make(ErrorCode::Failed, "No"); }).code(), ErrorCode::Failed);
}

TEST(SpaceStage, ThreadsShareTheEmitterOfAnIndex)
{
	SpaceStage stage;
	std::vector<ParticleEmitter*> found(8);
	std::vector<std::thread> threads;
	for (std::size_t i = 0; i < found.size(); ++i) {
		threads.emplace_back([&, i] { found[i] = &stage.emitter(i % 2); });
	}
	for (std::thread& each : threads) {
		each.join();
	}
	EXPECT_EQ(std::set<ParticleEmitter*>(found.begin(), found.end()).size(), 2u);
	EXPECT_EQ(found[0], found[6]);
}

// ---- the simulated steps -------------------------------------------------------------------------------------

TEST(SimulationBake, SavesStepsAndTheSignatureAndReadsThemBack)
{
	const StoredFrames frames = storage();
	SimulationBake bake;
	bake.load(frames, nullptr);
	EXPECT_FALSE(bake.loadedFromDocument());
	EXPECT_FALSE(bake.unsaved(frames).has_value());
	bake.store().invalidateIfSignatureChanged("g=9.8");
	bake.store().setTransforms(0, body(0), "g=9.8");
	bake.store().setTransforms(3, body(3), "g=9.8");
	EXPECT_EQ(bake.steps(), (std::vector<long>{0, 3}));
	const std::optional<Bytes> saved = bake.unsaved(frames);
	ASSERT_TRUE(saved.has_value());
	EXPECT_FALSE(bake.unsaved(frames).has_value()) << "nothing new since";

	SimulationBake opened;
	opened.load(frames, &*saved);
	EXPECT_TRUE(opened.loadedFromDocument());
	EXPECT_EQ(opened.store().transformsAt(3, "g=9.8"), body(3));
	EXPECT_FALSE(opened.unsaved(frames).has_value());
	opened.store().invalidateIfSignatureChanged("g=9.8");
	EXPECT_EQ(opened.steps().size(), 2u);
	opened.store().invalidateIfSignatureChanged("g=1.6");
	EXPECT_TRUE(opened.steps().empty());
}

TEST(SimulationBake, AChangeLeavesTheSavedStepsOfADuplicate)
{
	const StoredFrames frames = storage();
	// Enough bodies for a step to go to a file of its own.
	const auto bodies = [](float y) {
		BodyTransforms out;
		for (int i = 0; i < 1000; ++i) {
			out["body " + std::to_string(i)] = Float4x4::translation({0, y, 0});
		}
		return out;
	};
	SimulationBake first;
	first.store().invalidateIfSignatureChanged("g=9.8");
	for (int step = 0; step < 3; ++step) {
		first.store().setTransforms(step, bodies(static_cast<float>(-step)), "g=9.8");
	}
	const Bytes saved = *first.unsaved(frames);
	const auto hasStep = [&](SimulationBake& bake) { return bake.store().transformsAt(2, "g=9.8") == bodies(-2); };
	SimulationBake original;
	SimulationBake duplicate;
	original.load(frames, &saved);
	duplicate.load(frames, &saved);
	ASSERT_TRUE(hasStep(original));
	duplicate.store().invalidateIfSignatureChanged("g=1.6");
	EXPECT_TRUE(hasStep(original));
	duplicate.store().invalidate();
	SimulationBake reopened;
	reopened.load(frames, &saved);
	EXPECT_TRUE(hasStep(reopened)) << "the project names the files";
	EXPECT_TRUE(duplicate.unsaved(frames).has_value()) << "the removal is saved";
}

TEST(SimulationBake, StepsTheHostDidNotTakeAreGivenAgain)
{
	const StoredFrames frames = storage();
	SimulationBake bake;
	bake.store().setTransforms(3, body(3), "g=9.8");
	ASSERT_TRUE(bake.unsaved(frames).has_value());
	bake.notSaved();
	const std::optional<Bytes> again = bake.unsaved(frames);
	ASSERT_TRUE(again.has_value());
	SimulationBake opened;
	opened.load(frames, &*again);
	EXPECT_EQ(opened.store().transformsAt(3, "g=9.8"), body(3));
}

TEST(StoredFrames, RemovesOnlyItsOldFiles)
{
	const StoredFrames frames = storage();
	const auto stored = [&] {
		FrameData data = frames.make();
		data.set(1, Bytes(FrameData::kDefaultSpillThreshold + 1));
		(void)StoredFrames::encode(data);
		return data.spillFileFor(1);
	};
	const std::filesystem::path old = stored();
	const std::filesystem::path recent = stored();
	const std::filesystem::path other = old.parent_path() / "other.txt";
	std::ofstream(other) << "kept";
	for (const std::filesystem::path& each : {old, other}) {
		std::filesystem::last_write_time(each, std::filesystem::file_time_type::clock::now() - std::chrono::hours(48));
	}
	frames.removeOlderThan(std::chrono::hours(24));
	EXPECT_FALSE(std::filesystem::exists(old));
	EXPECT_TRUE(std::filesystem::exists(recent));
	EXPECT_TRUE(std::filesystem::exists(other));
}

TEST(SimulationBake, BytesThatDoNotReadStandForNone)
{
	SimulationBake bake;
	const Bytes broken{1, 2};
	bake.load(storage(), &broken);
	EXPECT_FALSE(bake.loadedFromDocument());
	EXPECT_TRUE(bake.steps().empty());
}

TEST(SimulationBake, SavesWhileRenderThreadsAddSteps)
{
	const StoredFrames frames = storage();
	SimulationBake bake;
	std::vector<std::thread> renders;
	for (int t = 0; t < 3; ++t) {
		renders.emplace_back([&bake, t] {
			for (long step = 0; step < 40; ++step) {
				bake.store().setTransforms(step * 3 + t, body(static_cast<float>(step)), "");
			}
		});
	}
	std::optional<Bytes> last;
	const auto save = [&] {
		if (std::optional<Bytes> bytes = bake.unsaved(frames)) {
			last = std::move(bytes);
		}
	};
	for (int i = 0; i < 20; ++i) {
		save();
	}
	for (std::thread& each : renders) {
		each.join();
	}
	save();
	ASSERT_TRUE(last.has_value());
	SimulationBake opened;
	opened.load(frames, &*last);
	EXPECT_EQ(opened.steps().size(), 120u);
}
