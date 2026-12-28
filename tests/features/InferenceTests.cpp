// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Frames through a model and what is kept of them, and the life of a generated clip.
#include "../TestEnvironment.hpp"
#include "Panel.hpp"

#include <aegrip/ae/features/Inference.hpp>
#include <aegrip/ae/host/SystemServices.hpp>

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <future>

using namespace sample;

namespace {

ImageBuffer picture(const RectI& bounds, float value)
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = bounds;
	desc.depth = BitDepth::Float;
	desc.components = Components::RGBA;
	ImageBuffer buffer(desc);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			reinterpret_cast<float*>(buffer.view().pixel(x, y))[0] = value + static_cast<float>(x);
		}
	}
	return buffer;
}

float red(const ImageBuffer& buffer, int x, int y)
{
	return reinterpret_cast<const float*>(buffer.view().pixel(x, y))[0];
}

/*! Copies its image, counts its runs, and waits at a gate. */
class Model final : public InferenceBackend {
public:
	bool isReady() const noexcept override { return ready; }
	std::string identifier() const override { return "model"; }
	Error run(const InferenceRequest& request, InferenceResult& result) override
	{
		++runs;
		if (gate.valid()) {
			gate.wait();
		}
		if (failure) {
			return failure;
		}
		if (!clip.empty()) {
			result.outputs["video"] = InferenceItem(Value(clip));
			return Error::none();
		}
		if (const auto image = request.inputs.find("image"); image != request.inputs.end()) {
			result.outputs["image"] = image->second;
		}
		return Error::none();
	}
	std::atomic<bool> ready{true};
	std::atomic<int> runs{0};
	Error failure;
	std::string clip;
	std::shared_future<void> gate;
};

class Paths final : public PathService {
public:
	std::filesystem::path cacheDirectory() override { return ::testing::TempDir() + "aegrip-inference-" + aegrip::testing::currentTestTag(); }
	std::filesystem::path userSupportDirectory() override { return cacheDirectory(); }
	std::filesystem::path logDirectory() override { return cacheDirectory(); }
};

class InferenceFrames : public ::testing::Test {
protected:
	Error render(Time time, float value, RectI window = {0, 0, 8, 4})
	{
		output = picture(window, -100);
		const ImageBuffer source = picture({0, 0, 8, 4}, value);
		InferencePass::Run run{model, "signature", source.view(), {}, "image", InferencePass::copying(source.view(), "image")};
		return pass.render({time, output.view(), {0, 0, 8, 4}, window, [this] { return stops.load(); }}, std::move(run), systemLog(), paths);
	}
	std::shared_ptr<Model> model{std::make_shared<Model>()};
	std::atomic<bool> stops{false};
	Paths paths;
	ImageBuffer output{picture({0, 0, 1, 1}, 0)};
	InferencePass pass;
};

/*! The keyed data of an effect. */
class Store final : public PersistenceService {
public:
	Error store(std::string_view key, const Bytes& data) override
	{
		if (during) {
			std::exchange(during, {})();
		}
		entries.insert_or_assign(std::string(key), data);
		return Error::none();
	}
	Error load(std::string_view key, Bytes& out) override
	{
		const auto found = entries.find(std::string(key));
		if (found == entries.end()) {
			return Error::make(ErrorCode::NotFound, "None");
		}
		out = found->second;
		return Error::none();
	}
	Error remove(std::string_view key) override
	{
		entries.erase(std::string(key));
		return Error::none();
	}
	std::vector<std::string> keys() override { return {}; }
	Error commit() override { return Error::none(); }
	std::map<std::string, Bytes> entries;
	std::function<void()> during;
};

InferenceRequest nothing()
{
	return {};
}

void waitFor(const InferenceClip& clip)
{
	while (clip.state() == InferenceClipState::Generating) {
		std::this_thread::yield();
	}
}

