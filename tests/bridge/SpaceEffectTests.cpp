// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// 3D effects in the mini host. Every test runs on the native feature and on both adapters.
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"
#include "ae/bridge/Flags.hpp"

#include <aegrip/adapters/fxgrip/SpaceEffect.hpp>
#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/adapters/ofxgrip/PhysicsBake.hpp>
#include <aegrip/adapters/ofxgrip/Registration.hpp>
#include <aegrip/adapters/ofxgrip/SpaceImageEffect.hpp>
#include <aegrip/ae/bridge/EntryPoint.hpp>
#include <aegrip/ae/features/Space.hpp>
#include <aegrip/ae/host/SystemServices.hpp>

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>

namespace {

using namespace minihost;
using aegrip::Error;
using aegrip::Float4x4;
using aegrip::LayerRequest;
using aegrip::ParticleSetup;
using aegrip::ParticleSprite;
using aegrip::SceneEngine;
using aegrip::SceneEngineMaker;
using aegrip::SceneSnapshot;

constexpr int kWidth = 64;
constexpr int kHeight = 36;
constexpr aegrip::ParameterId kFirstId = 100;

enum class Model { Native, FxGrip, OfxGrip };

/*! What the effect of a test does. */
struct Script {
	SceneEngineMaker engine;
	bool draws{true};
	bool gpu{false};
	/*! Gives particles other colors than their neighbors, which tells which of two is on top. */
	bool manyColors{false};
	/*! Names the simulation of every frame. */
	std::string simulation;
};
Script script;
std::mutex seenMutex;
SceneSnapshot seen;

/*! A fountain in front of the layer. */
Error fountain(aegrip::ParticleEmitter& emitter, const SceneSnapshot& scene, double seconds, std::vector<ParticleSprite>& out)
{
	{
		const std::lock_guard lock(seenMutex);
		seen = scene;
	}
	if (script.draws) {
		ParticleSetup setup;
		setup.configuration.birthRate = 40;
		setup.configuration.lifeSpan = 3;
		setup.configuration.velocity = 0.3f;
		setup.configuration.spreadingAngle = 1.2f;
		setup.configuration.size = 0.08f;
		setup.configuration.color = {1, 0.2f, 0.1f, 1};
		setup.configuration.seed = 3;
		emitter.appendSpritesAt(setup, seconds, Float4x4::translation({0, -0.3f, 0.3f}), out);
		for (std::size_t i = 0; script.manyColors && i < out.size(); ++i) {
			out[i].color.x = i % 2 == 0 ? 1.0f : 0.0f;
			out[i].color.z = i % 3 == 0 ? 1.0f : 0.0f;
		}
	}
	return Error::none();
}

// ---- the three effects ------------------------------------------------------------------------------------

class NativeSpace final : public aegrip::Effect {
public:
	void setup(aegrip::EffectDescriptor& descriptor) override
	{
		descriptor.name = "Space";
		descriptor.matchName = "org.belisoful.aegrip.space";
		descriptor.category = "Tests";
		descriptor.depth = aegrip::DeepestDepth::Float;
		descriptor.rendersOnGpu = script.gpu;
		const aegrip::PhysicsBake& bakes = descriptor.add<aegrip::PhysicsBake>(std::make_shared<aegrip::SystemPaths>("org.belisoful.aegrip.tests"));
		space_ = &descriptor.add<aegrip::Space>(aegrip::SpaceOptions{.firstId = kFirstId, .lightCount = 1, .engine = script.engine, .bakes = &bakes, .simulation = [](const aegrip::RenderSnapshot&) { return script.simulation; }});
	}
	void declareParams(aegrip::ParamDeclarations& params) override { space_->declare(params); }
	Error preRender(aegrip::PreRender& pre) const override { return space_->request(pre, kSource); }
	Error render(const aegrip::RenderFrame& frame) const override
	{
		return space_->render(frame, kSource, [&](const SceneSnapshot& scene, std::vector<ParticleSprite>& out) { return fountain(space_->stage(frame)->emitter(), scene, frame.info().time.seconds(), out); });
	}

private:
	static constexpr LayerRequest kSource{1};
	aegrip::Space* space_{nullptr};
};

class FxSpace final : public aegrip::fxgrip::SpaceEffect {
public:
	std::string simulationSignature(const aegrip::fxgrip::RenderSnapshot&) const override { return script.simulation; }
	Error buildParticles(const aegrip::fxgrip::RenderContext& context, const SceneSnapshot& scene, std::vector<ParticleSprite>& out) override { return fountain(emitter(), scene, renderSeconds(context), out); }
};

class OfxSpace final : public aegrip::ofxgrip::SpaceImageEffect {
protected:
	void configure(aegrip::ofxgrip::EffectDescriptor& effect) override
	{
		effect.label = "Space";
		effect.metalRender = effect.metalRender && script.gpu;
		effect.cudaRender = false;
	}
	void declare(aegrip::ofxgrip::ContextDescriptor& context) override { context.add<aegrip::ofxgrip::PhysicsBake>(); }
	Error particles(const aegrip::ofxgrip::RenderFrame& frame, const SceneSnapshot& scene, std::vector<ParticleSprite>& out) override { return fountain(stage().emitter(), scene, seconds(frame.snapshot), out); }
	std::string simulationSignature(const aegrip::ofxgrip::RenderSnapshot&) const override { return script.simulation; }
	std::unique_ptr<SceneEngine> makeEngine() const override { return script.engine ? script.engine() : nullptr; }
	bool hasEngine() const override { return static_cast<bool>(script.engine); }
};

std::unique_ptr<aegrip::Effect> makeNative()
{
	return std::make_unique<NativeSpace>();
}

std::unique_ptr<aegrip::Effect> makeFx()
{
	aegrip::fxgrip::EffectManifest manifest;
	manifest.identity.pluginId = "org.belisoful.aegrip.space";
	manifest.identity.name = "Space";
	manifest.identity.uuid = "A3B57C0E-6B0B-4A86-9E68-8B1B1B6C2F11";
	manifest.properties["physicsBake"] = aegrip::Value(true);
	manifest.capabilities.metalRender = script.gpu;
	auto factory = std::make_unique<aegrip::fxgrip::SpaceEffectFactoryFor<FxSpace>>(std::move(manifest), kFirstId, 1u);
	factory->setSceneEngineMaker(script.engine);
	return std::make_unique<aegrip::fxgrip::ManifestEffect>(std::move(factory));
}

std::unique_ptr<aegrip::Effect> makeOfx()
{
	return std::make_unique<aegrip::ofxgrip::ImageEffectPlugin>(aegrip::ofxgrip::EffectRegistration{.identifier = "org.belisoful.aegrip.space"}, aegrip::ofxgrip::makerOf<OfxSpace>());
}

/*! Keeps a step of a simulation for each frame it draws, and draws nothing. */
class Falling final : public SceneEngine {
public:
	std::string name() const override { return "falling"; }
	bool installSimulationStore(aegrip::SimulationStore& store) override
	{
		store_ = &store;
		return true;
	}
	Error render(const aegrip::SceneRenderRequest& request) override
	{
		const auto step = std::lround(request.time * 24);
		store_->invalidateIfSignatureChanged(request.simulation);
		if (store_->transformsAt(step, request.simulation)) {
			++replayed;
		} else {
			++simulated;
			store_->setTransforms(step, {{"box", Float4x4::translation({0, static_cast<float>(-step), 0})}}, request.simulation);
		}
		request.destination.clear();
		return Error::none();
	}
	static inline std::atomic<int> replayed{0};
	static inline std::atomic<int> simulated{0};

private:
	aegrip::SimulationStore* store_{nullptr};
};

// ---- the frames ---------------------------------------------------------------------------------------------

PixelF color(double x, double y, double)
{
	return {static_cast<float>(x / kWidth), static_cast<float>(y / kHeight), 0.5f, 1.0f};
}

float difference(const PixelF& a, const PixelF& b)
{
	return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
}

int differing(const Rendered& a, const Rendered& b, float tolerance)
{
	int count = 0;
	for (int y = b.result.top; y < b.result.bottom; ++y) {
		for (int x = b.result.left; x < b.result.right; ++x) {
			count += difference(a.at(x, y), b.at(x, y)) > tolerance ? 1 : 0;
		}
	}
	return count;
}

/*! The pixels that do not show the layer moved by some pixels, inside a border. */
int unlike(const Rendered& frame, int dx, int dy, float tolerance = 2e-3f)
{
	int count = 0;
	for (int y = 8; y < kHeight - 8; ++y) {
		for (int x = 10; x < kWidth - 10; ++x) {
			count += difference(frame.at(x, y), color(x + dx + 0.5, y + dy + 0.5, 0)) > tolerance ? 1 : 0;
		}
	}
	return count;
}

RenderSettings at(int frame)
{
	RenderSettings settings;
	settings.time = 1001 * frame;
	return settings;
}

/*! A camera of the composition that frames it, moved by some of its pixels. */
CompositionLayer camera(double dx, double dy)
{
	return {AEGP_ObjectType_CAMERA, AEGP_LightType_NONE, [dx, dy](double) {
		        A_Matrix4 matrix{};
		        matrix.mat[0][0] = matrix.mat[1][1] = matrix.mat[2][2] = matrix.mat[3][3] = 1;
		        matrix.mat[3][0] = kWidth / 2.0 + dx;
		        matrix.mat[3][1] = kHeight / 2.0 + dy;
		        matrix.mat[3][2] = -100;
		        return matrix;
	        }};
}

class SpaceEffects : public ::testing::TestWithParam<Model> {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		script = {};
		Falling::replayed = Falling::simulated = 0;
	}
	void TearDown() override
	{
		plugin.reset();
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
		script = {};
	}
	PF_Err load(Options options = {})
	{
		plugin.reset();
		const auto make = GetParam() == Model::Native ? &makeNative : GetParam() == Model::FxGrip ? &makeFx : &makeOfx;
		module_ = std::make_unique<aegrip::EffectModule>(make);
		plugin = std::make_unique<Plugin>(
			[module = module_.get()](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) { return module->handle(command, in, out, params, world, extra); },
			std::move(options));
		return plugin->setUp();
	}
	/*! The first parameter with a label. The camera comes before the light. */
	int named(const std::string& label) const
	{
		for (std::size_t i = 1; i < plugin->params.size(); ++i) {
			if (label == plugin->params[i].PF_DEF_NAME) {
				return static_cast<int>(i);
			}
		}
		ADD_FAILURE() << "no parameter " << label;
		return 0;
	}
	void slide(AppliedEffect& effect, const std::string& label, double value) { effect.state.values.at(static_cast<std::size_t>(named(label))).u.fs_d.value = value; }
	static Picture layer() { return {kWidth, kHeight, &color}; }

