// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The probes of the live phase, loaded from their bundles. A probe must log what the host did and leave the
// answers of AEGrip as they are.
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"
#include "../minihost/Panels.hpp"
#include "../minihost/Pipl.hpp"
#include "../minihost/Premiere.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

using namespace minihost;

namespace {

int processId()
{
#if defined(_WIN32)
	return _getpid();
#else
	return getpid();
#endif
}

Picture layer()
{
	return {40, 30, [](double x, double y, double) { return PixelF{static_cast<float>(x / 40), static_cast<float>(y / 30), 0.5f, 0.5f}; }};
}

/*! A bundle's functions and the log of this process. */
class Probe {
public:
	explicit Probe(const std::string& name) : name_(name), bundle_(loaded(name)) {}

	EntryPoint entry() const
	{
		using Function = std::int32_t (*)(std::int32_t, void*, void*, void**, void*, void*);
		return reinterpret_cast<Function>(bundle_.symbol("EffectMain"));
	}
	const Bundle& bundle() const { return bundle_; }

	/*! The lines of an event that hold a text, since the start of the process. */
	std::vector<std::string> lines(const std::string& event, const std::string& part = {}) const
	{
		std::vector<std::string> found;
		for (const auto& file : std::filesystem::directory_iterator(std::filesystem::path(std::getenv("AEGRIP_LOG_DIR")) / "Probes")) {
			const std::string wanted = "-" + std::to_string(processId()) + ".jsonl";
			const std::string path = file.path().filename().string();
			if (path.rfind(name_ + "-", 0) != 0 || path.size() < wanted.size() || path.compare(path.size() - wanted.size(), wanted.size(), wanted) != 0) {
				continue;
			}
			std::ifstream stream(file.path(), std::ios::binary);
			for (std::string line; std::getline(stream, line);) {
				if (line.rfind("{\"event\":\"" + event, 0) == 0 && line.find(part) != std::string::npos) {
					found.push_back(line);
				}
			}
		}
		return found;
	}

private:
	/*! A bundle stays loaded, so each one is loaded once. */
	static const Bundle& loaded(const std::string& name)
	{
		static std::map<std::string, Bundle> bundles;
		const std::filesystem::path folder(AEGRIP_PROBE_FOLDER);
#if defined(_WIN32)
		const std::filesystem::path path = folder / ("Probe" + name + ".aex");
#else
		const std::filesystem::path path = folder / ("Probe" + name + ".plugin");
#endif
		return bundles.try_emplace(name, path).first->second;
	}
	std::string name_;
	const Bundle& bundle_;
};

class Probes : public ::testing::Test {
protected:
	/*! Every test process writes a file, and nothing else takes them away. */
	static void SetUpTestSuite()
	{
		std::error_code error;
		const std::filesystem::path folder = std::filesystem::path(std::getenv("AEGRIP_LOG_DIR")) / "Probes";
		const auto old = std::filesystem::file_time_type::clock::now() - std::chrono::hours(1);
		std::vector<std::filesystem::path> stale;
		for (const auto& file : std::filesystem::directory_iterator(folder, error)) {
			std::error_code unknown;
			if (file.last_write_time(unknown) < old && !unknown) {
				stale.push_back(file.path());
			}
		}
		for (const std::filesystem::path& file : stale) {
			std::filesystem::remove(file, error);
		}
	}
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
	}
	void TearDown() override
	{
		if (plugin) {
			EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
		}
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
	}
	void load(const Probe& probe, Options options = {})
	{
		plugin = std::make_unique<Plugin>(probe.entry(), std::move(options));
		ASSERT_EQ(plugin->setUp(), PF_Err_NONE) << plugin->message;
	}
	std::unique_ptr<Plugin> plugin;

private:
	std::size_t handles_{0};
};

/*! The probes that copy their layer with their first values. */
class CopyingProbe : public Probes, public ::testing::WithParamInterface<const char*> {};

