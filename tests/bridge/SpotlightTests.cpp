// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The sample in FxGrip's model, loaded from its bundle and driven through its exported entry points.
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"
#include "../minihost/Pipl.hpp"
#include "../minihost/Premiere.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

using namespace minihost;

namespace {

constexpr int kWidth = 64;
constexpr int kHeight = 48;

const Bundle& bundle()
{
	static const Bundle loaded(AEGRIP_SPOTLIGHT_BUNDLE);
	return loaded;
}

/*! Straight color with every channel and the alpha in motion. */
PixelF gradient(double x, double y, double)
{
	return {static_cast<float>(x / kWidth), static_cast<float>(y / kHeight), 0.5f, static_cast<float>(0.25 + 0.75 * y / kHeight)};
}

Picture layer()
{
	return {kWidth, kHeight, &gradient};
}

/*! A badge whose colors tell its corners apart. */
Picture badge()
{
	return {8, 6, [](double x, double y, double) { return PixelF{x < 4 ? 1.0f : 0.0f, y < 3 ? 1.0f : 0.0f, 0, 1}; }};
}

float worst(const PixelF& a, const PixelF& b)
{
	return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
}

float difference(const Rendered& a, const Rendered& b)
{
	EXPECT_EQ(a.result, b.result);
	float most = a.pixels.size() == b.pixels.size() ? 0.0f : 1.0f;
	for (std::size_t i = 0; i < std::min(a.pixels.size(), b.pixels.size()); ++i) {
		most = std::max(most, worst(a.pixels[i], b.pixels[i]));
	}
	return most;
}

/*! The shade written once more, on straight color. The center counts from the top left. */
PixelF expected(double x, double y, double centerX, double centerY, double radius, double shade)
{
	PixelF color = gradient(x, y, 0);
	const double far = std::hypot(x - centerX, y - centerY);
	const auto keep = static_cast<float>(1 - shade * (1 - std::clamp(0.5 - (far - radius), 0.0, 1.0)));
	return {color.r * keep, color.g * keep, color.b * keep, color.a};
}

class Spotlight : public ::testing::Test {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		load({});
	}
	void load(Options options)
	{
		using Function = std::int32_t (*)(std::int32_t, void*, void*, void**, void*, void*);
		const auto function = reinterpret_cast<Function>(bundle().symbol(Pipl::read(bundle().resource).entryPoint()));
		ASSERT_NE(function, nullptr);
		plugin = std::make_unique<Plugin>(function, std::move(options));
		ASSERT_EQ(plugin->setUp(), PF_Err_NONE) << plugin->message;
	}
	void TearDown() override
	{
		EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
	}
	/*! The host's index of a disk ID. */
	int index(A_long id) const
	{
		for (std::size_t i = 1; i < plugin->params.size(); ++i) {
			if (plugin->params[i].uu.id == id) {
				return static_cast<int>(i);
			}
		}
		ADD_FAILURE() << "no parameter " << id;
		return 0;
	}
	void place(AppliedEffect& effect, double x, double y, double radius)
	{
		effect.state.values[static_cast<std::size_t>(index(1))].u.td.x_value = static_cast<PF_Fixed>(x * 65536);
		effect.state.values[static_cast<std::size_t>(index(1))].u.td.y_value = static_cast<PF_Fixed>(y * 65536);
		effect.state.values[static_cast<std::size_t>(index(2))].u.fs_d.value = radius;
	}

	std::unique_ptr<Plugin> plugin;

private:
	std::size_t handles_{0};
};

}  // namespace

TEST_F(Spotlight, TheManifestBecomesAdobesDeclaration)
{
	const Pipl pipl = Pipl::read(bundle().resource);
	EXPECT_EQ(pipl.text("eMNA"), "BELI AEGrip Spotlight");
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(10))].param_type, PF_Param_POPUP);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(10))].u.pd.dephault, 1);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(1))].param_type, PF_Param_POINT);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(1))].u.td.y_dephault, 50 << 16);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(5))].param_type, PF_Param_LAYER);
	// The first entry's target preset sets the starting shade, which a slider shows as a percentage.
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(3))].u.fs_d.dephault, 50);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(index(3))].u.fs_d.display_flags, PF_ValueDisplayFlag_PERCENT);
}