	std::unique_ptr<Plugin> plugin;

private:
	std::unique_ptr<aegrip::EffectModule> module_;
	std::size_t handles_{0};
};

INSTANTIATE_TEST_SUITE_P(Models, SpaceEffects, ::testing::Values(Model::Native, Model::FxGrip, Model::OfxGrip), [](const auto& info) { return info.param == Model::Native ? "Native" : info.param == Model::FxGrip ? "FxGrip" : "OfxGrip"; });

}  // namespace

TEST_P(SpaceEffects, TheFirstCameraShowsTheLayerAndTheOutputStaysOnIt)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.preRenderError, PF_Err_NONE) << effect.message << frame.message;
	EXPECT_EQ(frame.largest, (PixelRect{0, 0, kWidth, kHeight}));
	EXPECT_EQ(unlike(frame, 0, 0, 1e-3f), 0);
}

TEST_P(SpaceEffects, ParticlesDrawTheSameInAnyFrameOrder)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const Rendered empty = effect.render();
	const Rendered first = effect.render(at(48));
	ASSERT_EQ(first.error, PF_Err_NONE) << first.message;
	EXPECT_GT(differing(first, empty, 0.05f), 20) << "the fountain draws over the layer";
	ASSERT_EQ(effect.render(at(72)).error, PF_Err_NONE);
	ASSERT_EQ(effect.render(at(12)).error, PF_Err_NONE);
	EXPECT_EQ(differing(first, effect.render(at(48)), 0), 0);
}