/*! The quarters of the test card. */
void expectCard(const Rendered& frame, float tolerance)
{
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	const auto expectPixel = [&](int x, int y, const PixelF& wanted) {
		const PixelF found = frame.at(x, y);
		EXPECT_NEAR(found.r, wanted.r, tolerance) << x << "," << y;
		EXPECT_NEAR(found.g, wanted.g, tolerance) << x << "," << y;
		EXPECT_NEAR(found.b, wanted.b, tolerance) << x << "," << y;
		EXPECT_NEAR(found.a, wanted.a, tolerance) << x << "," << y;
	};
	expectPixel(10, 7, {1, 0, 0, 1});
	expectPixel(30, 7, {0, 1, 0, 1});
	expectPixel(10, 22, {0, 0, 1, 1});
	expectPixel(30, 22, {1, 1, 1, 0.5f});
	expectPixel(0, 0, {1, 1, 0, 1});
	expectPixel(39, 29, {1, 1, 0, 1});
}

}  // namespace

TEST_P(CopyingProbe, LeavesThePictureAndLogsTheCallsInAfterEffects)
{
	const Probe probe(GetParam());
	load(probe);
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	for (int y = 0; y < 30; ++y) {
		for (int x = 0; x < 40; ++x) {
			const PixelF wanted = layer().color(x + 0.5, y + 0.5, 0);
			ASSERT_NEAR(frame.at(x, y).r, wanted.r, 1e-5f) << x << "," << y;
			ASSERT_NEAR(frame.at(x, y).a, wanted.a, 1e-5f) << x << "," << y;
		}
	}
	effect.save();
	EXPECT_EQ(probe.lines("host", "\"application\":\"FXTC\"").size(), 1u);
	for (const char* call : {"GLOBAL_SETUP", "PARAMS_SETUP", "SEQUENCE_SETUP", "SMART_PRE_RENDER", "SMART_RENDER", "GET_FLATTENED_SEQUENCE_DATA"}) {
		EXPECT_FALSE(probe.lines("call", std::string("\"name\":\"") + call + "\"").empty()) << call;
		EXPECT_EQ(probe.lines("call", std::string("\"name\":\"") + call + "\"").size(), probe.lines("done", std::string("\"name\":\"") + call + "\"").size()) << call;
	}
	EXPECT_FALSE(probe.lines("checkout_layer", "\"largest\"").empty());
	EXPECT_FALSE(probe.lines("layer_pixels", "\"middle\"").empty());
	EXPECT_FALSE(probe.lines("output", "\"row_bytes\"").empty());
}

TEST_P(CopyingProbe, LeavesThePictureAndLogsTheCallsInPremiere)
{
	const Probe probe(GetParam());
	load(probe, premiere::options());
	AppliedEffect effect(*plugin, layer());
	const Rendered frame = premiere::render(*premiere::renderCopy(effect));
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_NEAR(frame.at(20, 15).r, layer().color(20.5, 15.5, 0).r, 1e-5f);
	EXPECT_EQ(probe.lines("host", "\"application\":\"PrMr\"").size(), 1u);
	EXPECT_FALSE(probe.lines("call", "\"premiere_format\"").empty());
	EXPECT_FALSE(probe.lines("done", "\"written\"").empty());
}

TEST_P(CopyingProbe, WritesJson)
{
	const Probe probe(GetParam());
	load(probe);
	AppliedEffect effect(*plugin, layer());
	effect.render();
	const std::vector<std::string> lines = probe.lines("");
	ASSERT_GT(lines.size(), 20u);
	for (const std::string& line : lines) {
		ASSERT_TRUE(nlohmann::json::accept(line)) << line;
	}
}

INSTANTIATE_TEST_SUITE_P(Every, CopyingProbe, ::testing::Values("Calls", "Params", "Pixels", "Panels", "Scene", "Clip", "Project", "ProjectOld", "Names", "Refusal"), [](const auto& info) { return std::string(info.param); });

TEST_F(Probes, TheLogStatesEveryPixelAsRedGreenBlueAndAlpha)
{
	const Probe probe("Pixels");
	for (const bool inPremiere : {false, true}) {
		load(probe, inPremiere ? premiere::options() : Options{});
		{
			AppliedEffect effect(*plugin, layer());
			effect.state.values[1].u.pd.value = 3;
			ASSERT_EQ((inPremiere ? premiere::render(*premiere::renderCopy(effect)) : effect.render()).error, PF_Err_NONE);
			const std::vector<std::string> lines = probe.lines("done", inPremiere ? "\"name\":\"RENDER\"" : "\"name\":\"SMART_RENDER\"");
			ASSERT_EQ(lines.size(), 1u);
			EXPECT_NE(lines[0].find("\"first_quarter\":[1,0,0,1]"), std::string::npos) << lines[0];
			EXPECT_NE(lines[0].find("\"last_quarter\":[0,0,1,1]"), std::string::npos) << lines[0];
		}
		EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
		plugin.reset();
	}
}

