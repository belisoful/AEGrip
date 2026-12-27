// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The sample in OfxGrip's model, loaded from its bundle and driven through its exported entry points.
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"
#include "../minihost/Pipl.hpp"
#include "../minihost/Premiere.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace minihost;

namespace {

constexpr int kWidth = 64;
constexpr int kHeight = 48;

const Bundle& bundle()
{
	static const Bundle loaded(AEGRIP_VIGNETTE_BUNDLE);
	return loaded;
}

PixelF gradient(double x, double y, double)
{
	return {static_cast<float>(x / kWidth), static_cast<float>(y / kHeight), 0.5f, static_cast<float>(0.25 + 0.75 * y / kHeight)};
}

Picture layer()
{
	return {kWidth, kHeight, &gradient};
}

float worst(const PixelF& a, const PixelF& b)
{
	return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
}

/*! The kernel's shade written once more, on straight color. */
PixelF expected(double x, double y, double amount, double radius, double softness)
{
	const double far = std::hypot(x / kWidth * 2 - 1, y / kHeight * 2 - 1) / std::sqrt(2.0);
	const double t = std::clamp((far - radius) / softness, 0.0, 1.0);
	const auto keep = static_cast<float>(1 - amount * t * t * (3 - 2 * t));
	const PixelF c = gradient(x, y, 0);
	return {c.r * keep, c.g * keep, c.b * keep, c.a};
}

class Vignette : public ::testing::Test {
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
		const auto function = reinterpret_cast<Function>(bundle().symbol(Pipl::read(bundle().resource).text("ma64")));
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
	void expectShade(const Rendered& frame, int down, double amount, float tolerance)
	{
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		for (int y = frame.result.top; y < frame.result.bottom; ++y) {
			for (int x = frame.result.left; x < frame.result.right; ++x) {
				ASSERT_LT(worst(frame.at(x, y), expected((x + 0.5) * down, (y + 0.5) * down, amount, 0.5, 0.5)), tolerance) << x << "," << y;
			}
		}
	}

	std::unique_ptr<Plugin> plugin;

private:
	std::size_t handles_{0};
};

}  // namespace

TEST_F(Vignette, TheKernelsParametersBecomeAdobes)
{
	const Pipl pipl = Pipl::read(bundle().resource);
	EXPECT_EQ(pipl.text("eMNA"), "BELI AEGrip Vignette");
	const PF_ParamDef& amount = plugin->params[static_cast<std::size_t>(named("Amount"))];
	EXPECT_EQ(amount.uu.id, 1);
	EXPECT_EQ(amount.u.fs_d.dephault, 0.5f);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(named("Shape"))].param_type, PF_Param_GROUP_START);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(named("Radius"))].uu.id, 3);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(named("Radius"))].u.fs_d.slider_max, 1);
	EXPECT_EQ(plugin->params[static_cast<std::size_t>(named("Mask"))].param_type, PF_Param_LAYER);
}

TEST_F(Vignette, TheCornersGoDarkAtEveryResolutionAndDepth)
{
	AppliedEffect effect(*plugin, layer());
	for (const int down : {1, 2}) {
		RenderSettings settings;
		settings.downsampleX = down;
		settings.downsampleY = down;
		expectShade(effect.render(settings), down, 0.5, 1e-4f);
	}
	for (const auto& [bits, step] : {std::pair{8, 1.0f / 255}, std::pair{16, 1.0f / 32768}}) {
		RenderSettings settings;
		settings.bits = bits;
		expectShade(effect.render(settings), 1, 0.5, step * 1.6f + 1e-4f);
	}
}

TEST_F(Vignette, APartOfAFrameEqualsTheFrame)
{
	AppliedEffect effect(*plugin, layer());
	RenderSettings settings;
	settings.requested = PixelRect{3, 30, 33, 47};
	const Rendered part = effect.render(settings);
	EXPECT_EQ(part.result, (PixelRect{3, 30, 33, 47}));
	expectShade(part, 1, 0.5, 1e-4f);
}

TEST_F(Vignette, TheMixAndTheMaskHoldTheEffectBack)
{
	AppliedEffect effect(*plugin, layer());
	effect.state.values[static_cast<std::size_t>(named("Mix"))].u.fs_d.value = 0.5;
	expectShade(effect.render(), 1, 0.25, 1e-4f);
	effect.state.values[static_cast<std::size_t>(named("Mix"))].u.fs_d.value = 1;
	effect.state.layers[named("Mask")] = {kWidth, kHeight, [](double x, double, double) { return PixelF{1, 1, 1, x < 32 ? 1.0f : 0.0f}; }};
	const Rendered masked = effect.render();
	ASSERT_EQ(masked.error, PF_Err_NONE) << masked.message;
	EXPECT_LT(worst(masked.at(0, 0), expected(0.5, 0.5, 0.5, 0.5, 0.5)), 1e-4f);
	EXPECT_LT(worst(masked.at(63, 0), gradient(63.5, 0.5, 0)), 1e-4f);
}

TEST_F(Vignette, TheGpuRendersTheSamePicture)
{
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No GPU device";
	}
	{
		AppliedEffect effect(*plugin, layer());
		effect.state.layers[named("Mask")] = {kWidth, kHeight, [](double x, double y, double) { return PixelF{1, 1, 1, static_cast<float>((x + y) / (kWidth + kHeight))}; }};
		for (const int down : {1, 2}) {
			RenderSettings settings;
			settings.downsampleX = down;
			settings.downsampleY = down;
			const Rendered cpu = effect.render(settings);
			settings.gpu = true;
			const Rendered gpu = effect.render(settings);
			ASSERT_EQ(gpu.error, PF_Err_NONE) << gpu.message;
			EXPECT_TRUE(gpu.gpu);
			ASSERT_EQ(gpu.pixels.size(), cpu.pixels.size());
			float most = 0;
			for (std::size_t i = 0; i < cpu.pixels.size(); ++i) {
				most = std::max(most, worst(cpu.pixels[i], gpu.pixels[i]));
			}
			EXPECT_LT(most, 2e-3f);
		}
	}
	plugin->tearDownGpu();
}

TEST_F(Vignette, PremiereProRendersItInSoftwareAndOnTheGpu)
{
	ASSERT_EQ(plugin->tearDown(), PF_Err_NONE);
	load(premiere::options());
	AppliedEffect effect(*plugin, layer());
	expectShade(premiere::render(*premiere::renderCopy(effect)), 1, 0.5, 1e-4f);
#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
	using Entry = std::int32_t (*)(std::uint32_t, std::int32_t*, std::int32_t, void*, void*, void*);
	const premiere::GpuFilter filter(reinterpret_cast<Entry>(bundle().symbol("xGPUFilterEntry")));
	const premiere::GpuInstance instance(filter, effect.values());
	ASSERT_EQ(instance.created, suiteError_NoError);
	expectShade(instance.render(), 1, 0.5, 2e-3f);
#endif
}
