// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Effects whose images a model makes, natively and in both adapters, in the mini host.
#include "FxModel.hpp"
#include "OfxModel.hpp"
#include "Scripted.hpp"

#include <aegrip/adapters/fxgrip/InferenceVideoEffect.hpp>
#include <aegrip/adapters/ofxgrip/InferenceImageEffect.hpp>
#include <aegrip/ae/features/Inference.hpp>
#include <aegrip/ae/host/SystemServices.hpp>

#include <atomic>
#include <thread>

using aegrip::ImageBuffer;
using aegrip::InferenceBackend;
using aegrip::InferenceClipState;
using aegrip::InferenceItem;
using aegrip::InferenceRequest;
using aegrip::InferenceResult;
using minihost::AppliedEffect;
using minihost::Rendered;
using minihost::RenderSettings;
using aegrip::PixelF;

namespace {

constexpr aegrip::ParameterId kStart = 7;

/*! Swaps red and blue, or names a movie file. It notes the sizes it read. */
class Model final : public InferenceBackend {
public:
	bool isReady() const noexcept override { return ready; }
	std::string identifier() const override { return "swap"; }
	aegrip::Error run(const InferenceRequest& request, InferenceResult& result) override
	{
		++runs;
		if (!clip.empty()) {
			result.outputs["video"] = InferenceItem(aegrip::Value(clip));
			return failure;
		}
		aegrip::ImageDesc desc;
		desc.bounds = {0, 0, 40, 30};
		desc.depth = aegrip::BitDepth::Float;
		desc.components = aegrip::Components::RGBA;
		const auto found = request.inputs.find("image");
		const aegrip::ImageView in = found == request.inputs.end() ? aegrip::ImageView{} : found->second.image->view();
		if (in.valid()) {
			desc = in.desc;
			width = in.desc.bounds.width();
		}
		auto out = std::make_shared<ImageBuffer>(desc);
		const auto level = request.inputs.find("level");
		for (int y = desc.bounds.y1; y < desc.bounds.y2; ++y) {
			for (int x = desc.bounds.x1; x < desc.bounds.x2; ++x) {
				auto* to = reinterpret_cast<float*>(out->view().pixel(x, y));
				const auto* from = in.valid() ? reinterpret_cast<const float*>(in.pixel(x, y)) : nullptr;
				for (int c = 0; c < 4; ++c) {
					to[c] = from != nullptr ? from[c == 3 ? 3 : 2 - c] : c == 3 ? 1 : static_cast<float>(level->second.value.toDouble());
				}
			}
		}
		result.outputs["image"] = InferenceItem(aegrip::InferenceImage(std::move(out)));
		return failure;
	}
	std::atomic<bool> ready{true};
	std::atomic<int> runs{0};
	std::atomic<int> width{0};
	aegrip::Error failure;
	std::string clip;
};

std::shared_ptr<Model> model;

void expectSwapped(const Rendered& frame, const char* what)
{
	ASSERT_EQ(frame.error, PF_Err_NONE) << what << frame.message;
	for (int y = frame.result.top; y < frame.result.bottom; y += 3) {
		for (int x = frame.result.left; x < frame.result.right; x += 3) {
			const PixelF at = frame.at(x, y);
			ASSERT_NEAR(at.b, (x + 0.5) / 40, 1e-4) << what << " at " << x << ", " << y;
			ASSERT_NEAR(at.r, 0, 1e-4) << what;
		}
	}
}

RenderSettings part()
{
	RenderSettings settings;
	settings.requested = aegrip::PixelRect{10, 5, 30, 20};
	return settings;
}

template <typename Ready>
void waitUntil(const Ready& ready)
{
	for (int i = 0; i < 5000 && !ready(); ++i) {
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	ASSERT_TRUE(ready());
}

// ---- FxGrip's model ------------------------------------------------------------------------------------------

namespace fx = aegrip::fxgrip;

struct FxImage final : fx::InferenceEffect {
	FxImage() { setInferenceBackend(model); }
	std::map<std::string, aegrip::Value> inferenceParameters(const fx::RenderSnapshot& snapshot) const override { return {{"gain", aegrip::Value(snapshot.number(fxmodel::kGain))}}; }
};

struct FxGenerator final : fx::InferenceGenerator {
	FxGenerator() { setInferenceBackend(model); }
	std::map<std::string, InferenceItem> generatorInputs(const fx::RenderSnapshot& snapshot) const override { return {{"level", InferenceItem(aegrip::Value(snapshot.number(fxmodel::kAmount)))}}; }
	aegrip::Error writePlaceholder(fx::RenderContext& context) override
	{
		return context.forEachBand([&](const aegrip::RectI& band) {
			for (int y = band.y1; y < band.y2; ++y) {
				for (int x = band.x1; x < band.x2; ++x) {
					reinterpret_cast<float*>(context.output().pixel(x, y))[3] = 0.25f;
				}
			}
		});
	}
};

std::mutex movesMutex;
std::vector<InferenceClipState> moves;

struct FxVideo final : fx::InferenceVideoEffect {
	FxVideo()
	{
		setInferenceBackend(model);
		setClickAction("go", [this](aegrip::ParameterId, aegrip::Time time) {
			beginGeneration(time);
			return aegrip::Error::none();
		});
	}
	~FxVideo() override = default;
	void onGenerationStateChanged(InferenceClipState state) override
	{
		const std::lock_guard lock(movesMutex);
		moves.push_back(state);
	}
	aegrip::Error renderFromClip(fx::RenderContext& context, const std::filesystem::path& clip) override
	{
		if (clip != "/tmp/made.mov") {
			return aegrip::Error::make(aegrip::ErrorCode::NotFound, "No file");
		}
		context.output().clear();
		return aegrip::Error::none();
	}
};

class FxInference : public fxmodel::FxGripEffect {
protected:
	void SetUp() override
	{
		FxGripEffect::SetUp();
		model = std::make_shared<Model>();
		moves.clear();
	}
	void TearDown() override
	{
		FxGripEffect::TearDown();
		model = nullptr;
	}
};

// ---- OfxGrip's model -------------------------------------------------------------------------------------------

namespace ofx = aegrip::ofxgrip;

struct OfxImage final : ofx::InferenceImageEffect {
	void configure(ofx::EffectDescriptor& effect) override { effect.label = "Model"; }
	void declare(ofx::ContextDescriptor&) override {}
	aegrip::Error created() override
	{
		pass().setBackend(model);
		return aegrip::Error::none();
	}
};

struct OfxGenerator final : ofx::InferenceImageGenerator {
	void configure(ofx::EffectDescriptor& effect) override { effect.label = "Model"; }
	void declare(ofx::ContextDescriptor&) override {}
	bool userPicksExtent() const override { return false; }
	aegrip::Error created() override
	{
		pass().setBackend(model);
		return aegrip::Error::none();
	}
	std::map<std::string, InferenceItem> modelInputs(const ofx::RenderSnapshot&) const override { return {{"level", InferenceItem(aegrip::Value(0.5))}}; }
};

struct OfxSequence final : ofx::InferenceSequenceEffect {
	~OfxSequence() override { cancel(); }
	void configure(ofx::EffectDescriptor& effect) override { effect.label = "Model"; }
	void declare(ofx::ContextDescriptor& context) override { context.params().addPushButton("start").id(kStart); }
	aegrip::Error created() override
	{
		setBackend(model);
		return aegrip::Error::none();
	}
	aegrip::Error changed(const ofx::InstanceChangedArgs& change) override
	{
		if (change.name == "start") {
			begin(change.time);
		}
		return aegrip::Error::none();
	}
	void clipChanged(InferenceClipState state) override
	{
		const std::lock_guard lock(movesMutex);
		moves.push_back(state);
	}
	aegrip::Error renderClip(ofx::RenderFrame& frame, const std::filesystem::path& file) override { return file == "/tmp/made.mov" ? ofx::InferencePass::clear(frame) : aegrip::Error::make(aegrip::ErrorCode::NotFound, "No file"); }
};

class OfxInference : public ofxmodel::OfxModel {
protected:
	void SetUp() override
	{
		OfxModel::SetUp();
		model = std::make_shared<Model>();
		moves.clear();
	}
	void TearDown() override
	{
		OfxModel::TearDown();
		model = nullptr;
	}
};

class NativeInference : public scripted::Bridge {};

std::size_t movesSoFar()
{
	const std::lock_guard lock(movesMutex);
	return moves.size();
}

}  // namespace

// ---- native ----------------------------------------------------------------------------------------------------

TEST_F(NativeInference, AModelRendersWholeFramesAtEveryDepth)
{
	const aegrip::Inference* inference = nullptr;
	model = std::make_shared<Model>();
	scripted::script.describe = [&](aegrip::EffectDescriptor& descriptor) { inference = &descriptor.add<aegrip::Inference>(std::make_shared<aegrip::SystemPaths>("org.belisoful.aegrip.tests")); };
	scripted::script.pre = [](const scripted::Everything&, aegrip::PreRender& pre) {
		aegrip::Inference::request(pre, scripted::Everything::kSource, *model);
		return aegrip::Error::none();
	};
	scripted::script.render = [&](const scripted::Everything&, const aegrip::RenderFrame& frame) { return inference->render(frame, {.backend = model, .source = scripted::Everything::kSource}); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, {40, 30, [](double x, double, double) { return PixelF{static_cast<float>(x / 40), 0, 0, 1}; }});
	expectSwapped(effect.render(part()), "a part");
	EXPECT_EQ(model->width, 40) << "the model reads all of the layer";
	const Rendered whole = effect.render();
	expectSwapped(whole, "the whole");
	EXPECT_EQ(model->runs, 1) << "a part and the whole share the output";
	RenderSettings eight;
	eight.bits = 8;
	const Rendered low = effect.render(eight);
	ASSERT_EQ(low.error, PF_Err_NONE);
	EXPECT_NEAR(low.at(20, 10).b, 20.5 / 40, 0.01);
	model->ready = false;
	const Rendered loading = effect.render();
	EXPECT_NEAR(loading.at(20, 10).r, 20.5 / 40, 1e-4) << "the source shows while the model loads";
	EXPECT_NE(loading.dependencies, whole.dependencies) << "the host draws the frame again after it";
	model = nullptr;
}

// ---- the FxGrip adapter ------------------------------------------------------------------------------------------

TEST_F(FxInference, TheModelsImageIsKeptBetweenCommands)
{
	fxmodel::script.make = [] { return std::make_unique<FxImage>(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, {40, 30, [](double x, double, double) { return PixelF{static_cast<float>(x / 40), 0, 0, 1}; }});
	expectSwapped(effect.render(part()), "a part");
	expectSwapped(effect.render(), "the whole");
	EXPECT_EQ(model->runs, 1);
	EXPECT_EQ(model->width, 40);
	ASSERT_EQ(effect.change(index(fxmodel::kGain), [](PF_ParamDef& value) { value.u.fs_d.value = 2; }), PF_Err_NONE);
	expectSwapped(effect.render(), "another value");
	EXPECT_EQ(model->runs, 2);
	model->ready = false;
	EXPECT_NEAR(effect.render().at(20, 10).r, 20.5 / 40, 1e-4);
	model->ready = true;
	model->failure = aegrip::Error::make(aegrip::ErrorCode::Failed, "No memory");
	RenderSettings later;
	later.time = 1001;
	EXPECT_NE(effect.render(later).error, PF_Err_NONE) << "another frame runs again";
}

TEST_F(FxInference, AGeneratorShowsItsPlaceholderUntilTheModelIsReady)
{
	fxmodel::script.make = [] { return std::make_unique<FxGenerator>(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, fxmodel::layer());
	model->ready = false;
	const Rendered loading = effect.render();
	EXPECT_NEAR(loading.at(3, 3).a, 0.25, 1e-6);
	model->ready = true;
	const Rendered made = effect.render();
	EXPECT_NEAR(made.at(3, 3).g, 0.5, 1e-6);
	EXPECT_NE(loading.dependencies, made.dependencies) << "the host draws the frame again";
	EXPECT_NEAR(effect.render(part()).at(12, 7).g, 0.5, 1e-6);
	EXPECT_EQ(model->runs, 1);
	model->failure = aegrip::Error::make(aegrip::ErrorCode::Failed, "No memory");
	RenderSettings later;
	later.time = 1001;
	EXPECT_NEAR(effect.render(later).at(3, 3).a, 0.25, 1e-6);
}

TEST_F(FxInference, AGeneratedClipIsShownThenSavedAndFollowsUndo)
{
	fxmodel::script.make = [] { return std::make_unique<FxVideo>(); };
	model->clip = "/tmp/made.mov";
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, fxmodel::layer());
	const Rendered before = effect.render();
	EXPECT_GT(before.at(20, 10).a, 0.5) << "the source shows";
	const minihost::Project untouched = effect.project();
	ASSERT_EQ(effect.change(index(fxmodel::kGo)), PF_Err_NONE);
	waitUntil([&] { return effect.render().at(20, 10).a == 0; });
	EXPECT_NE(effect.render().dependencies, before.dependencies) << "the host's cached frame is old";
	{
		const std::lock_guard lock(movesMutex);
		EXPECT_EQ(moves, (std::vector<InferenceClipState>{InferenceClipState::Generating, InferenceClipState::Ready}));
	}
	ASSERT_EQ(effect.change(index(fxmodel::kGain), [](PF_ParamDef& value) { value.u.fs_d.value = 2; }), PF_Err_NONE);
	AppliedEffect opened(*plugin, fxmodel::layer(), effect.project());
	EXPECT_EQ(opened.render().at(20, 10).a, 0) << "the project names the clip";
	AppliedEffect old(*plugin, fxmodel::layer(), untouched);
	EXPECT_GT(old.render().at(20, 10).a, 0.5);
}

// ---- the OfxGrip adapter -------------------------------------------------------------------------------------------

TEST_F(OfxInference, TheModelReadsWholeFrames)
{
	ofxmodel::script.make = ofx::makerOf<OfxImage>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, {40, 30, [](double x, double, double) { return PixelF{static_cast<float>(x / 40), 0, 0, 1}; }});
	const Rendered made = effect.render(part());
	expectSwapped(made, "a part");
	expectSwapped(effect.render(), "the whole");
	EXPECT_EQ(model->runs, 1);
	EXPECT_EQ(model->width, 40);
	model->ready = false;
	const Rendered loading = effect.render(part());
	EXPECT_NEAR(loading.at(20, 10).r, 20.5 / 40, 1e-4);
	EXPECT_NE(loading.dependencies, made.dependencies) << "the host draws the frame again after it";
}

TEST_F(OfxInference, AGeneratorsModelMakesTheImage)
{
	ofxmodel::script.make = ofx::makerOf<OfxGenerator>();
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, ofxmodel::layer());
	const Rendered made = effect.render();
	EXPECT_NEAR(made.at(3, 3).g, 0.5, 1e-6);
	EXPECT_NEAR(effect.render(part()).at(12, 7).g, 0.5, 1e-6);
	EXPECT_EQ(model->runs, 1);
	model->ready = false;
	const Rendered loading = effect.render();
	EXPECT_EQ(loading.at(3, 3).a, 0);
	EXPECT_NE(loading.dependencies, made.dependencies);
}

TEST_F(OfxInference, AMadeFileIsShownThenSavedAndFollowsUndo)
{
	ofxmodel::script.make = ofx::makerOf<OfxSequence>();
	model->clip = "/tmp/made.mov";
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, ofxmodel::layer());
	EXPECT_GT(effect.render().at(20, 10).a, 0.5);
	const minihost::Project untouched = effect.project();
	ASSERT_EQ(effect.change(index(kStart)), PF_Err_NONE) << effect.message;
	waitUntil([] { return movesSoFar() == 2; });
	EXPECT_EQ(effect.render().at(20, 10).a, 0);
	model->clip = "/tmp/other.mov";
	ASSERT_EQ(effect.send(PF_Cmd_UPDATE_PARAMS_UI), PF_Err_NONE);
	ASSERT_EQ(effect.change(index(kStart)), PF_Err_NONE);
	waitUntil([] { return movesSoFar() == 4; });
	EXPECT_GT(effect.render().at(20, 10).a, 0.5) << "a file that does not draw falls back to the source";
	AppliedEffect old(*plugin, ofxmodel::layer(), untouched);
	EXPECT_GT(old.render().at(20, 10).a, 0.5);
}