/*! An effect with a clip. */
class Maker final : public Effect {
public:
	ButtonParam go;
	GeneratedClips* clips{nullptr};
	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Maker";
		descriptor.matchName = "com.example.maker";
		descriptor.category = "Samples";
		clips = &descriptor.add<GeneratedClips>();
	}
	void declareParams(ParamDeclarations& params) override { go = params.button(1, "Go"); }
};

}  // namespace

TEST_F(InferenceFrames, AnOutputServesTheFrameUntilItsSourceChanges)
{
	ASSERT_TRUE(render(1, 10).ok());
	EXPECT_EQ(red(output, 3, 2), 13);
	ASSERT_TRUE(render(1, 10).ok());
	EXPECT_EQ(model->runs, 1);
	ASSERT_TRUE(render(1, 20).ok());
	EXPECT_EQ(red(output, 3, 2), 23);
	EXPECT_EQ(model->runs, 2);
	pass.setCacheEnabled(false);
	ASSERT_TRUE(render(1, 20).ok());
	EXPECT_EQ(model->runs, 3);
}

TEST_F(InferenceFrames, APartOfAFrameComesFromTheWholeOutput)
{
	ASSERT_TRUE(render(1, 10, {5, 1, 8, 3}).ok());
	EXPECT_EQ(red(output, 5, 1), 15);
	EXPECT_EQ(red(output, 7, 2), 17);
	ASSERT_TRUE(render(1, 10, {0, 0, 2, 2}).ok());
	EXPECT_EQ(red(output, 1, 1), 11);
	EXPECT_EQ(model->runs, 1) << "both parts are of one output";
}

TEST_F(InferenceFrames, TheDiskKeepsAnOutputForTheNextProcess)
{
	std::filesystem::remove_all(paths.cacheDirectory());
	pass.setDiskCacheLimit(1 << 20);
	EXPECT_EQ(pass.diskCache(), nullptr);
	ASSERT_TRUE(render(1, 10).ok());
	ASSERT_NE(pass.diskCache(), nullptr);
	pass.cache().clear();
	ASSERT_TRUE(render(1, 10).ok());
	EXPECT_EQ(red(output, 3, 2), 13);
	EXPECT_EQ(model->runs, 1);
	pass.cache().clear();
	pass.setDiskCacheLimit(0);
	ASSERT_TRUE(render(1, 10).ok());
	EXPECT_EQ(model->runs, 2);
}

TEST_F(InferenceFrames, TheDiskKeepsFramesWithoutASourceApart)
{
	std::filesystem::remove_all(paths.cacheDirectory());
	pass.setDiskCacheLimit(1 << 20);
	const auto generate = [&](Time time) {
		output = picture({0, 0, 8, 4}, -100);
		InferencePass::Run run{model, "signature", {}, {}, "image", [time](InferenceRequest& request) {
			request.inputs["image"] = InferenceItem(InferenceImage(std::make_shared<ImageBuffer>(picture({0, 0, 8, 4}, static_cast<float>(time)))));
			return Error::none();
		}};
		return pass.render({time, output.view(), {0, 0, 8, 4}, {0, 0, 8, 4}, {}}, std::move(run), systemLog(), paths);
	};
	ASSERT_TRUE(generate(5).ok());
	ASSERT_TRUE(generate(6).ok());
	EXPECT_EQ(red(output, 0, 0), 6);
	pass.cache().clear();
	ASSERT_TRUE(generate(5).ok());
	EXPECT_EQ(red(output, 0, 0), 5);
	EXPECT_EQ(model->runs, 2) << "the disk has both";
}