TEST_P(SpaceEffects, APartShowsTheSceneOfTheWholeFrame)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	slide(effect, "Position X", 0.6);
	slide(effect, "Position Y", 0.3);
	slide(effect, "Position Z", 1.5);
	const Rendered whole = effect.render(at(48));
	ASSERT_EQ(whole.error, PF_Err_NONE) << whole.message;
	EXPECT_GT(unlike(whole, 0, 0, 0.05f), 100) << "the camera moved";
	RenderSettings settings = at(48);
	settings.requested = PixelRect{16, 10, 32, 26};
	const Rendered part = effect.render(settings);
	ASSERT_EQ(part.error, PF_Err_NONE) << part.message;
	EXPECT_EQ(part.result, (PixelRect{16, 10, 32, 26}));
	EXPECT_EQ(differing(whole, part, 1e-5f), 0);
	EXPECT_TRUE(std::any_of(part.checkouts.begin(), part.checkouts.end(), [](const Checkout& each) { return each.index == 0 && each.asked == PixelRect{0, 0, kWidth, kHeight}; })) << "a camera can show any part of the layer";
}

TEST_P(SpaceEffects, HalfResolutionShowsTheSameScene)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	effect.state.composition.camera = camera(8, 6);
	effect.state.composition.imageWidth = kWidth;
	effect.state.composition.imageHeight = kHeight;
	const Rendered full = effect.render(at(48));
	RenderSettings settings = at(48);
	settings.downsampleX = settings.downsampleY = 2;
	const Rendered half = effect.render(settings);
	ASSERT_EQ(half.error, PF_Err_NONE) << half.message;
	ASSERT_EQ(half.result, (PixelRect{0, 0, kWidth / 2, kHeight / 2}));
	double sum = 0;
	for (int y = 0; y < kHeight / 2; ++y) {
		for (int x = 0; x < kWidth / 2; ++x) {
			const auto mean = [&](float PixelF::*channel) { return (full.at(2 * x, 2 * y).*channel + full.at(2 * x + 1, 2 * y).*channel + full.at(2 * x, 2 * y + 1).*channel + full.at(2 * x + 1, 2 * y + 1).*channel) / 4; };
			sum += difference(half.at(x, y), {mean(&PixelF::r), mean(&PixelF::g), mean(&PixelF::b), mean(&PixelF::a)});
		}
	}
	EXPECT_LT(sum / (kWidth * kHeight / 4), 0.04);
}