TEST_F(Spotlight, TheShadeLiesOutsideTheCircleAtEveryResolution)
{
	AppliedEffect effect(*plugin, layer());
	place(effect, 20, 12, 9);
	for (const int down : {1, 2}) {
		RenderSettings settings;
		settings.downsampleX = down;
		settings.downsampleY = down;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		ASSERT_EQ(frame.result, (PixelRect{0, 0, kWidth / down, kHeight / down}));
		for (int y = 0; y < frame.result.bottom; ++y) {
			for (int x = 0; x < frame.result.right; ++x) {
				const double far = std::hypot((x + 0.5) * down - 20, (y + 0.5) * down - 12);
				if (std::abs(far - 9) < 1.5 * down) {
					continue;  // The rim is as wide as a pixel of the render.
				}
				ASSERT_LT(worst(frame.at(x, y), expected((x + 0.5) * down, (y + 0.5) * down, 20, 12, 9, 0.5)), 1e-5f) << x << "," << y;
			}
		}
	}
}

TEST_F(Spotlight, APartOfAFrameEqualsTheFrame)
{
	AppliedEffect effect(*plugin, layer());
	place(effect, 20, 12, 9);
	effect.state.layers[index(5)] = badge();
	const Rendered whole = effect.render();
	RenderSettings settings;
	settings.requested = PixelRect{11, 7, 33, 29};
	const Rendered part = effect.render(settings);
	ASSERT_EQ(part.error, PF_Err_NONE) << part.message;
	ASSERT_EQ(part.result, (PixelRect{11, 7, 33, 29}));
	EXPECT_EQ(part.largest, whole.largest);
	for (int y = 7; y < 29; ++y) {
		for (int x = 11; x < 33; ++x) {
			ASSERT_LT(worst(part.at(x, y), whole.at(x, y)), 1e-6f) << x << "," << y;
		}
	}
}

TEST_F(Spotlight, ABadgeStandsUprightAtTheCenterAndGrowsTheOutput)
{
	AppliedEffect effect(*plugin, layer());
	effect.state.layers[index(5)] = badge();
	place(effect, 20, 12, 1000);
	Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.result, (PixelRect{0, 0, kWidth, kHeight}));
	EXPECT_LT(worst(frame.at(17, 10), {1, 1, 0, 1}), 1e-5f);
	EXPECT_LT(worst(frame.at(22, 10), {0, 1, 0, 1}), 1e-5f);
	EXPECT_LT(worst(frame.at(17, 13), {1, 0, 0, 1}), 1e-5f);
	EXPECT_LT(worst(frame.at(22, 13), {0, 0, 0, 1}), 1e-5f);
	EXPECT_LT(worst(frame.at(25, 10), gradient(25.5, 10.5, 0)), 1e-5f);

	place(effect, 0, 0, 1000);
	frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.largest, (PixelRect{-4, -3, kWidth, kHeight}));
	EXPECT_LT(worst(frame.at(-3, -2), {1, 1, 0, 1}), 1e-5f);
	EXPECT_LT(worst(frame.at(-3, 20), {0, 0, 0, 0}), 1e-6f) << "outside both";
}

TEST_F(Spotlight, EveryDepthShowsOnePicture)
{
	AppliedEffect effect(*plugin, layer());
	place(effect, 20, 12, 9);
	const Rendered deep = effect.render();
	for (const auto& [bits, step] : {std::pair{8, 1.0f / 255}, std::pair{16, 1.0f / 32768}}) {
		RenderSettings settings;
		settings.bits = bits;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		// The input has the depth too, and the shade keeps its error.
		EXPECT_LT(difference(frame, deep), step * 1.6f) << bits;
	}
}