TEST(InferencePass, ASignatureTellsEveryTwoValuesApart)
{
	const Model model;
	const auto of = [&](Value value) { return InferencePass::signature(model, {1, 1}, {{"seed", std::move(value)}}); };
	const auto inputsOf = [](Value value) { return InferencePass::inputsSignature({{"seed", InferenceItem(std::move(value))}}); };
	const std::vector<std::pair<Value, Value>> pairs{{Value(1234561.0), Value(1234562.0)}, {Value(0.1), Value(0.1000000001)}, {Value(Bytes{1, 2, 3}), Value(Bytes{9, 2, 3})}, {Value(1), Value(1.0)}};
	for (const auto& [a, b] : pairs) {
		EXPECT_NE(of(a), of(b)) << a.toString();
		EXPECT_NE(inputsOf(a), inputsOf(b)) << a.toString();
		EXPECT_EQ(of(a), of(a));
	}
	EXPECT_NE(InferencePass::signature(model, {1.0 / 3, 1}, {}), InferencePass::signature(model, {0.3333333, 1}, {}));
}

TEST_F(InferenceFrames, AStoppedRenderLeavesItsRunToTheCache)
{
	std::promise<void> open;
	model->gate = open.get_future().share();
	stops = true;
	EXPECT_EQ(render(1, 10).code(), ErrorCode::Cancelled);
	open.set_value();
	while (pass.cache().frameCount() == 0) {
		std::this_thread::yield();
	}
	stops = false;
	ASSERT_TRUE(render(1, 10).ok());
	EXPECT_EQ(model->runs, 1);
}

TEST_F(InferenceFrames, AFailureKeepsNothing)
{
	model->failure = Error::make(ErrorCode::Failed, "No memory");
	EXPECT_EQ(render(1, 10).code(), ErrorCode::Failed);
	EXPECT_EQ(pass.cache().frameCount(), 0u);
	model->failure = {};
	model->clip = "no image";
	EXPECT_EQ(render(1, 10).code(), ErrorCode::Render);
	pass.setBackend(nullptr);
	EXPECT_EQ(pass.backend()->identifier(), "passthrough");
}

TEST(InferenceClip, AnOutputNamesAPathOrAFileUrl)
{
	EXPECT_EQ(clipPathFromOutput(Value(std::string("/tmp/a b.mov"))), "/tmp/a b.mov");
	EXPECT_EQ(clipPathFromOutput(Value(std::string("file:///tmp/a%20b.mov"))), "/tmp/a b.mov");
	EXPECT_EQ(clipPathFromOutput(Value(std::string("file:///C:/a.mov"))), "C:/a.mov");
	EXPECT_TRUE(clipPathFromOutput(Value(std::string("https://example.com/a.mov"))).empty());
	EXPECT_TRUE(clipPathFromOutput(Value(1.0)).empty());
	const std::filesystem::path wide(u8"/tmp/caf\u00e9.mov");
	EXPECT_EQ(InferenceClip::decoded(InferenceClip::encoded(wide)), wide);
	const Bytes damaged{'a', 0xFF, 'b'};
	EXPECT_FALSE(std::filesystem::exists(InferenceClip::decoded(damaged))) << "a damaged project loses only its clip";
	EXPECT_TRUE(InferenceClip::decoded({}).empty());
}

TEST(InferenceClip, AFinishedRunWaitsForASaveAndThenFollowsTheData)
{
	const auto model = std::make_shared<Model>();
	model->clip = "/tmp/one.mov";
	std::vector<InferenceClipState> moves;
	std::mutex guard;
	InferenceClip clip([&](InferenceClipState state) {
		const std::lock_guard lock(guard);
		moves.push_back(state);
	});
	Store store;
	EXPECT_FALSE(clip.unsaved());
	clip.begin(model, &nothing, "video");
	waitFor(clip);
	EXPECT_EQ(clip.pathOver("/tmp/old.mov"), "/tmp/one.mov");
	EXPECT_EQ(clip.progress(), 1);
	ASSERT_TRUE(clip.save(store).ok());
	EXPECT_EQ(InferenceClip::storedIn(store), "/tmp/one.mov");
	EXPECT_EQ(clip.pathOver("/tmp/old.mov"), "/tmp/old.mov") << "an undo brought it back";
	clip.follow("/tmp/old.mov");
	EXPECT_EQ(clip.path(), "/tmp/old.mov");
	clip.follow({});
	EXPECT_EQ(clip.state(), InferenceClipState::Idle);
	clip.reset();
	clip.follow("/tmp/one.mov");
	EXPECT_TRUE(clip.path().empty()) << "the reset is newer than the data";
	ASSERT_TRUE(clip.save(store).ok());
	EXPECT_TRUE(store.entries.empty());
	const std::lock_guard lock(guard);
	EXPECT_EQ(moves, (std::vector<InferenceClipState>{InferenceClipState::Generating, InferenceClipState::Ready, InferenceClipState::Idle}));
}