TEST_P(SpaceEffects, TheCompositionsCameraTakesThePlaceOfTheEffects)
{
	script.draws = false;
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_TRUE(has(plugin->flags2, PF_OutFlag2_I_USE_3D_CAMERA));
	AppliedEffect effect(*plugin, layer());
	slide(effect, "Position X", 0.6);
	const Rendered own = effect.render();
	EXPECT_GT(unlike(own, 0, 0), 100);
	Composition& composition = effect.state.composition;
	composition.imageWidth = kWidth;
	composition.imageHeight = kHeight;
	composition.camera = camera(0, 0);
	const Rendered framed = effect.render();
	ASSERT_EQ(framed.error, PF_Err_NONE) << framed.message;
	EXPECT_EQ(unlike(framed, 0, 0), 0);
	EXPECT_NE(framed.dependencies, own.dependencies) << "the camera is part of the cache key";
	composition.camera = camera(8, 6);
	EXPECT_EQ(unlike(effect.render(), 8, 6), 0) << "a camera that moves right and down shows what is there";
	effect.state.values.at(static_cast<std::size_t>(named("Composition Camera and Lights"))).u.bd.value = 0;
	EXPECT_EQ(differing(effect.render(), own, 0), 0) << "the user turned it off";
}

TEST_P(SpaceEffects, TheCompositionsLightsTakeThePlaceOfTheEffects)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	effect.state.values.at(static_cast<std::size_t>(named("Kind"))).u.pd.value = 4;
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	ASSERT_EQ(seen.lights.size(), 1u);
	EXPECT_EQ(seen.lights[0].kind, aegrip::LightKind::Point);
	effect.state.composition.layers = {CompositionLayer{AEGP_ObjectType_LIGHT, AEGP_LightType_PARALLEL, camera(0, 0).toWorld}, CompositionLayer{AEGP_ObjectType_LIGHT, AEGP_LightType_AMBIENT, {}}};
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	ASSERT_EQ(seen.lights.size(), 2u);
	EXPECT_EQ(seen.lights[0].kind, aegrip::LightKind::Directional);
	EXPECT_NEAR(seen.lights[0].direction.z, -1, 1e-6);
	EXPECT_EQ(seen.lights[1].kind, aegrip::LightKind::Ambient);
}