TEST_F(Spotlight, TheGpuRendersTheSamePicture)
{
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No GPU device";
	}
	AppliedEffect effect(*plugin, layer());
	effect.state.layers[index(5)] = badge();
	place(effect, 3, 40, 14);
	for (const int down : {1, 2}) {
		RenderSettings settings;
		settings.downsampleX = down;
		settings.downsampleY = down;
		const Rendered cpu = effect.render(settings);
		settings.gpu = true;
		const Rendered gpu = effect.render(settings);
		ASSERT_EQ(gpu.error, PF_Err_NONE) << gpu.message;
		EXPECT_TRUE(gpu.gpu);
		EXPECT_LT(difference(cpu, gpu), 2e-3f);
	}
	plugin->tearDownGpu();
}

TEST_F(Spotlight, AMenuEntrySetsItsTargetsAndARuleShowsTheColor)
{
	AppliedEffect effect(*plugin, layer());
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE) << effect.message;
	EXPECT_TRUE(effect.hidden.count(index(4)) != 0);
	ASSERT_EQ(effect.change(index(10), [](PF_ParamDef& def) { def.u.pd.value = 2; }), PF_Err_NONE) << effect.message;
	EXPECT_NEAR(effect.state.values[static_cast<std::size_t>(index(3))].u.fs_d.value, 90, 1e-9);
	EXPECT_EQ(effect.state.values[static_cast<std::size_t>(index(4))].u.cd.value.blue, 32);
	ASSERT_EQ(effect.change(index(10), [](PF_ParamDef& def) { def.u.pd.value = 3; }), PF_Err_NONE) << effect.message;
	EXPECT_NEAR(effect.state.values[static_cast<std::size_t>(index(3))].u.fs_d.value, 90, 1e-9) << "Custom sets nothing";
	ASSERT_EQ(effect.updateUI(), PF_Err_NONE);
	EXPECT_TRUE(effect.hidden.count(index(4)) == 0);
}

TEST_F(Spotlight, RendersOnManyThreadsAgree)
{
	AppliedEffect effect(*plugin, layer());
	effect.state.layers[index(5)] = badge();
	place(effect, 20, 12, 9);
	const Rendered one = effect.render();
	const std::shared_ptr<const Scene> scene = effect.scene();
	std::atomic<int> wrong{0};
	std::vector<std::thread> threads;
	for (int i = 0; i < 6; ++i) {
		threads.emplace_back([&] {
			for (int k = 0; k < 4; ++k) {
				wrong += scene->render() == one ? 0 : 1;
			}
		});
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	EXPECT_EQ(wrong.load(), 0);
}

TEST_F(Spotlight, PremiereProRendersItInSoftware)
{
	ASSERT_EQ(plugin->tearDown(), PF_Err_NONE);
	load(premiere::options());
	AppliedEffect effect(*plugin, layer());
	place(effect, 20, 12, 9);
	const Rendered software = premiere::render(*premiere::renderCopy(effect));
	ASSERT_EQ(software.error, PF_Err_NONE) << software.message;
	EXPECT_LT(worst(software.at(20, 12), expected(20.5, 12.5, 20, 12, 9, 0.5)), 1e-5f);
	EXPECT_LT(worst(software.at(50, 40), expected(50.5, 40.5, 20, 12, 9, 0.5)), 1e-5f);
	EXPECT_LT(worst(software.at(20, 40), expected(20.5, 40.5, 20, 12, 9, 0.5)), 1e-5f);
#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
	using Entry = std::int32_t (*)(std::uint32_t, std::int32_t*, std::int32_t, void*, void*, void*);
	const premiere::GpuFilter filter(reinterpret_cast<Entry>(bundle().symbol("xGPUFilterEntry")));
	const premiere::GpuInstance instance(filter, effect.values());
	EXPECT_NE(instance.created, suiteError_NoError) << "the filter reads no color parameter yet";
#endif
}