TEST_F(Probes, TheTestCardStandsUprightOnEveryPath)
{
	const Probe probe("Pixels");
	load(probe);
	const bool gpu = plugin->setUpGpu();
	{
		AppliedEffect effect(*plugin, layer());
		// The card with the layer read, and without any layer.
		for (const int mode : {3, 6}) {
			effect.state.values[1].u.pd.value = mode;
			expectCard(effect.render(), 1e-5f);
			if (gpu) {
				RenderSettings settings;
				settings.gpu = true;
				expectCard(effect.render(settings), 1e-5f);
				EXPECT_FALSE(probe.lines("call", "\"name\":\"GPU_DEVICE_SETUP\"").empty());
			}
		}
	}
	EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
	load(probe, premiere::options());
	AppliedEffect effect(*plugin, layer());
	effect.state.values[1].u.pd.value = 3;
	for (const bool negativeRows : {false, true}) {
		premiere::FrameSettings settings;
		settings.negativeRows = negativeRows;
		expectCard(premiere::render(*premiere::renderCopy(effect), settings), 1e-5f);
	}
#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
	if (gpu) {
		using Entry = std::int32_t (*)(std::uint32_t, std::int32_t*, std::int32_t, void*, void*, void*);
		const premiere::GpuFilter filter(reinterpret_cast<Entry>(probe.bundle().symbol("xGPUFilterEntry")));
		ASSERT_EQ(filter.started, suiteError_NoError);
		const premiere::GpuInstance instance(filter, effect.values());
		ASSERT_EQ(instance.created, suiteError_NoError);
		expectCard(instance.render(), 1e-3f);
		EXPECT_FALSE(probe.lines("filter_create").empty());
		EXPECT_FALSE(probe.lines("filter_param_count", "\"count\":4").empty());
		EXPECT_FALSE(probe.lines("filter_render", "\"clip_time\"").empty());
		EXPECT_FALSE(probe.lines("filter_input", "\"row_bytes\"").empty());
	}
#endif
}

#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
TEST_F(Probes, TheFilterLogsTheFormOfEveryParameterAlthoughItRefusesTheColor)
{
	const Probe probe("Params");
	load(probe, premiere::options());
	AppliedEffect effect(*plugin, layer());
	using Entry = std::int32_t (*)(std::uint32_t, std::int32_t*, std::int32_t, void*, void*, void*);
	const premiere::GpuFilter filter(reinterpret_cast<Entry>(probe.bundle().symbol("xGPUFilterEntry")));
	ASSERT_EQ(filter.started, suiteError_NoError);
	const premiere::GpuInstance instance(filter, effect.values());
	EXPECT_FALSE(probe.lines("filter_create").empty());
	// The host counts from the first declared parameter, so the color has the index 5.
	EXPECT_FALSE(probe.lines("filter_param\"", "\"index\":5,").empty());
	EXPECT_EQ(probe.lines("filter_param\"").size(), plugin->params.size() - 1);
}
#endif