TEST_P(SpaceEffects, ACompositionThatDoesNotReadLeavesTheEffectsOwnScene)
{
	Options options;
	options.missingSuites = {kAEGPLightSuite};
	ASSERT_EQ(load(std::move(options)), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	effect.state.composition.camera = camera(8, 6);
	effect.state.composition.layers = {CompositionLayer{AEGP_ObjectType_LIGHT, AEGP_LightType_AMBIENT, {}}};
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(unlike(frame, 0, 0), 0);
}

TEST_P(SpaceEffects, TheRollTurnsTheCameraClockwiseAsAdobeDoes)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	effect.state.values.at(static_cast<std::size_t>(named("Roll"))).u.ad.value = 90 * 65536;
	ASSERT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_NEAR(seen.camera.cameraToWorld.columns[1].x, 1, 1e-5) << "the top of the camera points right";
}

TEST_P(SpaceEffects, ALightShowsTheControlsItsKindUses)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	const auto shown = [&](const char* label) { return effect.hidden.count(named(label)) == 0; };
	const auto choose = [&](int row) {
		ASSERT_EQ(effect.change(named("Kind"), [row](PF_ParamDef& value) { value.u.pd.value = row; }), PF_Err_NONE);
		ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	};
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_FALSE(shown("Intensity"));
	choose(2);
	EXPECT_TRUE(shown("Intensity"));
	EXPECT_FALSE(shown("Cone Angle"));
	choose(5);
	EXPECT_TRUE(shown("Cone Angle"));
}

TEST_P(SpaceEffects, AGpuFrameMatchesTheCpus)
{
	script.gpu = true;
	script.manyColors = true;
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_EQ(has(plugin->flags2, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32), aegrip::bridge::kHasGpuBackend);
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No GPU device";
	}
	AppliedEffect effect(*plugin, layer());
	effect.state.composition.camera = camera(8, 6);
	effect.state.composition.imageWidth = kWidth;
	effect.state.composition.imageHeight = kHeight;
	RenderSettings settings = at(48);
	settings.requested = PixelRect{4, 3, 60, 33};
	settings.margin = 3;
	const Rendered cpu = effect.render(settings);
	settings.gpu = true;
	const Rendered gpu = effect.render(settings);
	ASSERT_EQ(gpu.error, PF_Err_NONE) << gpu.message;
	EXPECT_TRUE(gpu.gpu);
	EXPECT_LE(differing(cpu, gpu, 1e-3f), kWidth * kHeight / 100);
	plugin->tearDownGpu();
}