TEST(InferenceClip, AMoveDuringASaveIsSavedToo)
{
	const auto model = std::make_shared<Model>();
	model->clip = "/tmp/one.mov";
	InferenceClip clip;
	Store store;
	clip.begin(model, &nothing, "video");
	waitFor(clip);
	store.during = [&] { clip.reset(); };
	ASSERT_TRUE(clip.save(store).ok());
	EXPECT_TRUE(store.entries.empty());
}

TEST(InferenceClip, ACancelledRunAndAFailedOneLeaveNoClip)
{
	const auto model = std::make_shared<Model>();
	model->clip = "/tmp/one.mov";
	std::promise<void> open;
	model->gate = open.get_future().share();
	InferenceClip clip;
	clip.begin(model, &nothing, "video");
	clip.begin(model, &nothing, "video");
	clip.cancel();
	EXPECT_EQ(clip.state(), InferenceClipState::Idle);
	open.set_value();
	model->clip = "https://example.com/a.mov";
	clip.begin(model, &nothing, "video");
	waitFor(clip);
	EXPECT_EQ(clip.state(), InferenceClipState::Failed);
	EXPECT_EQ(clip.error().code(), ErrorCode::Render);
	EXPECT_EQ(model->runs, 2) << "one run at a time";
	model->ready = false;
	bool asked = false;
	clip.begin(model, [&] { asked = true; return InferenceRequest{}; }, "video");
	EXPECT_EQ(clip.error().code(), ErrorCode::MissingHostFeature);
	EXPECT_FALSE(asked);
}

TEST(GeneratedClips, TheUsersNextChangeSavesTheClip)
{
	auto owned = std::make_unique<Maker>();
	const Maker& effect = *owned;
	std::vector<Error> problems;
	const auto declaration = EffectDeclaration::make(std::move(owned), problems);
	ASSERT_NE(declaration, nullptr);
	TableHost host(afterEffects());
	Instance instance = Instance::create(nullptr);
	ASSERT_TRUE(declaration->sequenceCreated(instance).ok());
	ParamChange change(1, instance, declaration->params(), host);
	const auto stored = [&] {
		const InstanceState state = change.value(kInstanceState);
		const Bytes* bytes = state.find(InferenceClip::kStateKey);
		return bytes == nullptr ? std::filesystem::path() : InferenceClip::decoded(*bytes);
	};
	const auto model = std::make_shared<Model>();
	std::promise<void> open;
	model->gate = open.get_future().share();
	model->clip = "/tmp/one.mov";
	ASSERT_TRUE(effect.clips->begin(change, model, &nothing).ok());
	EXPECT_TRUE(stored().empty());
	open.set_value();
	waitFor(*effect.clips->clip(instance.id()));
	EXPECT_TRUE(stored().empty()) << "no command yet";
	ASSERT_TRUE(declaration->paramChanged(change).ok());
	EXPECT_EQ(stored(), "/tmp/one.mov");
	ASSERT_TRUE(effect.clips->reset(change).ok());
	EXPECT_TRUE(stored().empty());
	ASSERT_TRUE(effect.clips->cancel(change).ok());
	declaration->sequenceDestroyed(instance);
}