TEST_F(Probes, RendersOnSeveralThreadsKeepTheirLinesWhole)
{
	const Probe probe("Pixels");
	load(probe);
	AppliedEffect effect(*plugin, layer());
	const std::shared_ptr<const Scene> scene = effect.scene();
	std::vector<std::thread> threads;
	for (int i = 0; i < 4; ++i) {
		threads.emplace_back([&scene] {
			for (int frame = 0; frame < 8; ++frame) {
				RenderSettings settings;
				settings.time = frame * 1001;
				EXPECT_EQ(scene->render(settings).error, PF_Err_NONE);
			}
		});
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(probe.lines("call", "\"name\":\"SMART_RENDER\"").size(), 32u);
	for (const std::string& line : probe.lines("")) {
		ASSERT_TRUE(nlohmann::json::accept(line)) << line;
	}
}

TEST_F(Probes, CallsFailsWhereTheUserAsksForIt)
{
	const Probe probe("Calls");
	load(probe);
	AppliedEffect effect(*plugin, layer());
	effect.state.values[3].u.pd.value = 2;
	EXPECT_NE(effect.render().preRenderError, PF_Err_NONE);
	effect.state.values[3].u.pd.value = 3;
	const Rendered failed = effect.render();
	EXPECT_EQ(failed.preRenderError, PF_Err_NONE);
	EXPECT_NE(failed.error, PF_Err_NONE);
	EXPECT_NE(failed.message.find("on purpose"), std::string::npos) << failed.message;
	EXPECT_EQ(effect.change(4), PF_Err_NONE);
	EXPECT_NE(effect.message.find("without an error"), std::string::npos) << effect.message;
	effect.state.values[3].u.pd.value = 4;
	EXPECT_NE(effect.change(3), PF_Err_NONE);
}

TEST_F(Probes, CallsCountsInTheSequenceDataAndInAParameter)
{
	const Probe probe("Calls");
	load(probe);
	AppliedEffect effect(*plugin, layer());
	EXPECT_EQ(effect.change(1), PF_Err_NONE);
	EXPECT_EQ(effect.change(1), PF_Err_NONE);
	EXPECT_FALSE(probe.lines("counts", "\"sequence\":2,\"arbitrary\":2").empty());
	effect.render();
	EXPECT_FALSE(probe.lines("pre_render", "\"count\":2").empty());
}

TEST_F(Probes, AClickArrivesInPremiereAlthoughAEGripHidesButtonsThere)
{
	const Probe probe("Calls");
	load(probe, premiere::options());
	EXPECT_EQ(plugin->params[1].param_type, PF_Param_CHECKBOX);
	EXPECT_EQ(plugin->params[10].param_type, PF_Param_BUTTON);
	AppliedEffect effect(*plugin, layer());
	EXPECT_EQ(effect.change(1), PF_Err_NONE);
	EXPECT_FALSE(probe.lines("counts", "\"sequence\":1").empty());
	EXPECT_EQ(effect.change(10), PF_Err_NONE);
	EXPECT_EQ(probe.lines("plain_button").size(), 1u);
	EXPECT_EQ(premiere::render(*premiere::renderCopy(effect)).error, PF_Err_NONE);
}

/*! Clicks every button, in both applications. The mini host lacks some of the functions, and a probe says so. */
class Clicks : public Probes, public ::testing::WithParamInterface<const char*> {};

TEST_P(Clicks, EndWithoutAnError)
{
	const Probe probe(GetParam());
	for (const bool inPremiere : {false, true}) {
		load(probe, inPremiere ? premiere::options() : Options{});
		{
			AppliedEffect effect(*plugin, layer());
			effect.cancelProgressAt = 1;
			for (std::size_t i = 1; i < plugin->params.size(); ++i) {
				if (plugin->params[i].param_type == PF_Param_BUTTON || (inPremiere && plugin->params[i].param_type == PF_Param_CHECKBOX)) {
					EXPECT_EQ(effect.change(static_cast<int>(i)), PF_Err_NONE) << i << ": " << effect.message;
				}
			}
			EXPECT_EQ(effect.updateUI(), PF_Err_NONE);
		}
		EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
		plugin.reset();
	}
	for (const std::string& line : probe.lines("")) {
		ASSERT_TRUE(nlohmann::json::accept(line)) << line;
	}
}

INSTANTIATE_TEST_SUITE_P(Every, Clicks, ::testing::Values("Calls", "Params", "Scene", "Clip"), [](const auto& info) { return std::string(info.param); });

TEST_F(Probes, TheAnswersOfAfterEffectsReachTheLog)
{
	{
		const Probe probe("Calls");
		load(probe);
		AppliedEffect effect(*plugin, layer());
		EXPECT_EQ(effect.change(5), PF_Err_NONE);
		ASSERT_EQ(effect.scripts.size(), 1u);
		EXPECT_EQ(probe.lines("script", "\"answer\":\"word\",\"problem\":\"\"").size(), 1u);
	}
	EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
	{
		const Probe probe("Scene");
		load(probe);
		AppliedEffect effect(*plugin, layer());
		EXPECT_EQ(effect.change(3), PF_Err_NONE);
		EXPECT_EQ(probe.lines("time_remap\"").size(), 11u);
		EXPECT_FALSE(probe.lines("time_remap\"", "\"layer_second\":10,\"source_second\":20,").empty());
	}
	EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
	const Probe probe("Params");
	load(probe);
	AppliedEffect effect(*plugin, layer());
	const auto keys = std::find_if(plugin->params.begin() + 1, plugin->params.end(), [](const PF_ParamDef& def) { return def.uu.id == 34; });
	EXPECT_EQ(effect.change(static_cast<int>(keys - plugin->params.begin())), PF_Err_NONE);
	ASSERT_EQ(effect.keyframes[1].size(), 2u);
	EXPECT_EQ(effect.keyframes[1].at(0).one_d, 20);
	EXPECT_EQ(effect.keyframes[1].at(1).one_d, 80);
}

TEST_F(Probes, PanelsDrawsItsSquaresInPremiere)
{
	const Probe probe("Panels");
	load(probe, premiere::options());
	EXPECT_EQ(probe.lines("register_ui", "\"error\":0").size(), 1u);
	AppliedEffect effect(*plugin, layer());
	Panel(effect).draw();
	EXPECT_FALSE(probe.lines("premiere_draw").empty());
}

TEST_F(Probes, ParamsWritesWithAEGripAndWithAdobesFunctions)
{
	const Probe probe("Params");
	load(probe);
	AppliedEffect effect(*plugin, layer());
	const auto indexOf = [&](A_long id) {
		const auto found = std::find_if(plugin->params.begin() + 1, plugin->params.end(), [id](const PF_ParamDef& def) { return def.uu.id == id; });
		return static_cast<int>(found - plugin->params.begin());
	};
	EXPECT_EQ(effect.change(indexOf(32)), PF_Err_NONE);
	EXPECT_EQ(effect.state.values[1].u.fs_d.value, 22.5);
	EXPECT_EQ(effect.change(indexOf(33)), PF_Err_NONE);
	EXPECT_EQ(effect.state.values[1].u.fs_d.value, 32.5);
	effect.state.values[static_cast<std::size_t>(indexOf(22))].u.bd.value = TRUE;
	EXPECT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_EQ(effect.hidden.count(indexOf(25)), 1u);
	EXPECT_EQ(effect.change(indexOf(27)), PF_Err_NONE);
	EXPECT_FALSE(probe.lines("raw_look", "\"error\":0").empty());
}

TEST_F(Probes, PanelsLogsTheControlOfEachRow)
{
	const Probe probe("Panels");
	load(probe);
	AppliedEffect effect(*plugin, layer());
	View view;
	view.window = PF_Window_EFFECT;
	Panel controls(effect, view);
	for (const int row : {1, 2}) {
		const std::vector<Drawing> drawn = controls.draw(row);
		EXPECT_EQ(std::count_if(drawn.begin(), drawn.end(), [](const Drawing& d) { return d.op == "image"; }), 1) << row;
		EXPECT_EQ(probe.lines("panel_draw", "\"row_id\":" + std::to_string(row) + ",").size(), 1u) << row;
	}
	const Place corner = controls.row(1);
	EXPECT_TRUE(controls.click({corner.x + 50, corner.y + 10}, 1, PF_Mod_NONE, 1).handled());
	controls.drag({corner.x + 100, corner.y + 10}, true);
	EXPECT_FALSE(probe.lines("panel_drag", "\"ok\":true").empty());
	Panel overlay(effect);
	EXPECT_FALSE(overlay.draw().empty());
	EXPECT_FALSE(probe.lines("panel_draw", "\"row_id\":0,").empty());
}

TEST_F(Probes, SceneLogsTheCameraTheLightsAndTheFramesOfAClick)
{
	const Probe probe("Scene");
	load(probe);
	AppliedEffect effect(*plugin, layer());
	CompositionLayer camera;
	camera.object = AEGP_ObjectType_CAMERA;
	camera.toWorld = [](double) { return A_Matrix4{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {20, 15, -100, 1}}}; };
	CompositionLayer light = camera;
	light.object = AEGP_ObjectType_LIGHT;
	light.light = AEGP_LightType_SPOT;
	effect.state.composition.camera = camera;
	effect.state.composition.layers.push_back(light);
	const Rendered frame = effect.render();
	EXPECT_EQ(frame.preRenderError, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_FALSE(probe.lines("camera", "\"distance\":100").empty());
	EXPECT_FALSE(probe.lines("light\"", "\"cone_angle\":90").empty());
	EXPECT_EQ(effect.change(1), PF_Err_NONE);
	EXPECT_EQ(probe.lines("analysis_frame").size(), 5u);
}

TEST_F(Probes, ClipLogsTheClipInARenderAndInAChange)
{
	const Probe probe("Clip");
	premiere::setClip({});
	load(probe, premiere::options());
	AppliedEffect effect(*plugin, layer());
	EXPECT_EQ(premiere::render(*premiere::renderCopy(effect)).error, PF_Err_NONE);
	EXPECT_EQ(effect.change(1), PF_Err_NONE);
#if defined(AEGRIP_HAS_PPRO_SDK)
	for (const char* where : {"render", "change"}) {
		EXPECT_FALSE(probe.lines("clip\"", "\"where\":\"" + std::string(where) + "\",\"known\":true,\"name\":\"Harbor\"").empty()) << where;
	}
	EXPECT_FALSE(probe.lines("depends_on_name", "\"error\":0").empty());
#endif
}

TEST_F(Probes, TheNewReleaseOpensAProjectOfTheOldOne)
{
	Project project;
	{
		const Probe old("ProjectOld");
		load(old);
		AppliedEffect effect(*plugin, layer());
		effect.state.values[1].u.fs_d.value = 33;
		project = effect.project();
		EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
	}
	const Probe probe("Project");
	load(probe);
	AppliedEffect effect(*plugin, layer(), project);
	EXPECT_EQ(effect.render().error, PF_Err_NONE);
	EXPECT_FALSE(probe.lines("project_values", "\"first\":33,\"same\":4,\"added\":6,\"added_slider\":60").empty());
}

namespace {

/*! What a registration function told the host. */
struct Registered {
	std::int32_t result{0};
	std::string name;
	std::string matchName;
};

Registered registered(const Probe& probe)
{
	static Registered seen;
	seen = {};
	const PF_PluginDataCB2 callback = [](PF_PluginDataPtr, const A_u_char* name, const A_u_char* match, const A_u_char*, const A_u_char*, A_long, A_long, A_long, A_long, const A_u_char*) -> A_Err {
		seen.name = reinterpret_cast<const char*>(name);
		seen.matchName = reinterpret_cast<const char*>(match);
		return A_Err_NONE;
	};
	using Register = std::int32_t (*)(void*, void*, void*, const char*, const char*);
	seen.result = reinterpret_cast<Register>(probe.bundle().symbol("PluginDataEntryFunction2"))(nullptr, reinterpret_cast<void*>(callback), nullptr, "After Effects", "22.0");
	return seen;
}

}  // namespace

TEST_F(Probes, NamesRegistersAnotherNameThanItsResource)
{
	const Probe probe("Names");
	const Registered seen = registered(probe);
	const Pipl pipl = Pipl::read(probe.bundle().resource);
	EXPECT_EQ(seen.result, 0);
	EXPECT_EQ(seen.name, "AEGrip Probe Registered");
	EXPECT_EQ(pipl.text("name"), "AEGrip Probe Names");
	EXPECT_EQ(seen.matchName, pipl.text("eMNA"));
	EXPECT_FALSE(probe.lines("registered").empty());
}

TEST_F(Probes, RefusalReturnsAnErrorAfterItRegistered)
{
	const Registered seen = registered(Probe("Refusal"));
	EXPECT_NE(seen.result, 0);
	EXPECT_EQ(seen.name, "AEGrip Probe Refusal");
}

TEST_F(Probes, FlatPlaceLeavesTheHostsPlaceAsItWas)
{
	load(Probe("FlatPlace"));
	AppliedEffect effect(*plugin, layer());
	effect.save();
	const std::vector<std::string> rules = takeBrokenRules();
	EXPECT_EQ(std::count(rules.begin(), rules.end(), "GET_FLATTENED_SEQUENCE_DATA left the output as it was"), 1);
}

TEST_F(Probes, FlagsStatesAFlagTheResourceLacks)
{
	const Probe probe("Flags");
	plugin = std::make_unique<Plugin>(probe.entry());
	plugin->setUp();
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_NON_PARAM_VARY));
	EXPECT_FALSE(has(static_cast<A_long>(Pipl::read(probe.bundle().resource).number("eGLO")), PF_OutFlag_NON_PARAM_VARY));
}