TEST_P(SpaceEffects, AnEngineOfItsOwnDrawsTheKernelsPictureOnTheCpu)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	Rendered start;
	Rendered later;
	{
		AppliedEffect effect(*plugin, layer());
		start = effect.render();
		later = effect.render(at(48));
	}
	if (aegrip::makeSceneKitEngine() == nullptr) {
		GTEST_SKIP() << "No SceneKit";
	}
	script.engine = [] { return aegrip::makeSceneKitEngine(); };
	script.gpu = true;
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	EXPECT_FALSE(has(plugin->flags2, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32));
	AppliedEffect effect(*plugin, layer());
	const Rendered first = effect.render();
	ASSERT_EQ(first.error, PF_Err_NONE) << first.message;
	EXPECT_EQ(differing(first, start, 2e-3f), 0);
	// The sprites are about 3 px across, so the edges of the two rasterizers differ.
	const Rendered second = effect.render(at(48));
	EXPECT_LE(differing(second, later, 0.5f), kWidth * kHeight / 200);
	EXPECT_LE(differing(second, later, 0.25f), kWidth * kHeight / 25);
}

TEST_P(SpaceEffects, TheStepsOfASimulationReachTheProjectWithTheNextChange)
{
	script.engine = [] { return std::make_unique<Falling>(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	Project saved;
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.render(at(5)).error, PF_Err_NONE);
		ASSERT_EQ(effect.render(at(6)).error, PF_Err_NONE);
		EXPECT_EQ(Falling::simulated, 2);
		ASSERT_EQ(effect.change(named("Kind"), [](PF_ParamDef& value) { value.u.pd.value = 2; }), PF_Err_NONE);
		saved = effect.project();
		AppliedEffect opened(*plugin, layer(), saved);
		// The render of another effect reads the project, not the first effect's memory.
		ASSERT_EQ(opened.render(at(5)).error, PF_Err_NONE);
		EXPECT_EQ(Falling::simulated, 2);
		EXPECT_EQ(Falling::replayed, 1);
	}
	ASSERT_EQ(load(), PF_Err_NONE) << "a later session";
	AppliedEffect later(*plugin, layer(), saved);
	ASSERT_EQ(later.render(at(6)).error, PF_Err_NONE);
	EXPECT_EQ(Falling::simulated, 2);
	EXPECT_EQ(Falling::replayed, 2);
	ASSERT_EQ(later.render(at(7)).error, PF_Err_NONE);
	EXPECT_EQ(Falling::simulated, 3);
}

TEST_P(SpaceEffects, ANewSimulationSignatureSimulatesAgain)
{
	script.engine = [] { return std::make_unique<Falling>(); };
	script.simulation = "gravity 9.8";
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.render(at(5)).error, PF_Err_NONE);
	ASSERT_EQ(effect.render(at(5)).error, PF_Err_NONE);
	EXPECT_EQ(Falling::simulated, 1);
	EXPECT_EQ(Falling::replayed, 1);
	script.simulation = "gravity 1.6";
	ASSERT_EQ(effect.render(at(5)).error, PF_Err_NONE);
	EXPECT_EQ(Falling::simulated, 2);
}

TEST_P(SpaceEffects, TheCamerasBesideAFrameAreOneFrameAway)
{
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, layer());
	// A tenth of a unit per frame.
	effect.state.animated[named("Position X")] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = seconds * 24000 / 1001 / 10; };
	for (const int frame : {0, 1, 31, 63, 127}) {
		ASSERT_EQ(effect.render(at(frame)).error, PF_Err_NONE);
		ASSERT_TRUE(seen.previousCamera && seen.nextCamera) << frame;
		const float now = seen.camera.cameraToWorld.columns[3].x;
		EXPECT_NEAR(seen.nextCamera->columns[3].x - now, 0.1, 1e-3) << frame;
		EXPECT_NEAR(now - seen.previousCamera->columns[3].x, 0.1, 1e-3) << frame;
	}
}
