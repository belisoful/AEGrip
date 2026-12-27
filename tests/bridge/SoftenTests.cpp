// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The sample plug-in, loaded from its bundle and driven through its exported entry points.
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"
#include "../minihost/Pipl.hpp"

#include <gtest/gtest.h>

#include <atomic>
#include <cmath>
#include <thread>

using namespace minihost;

namespace {

constexpr int kRadius = 1;
constexpr int kMatte = 2;
constexpr int kFalloff = 3;

const Bundle& bundle()
{
	static const Bundle loaded(AEGRIP_SOFTEN_BUNDLE);
	return loaded;
}

EntryPoint entryPoint(const std::string& name)
{
	using Function = std::int32_t (*)(std::int32_t, void*, void*, void**, void*, void*);
	const auto function = reinterpret_cast<Function>(bundle().symbol(name));
	EXPECT_NE(function, nullptr) << name;
	return function;
}

/*! Straight color with every channel and the alpha in motion. */
PixelF gradient(double x, double y, double)
{
	return {static_cast<float>(x / 48), static_cast<float>(y / 32), static_cast<float>(std::fmod(x + y, 16) / 16), static_cast<float>(0.25 + 0.75 * std::fmod(x * 3 + y, 20) / 20)};
}

Picture layer()
{
	return {48, 32, &gradient};
}

/*! A matte whose alpha rises to the right. */
Picture matte()
{
	return {48, 32, [](double x, double, double) { return PixelF{0, 0, 0, static_cast<float>(x / 48)}; }};
}

/*! The blur written once more, straight from its description. */
PixelF expected(int x, int y, double radius, double edge, double curve, bool hasMatte, int width = 48, int height = 32, int scale = 1)
{
	const auto texel = [&](int tx, int ty) {
		if (tx < 0 || ty < 0 || tx >= width || ty >= height) {
			return PixelF{};
		}
		return gradient((tx + 0.5) * scale, (ty + 0.5) * scale, 0).premultiplied();
	};
	PixelF sum{};
	double total = 0;
	for (int dy = -4; dy <= 4; ++dy) {
		for (int dx = -4; dx <= 4; ++dx) {
			if (dx * dx + dy * dy > 16) {
				continue;
			}
			const auto step = [&](int d) { return static_cast<int>(std::round(d * radius / 4)); };
			const double weight = 1 + (edge - 1) * std::pow(std::sqrt(dx * dx + dy * dy) / 4, curve);
			const PixelF color = texel(x + step(dx), y + step(dy));
			const auto w = static_cast<float>(weight);
			sum = {sum.r + color.r * w, sum.g + color.g * w, sum.b + color.b * w, sum.a + color.a * w};
			total += weight;
		}
	}
	const auto t = static_cast<float>(total);
	PixelF soft{sum.r / t, sum.g / t, sum.b / t, sum.a / t};
	if (hasMatte) {
		const PixelF own = texel(x, y);
		const float mix = x < 0 || y < 0 || x >= width || y >= height ? 0.0f : static_cast<float>((x + 0.5) * scale / 48);
		soft = {own.r + (soft.r - own.r) * mix, own.g + (soft.g - own.g) * mix, own.b + (soft.b - own.b) * mix, own.a + (soft.a - own.a) * mix};
	}
	return soft.a > 0 ? PixelF{soft.r / soft.a, soft.g / soft.a, soft.b / soft.a, soft.a} : PixelF{};
}

float worst(const PixelF& a, const PixelF& b)
{
	return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
}

/*! The largest difference where both show something. A pixel with little alpha has little color. */
float difference(const Rendered& a, const Rendered& b, float leastAlpha = 0.05f)
{
	EXPECT_EQ(a.result, b.result);
	float out = a.pixels.size() == b.pixels.size() ? 0.0f : 1.0f;
	for (std::size_t i = 0; i < std::min(a.pixels.size(), b.pixels.size()); ++i) {
		out = std::max(out, a.pixels[i].a < leastAlpha ? std::abs(a.pixels[i].a - b.pixels[i].a) : worst(a.pixels[i], b.pixels[i]));
	}
	return out;
}

class Soften : public ::testing::Test {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		plugin = std::make_unique<Plugin>(entryPoint(Pipl::read(bundle().resource).text("ma64")));
		ASSERT_EQ(plugin->setUp(), PF_Err_NONE) << plugin->message;
	}
	void TearDown() override
	{
		EXPECT_EQ(plugin->tearDown(), PF_Err_NONE);
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
	}
	void setRadius(AppliedEffect& effect, double radius)
	{
		effect.state.values[kRadius].u.fs_d.value = radius;
	}

	std::unique_ptr<Plugin> plugin;

private:
	std::size_t handles_{0};
};

}  // namespace

TEST_F(Soften, TheResourceStatesWhatTheRunningEffectStates)
{
	const Pipl pipl = Pipl::read(bundle().resource);
	EXPECT_EQ(pipl.number("kind"), static_cast<std::uint32_t>('eFKT'));
	EXPECT_EQ(pipl.text("name"), "Soften");
	EXPECT_EQ(pipl.text("catg"), "AEGrip Samples");
	EXPECT_EQ(pipl.text("eMNA"), "BELI AEGrip Soften");
	EXPECT_EQ(pipl.number("eGLO"), static_cast<std::uint32_t>(plugin->flags));
	EXPECT_EQ(pipl.number("eGL2"), static_cast<std::uint32_t>(plugin->flags2));
	EXPECT_EQ(pipl.number("eVER"), plugin->version);
	EXPECT_EQ(pipl.number("eSVR"), 13u << 16 | 27u);
	EXPECT_EQ(pipl.text("mi64"), pipl.text("ma64"));
}

TEST_F(Soften, TheRegistrationStatesWhatTheResourceStates)
{
	using Register = std::int32_t (*)(void*, void*, void*, const char*, const char*);
	const auto function = reinterpret_cast<Register>(bundle().symbol("PluginDataEntryFunction2"));
	ASSERT_NE(function, nullptr);
	static std::vector<std::string> seen;
	static std::vector<A_long> numbers;
	const PF_PluginDataCB2 callback = [](PF_PluginDataPtr, const A_u_char* name, const A_u_char* match, const A_u_char* category, const A_u_char* entry, A_long kind, A_long major, A_long minor,
	                                     A_long reserved, const A_u_char*) -> A_Err {
		for (const A_u_char* text : {name, match, category, entry}) {
			seen.emplace_back(reinterpret_cast<const char*>(text));
		}
		numbers = {kind, major, minor, reserved};
		return A_Err_NONE;
	};
	ASSERT_EQ(function(nullptr, reinterpret_cast<void*>(callback), nullptr, "After Effects", "22.0"), 0);
	const Pipl pipl = Pipl::read(bundle().resource);
	EXPECT_EQ(seen, (std::vector<std::string>{pipl.text("name"), pipl.text("eMNA"), pipl.text("catg"), pipl.text("ma64")}));
	EXPECT_EQ(numbers, (std::vector<A_long>{static_cast<A_long>(pipl.number("kind")), 13, 27, static_cast<A_long>(pipl.number("aeFL"))}));
}

TEST_F(Soften, TheParametersReachTheHost)
{
	ASSERT_EQ(plugin->params.size(), 4u);
	EXPECT_EQ(plugin->params[kRadius].param_type, PF_Param_FLOAT_SLIDER);
	EXPECT_EQ(plugin->params[kRadius].u.fs_d.dephault, 10.0f);
	EXPECT_EQ(plugin->params[kMatte].param_type, PF_Param_LAYER);
	EXPECT_EQ(plugin->params[kFalloff].param_type, PF_Param_ARBITRARY_DATA);
}

TEST_F(Soften, EveryDepthRendersTheBlur)
{
	AppliedEffect effect(*plugin, layer());
	for (const bool hasMatte : {false, true}) {
		if (hasMatte) {
			effect.state.layers[kMatte] = matte();
		}
		for (const int bits : {8, 16, 32}) {
			RenderSettings settings;
			settings.bits = bits;
			settings.margin = bits == 16 ? 3 : 0;
			const Rendered frame = effect.render(settings);
			ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
			EXPECT_EQ(frame.result, (PixelRect{-10, -10, 58, 42})) << "the blur reaches past the layer by its radius";
			const float tolerance = bits == 8 ? 0.01f : bits == 16 ? 1e-4f : 2e-5f;
			for (int y = frame.result.top; y < frame.result.bottom; ++y) {
				for (int x = frame.result.left; x < frame.result.right; ++x) {
					// Straight color at low alpha is coarse in an integer format. Its premultiplied form is not.
					const PixelF wanted = expected(x, y, 10, 0.2, 1, hasMatte).premultiplied();
					ASSERT_LT(worst(frame.at(x, y).premultiplied(), wanted), tolerance) << bits << " bits at " << x << "," << y;
				}
			}
		}
	}
}

TEST_F(Soften, AGpuFrameMatchesTheCpuFrame)
{
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No Metal device";
	}
	AppliedEffect effect(*plugin, layer());
	effect.state.layers[kMatte] = matte();
	for (const int margin : {0, 5}) {
		RenderSettings settings;
		settings.margin = margin;
		const Rendered onCpu = effect.render(settings);
		settings.gpu = true;
		const Rendered onGpu = effect.render(settings);
		ASSERT_EQ(onGpu.error, PF_Err_NONE) << onGpu.message;
		EXPECT_TRUE(onGpu.gpu);
		EXPECT_FALSE(onCpu.gpu);
		EXPECT_LT(difference(onCpu, onGpu), 1e-4f);
	}
}

TEST_F(Soften, ThreadsRenderTheSameFrames)
{
	const bool gpu = plugin->setUpGpu();
	AppliedEffect effect(*plugin, layer());
	effect.state.layers[kMatte] = matte();
	effect.state.animated[kRadius] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = 2 + seconds * 6; };
	const auto settingsOf = [gpu](int job) {
		RenderSettings settings;
		settings.time = job * 6006;
		settings.bits = job % 3 == 0 ? 8 : job % 3 == 1 ? 16 : 32;
		settings.gpu = gpu && settings.bits == 32 && job % 2 == 0;
		return settings;
	};
	constexpr int kJobs = 12;
	const std::shared_ptr<const Scene> scene = effect.scene();
	std::vector<Rendered> alone;
	for (int job = 0; job < kJobs; ++job) {
		alone.push_back(scene->render(settingsOf(job)));
		ASSERT_EQ(alone.back().error, PF_Err_NONE) << alone.back().message;
	}
	EXPECT_FALSE(alone[2] == alone[8]) << "the radius moves";
	std::vector<Rendered> together(kJobs);
	std::atomic<int> next{0};
	std::vector<std::thread> threads;
	for (int thread = 0; thread < 4; ++thread) {
		threads.emplace_back([&] {
			for (int job = next++; job < kJobs; job = next++) {
				together[static_cast<std::size_t>(job)] = scene->render(settingsOf(job));
			}
		});
	}
	// The user goes on working beside the renders.
	for (int i = 0; i < 20; ++i) {
		setRadius(effect, i);
		effect.save();
		effect.scene();
	}
	for (std::thread& thread : threads) {
		thread.join();
	}
	for (std::size_t job = 0; job < kJobs; ++job) {
		EXPECT_TRUE(alone[job] == together[job]) << "frame " << job;
	}
}

TEST_F(Soften, ADownsampledFrameBlursByTheSameShare)
{
	AppliedEffect effect(*plugin, layer());
	setRadius(effect, 8);
	RenderSettings settings;
	settings.downsampleX = settings.downsampleY = 2;
	const Rendered frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.result, (PixelRect{-4, -4, 28, 20}));
	for (int y = 0; y < 16; ++y) {
		for (int x = 0; x < 24; ++x) {
			ASSERT_LT(worst(frame.at(x, y), expected(x, y, 4, 0.2, 1, false, 24, 16, 2)), 2e-5f) << x << "," << y;
		}
	}
}

TEST_F(Soften, APartOfTheFrameIsTheSameAsInTheWhole)
{
	AppliedEffect effect(*plugin, layer());
	effect.state.layers[kMatte] = matte();
	const std::shared_ptr<const Scene> scene = effect.scene();
	const Rendered whole = scene->render();
	RenderSettings settings;
	settings.requested = PixelRect{-6, 3, 21, 17};
	const Rendered part = scene->render(settings);
	EXPECT_EQ(part.result, *settings.requested);
	EXPECT_EQ(part.largest, whole.largest) << "the largest result does not follow the request";
	ASSERT_EQ(part.checkouts.size(), 2u);
	EXPECT_EQ(part.checkouts[0].asked, (PixelRect{-16, -7, 31, 27}));
	EXPECT_EQ(part.checkouts[1].asked, *settings.requested);
	for (int y = 3; y < 17; ++y) {
		for (int x = -6; x < 21; ++x) {
			ASSERT_LT(worst(part.at(x, y), whole.at(x, y)), 1e-6f) << x << "," << y;
		}
	}
	settings.requested = PixelRect{500, 500, 600, 600};
	EXPECT_TRUE(scene->render(settings).result.empty());
}

TEST_F(Soften, TheFalloffMovesBetweenItsKeyframes)
{
	AppliedEffect effect(*plugin, layer());
	const Arbitrary falloff(*plugin, kFalloff);
	PF_ArbitraryH& first = effect.state.values[kFalloff].u.arb_d.value;
	falloff.dispose(first);
	first = falloff.scan("0.0\t1.0");
	effect.state.secondKeys[kFalloff] = falloff.scan("1.0\t3.0");
	ASSERT_NE(first, nullptr);
	RenderSettings settings;
	settings.time = 12000;
	const Rendered frame = effect.render(settings);
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(20, 15), expected(20, 15, 10, 0.5, 2, false)), 2e-5f) << "half way between the keyframes";

	const PF_ArbitraryH copy = falloff.unflatten(falloff.flatten(first));
	EXPECT_EQ(falloff.compare(first, copy), PF_ArbCompare_EQUAL);
	EXPECT_EQ(falloff.compare(first, effect.state.secondKeys[kFalloff]), PF_ArbCompare_NOT_EQUAL);
	EXPECT_EQ(falloff.print(copy), "0\t1");
	falloff.dispose(copy);
	EXPECT_EQ(falloff.scan("2.0\t1.0"), nullptr) << "an edge above 1";
}

TEST_F(Soften, ACancelledRenderStopsWithoutAMessage)
{
	AppliedEffect effect(*plugin, layer());
	const std::shared_ptr<const Scene> scene = effect.scene();
	RenderSettings settings;
	settings.cancelAfter = 0;
	const Rendered frame = scene->render(settings);
	EXPECT_EQ(frame.error, PF_Interrupt_CANCEL);
	EXPECT_EQ(frame.message, "");
	settings.cancelAfter = -1;
	EXPECT_EQ(scene->render(settings).error, PF_Err_NONE);
}

TEST_F(Soften, TheAboutTextNamesTheEffect)
{
	EXPECT_EQ(plugin->send(PF_Cmd_ABOUT), PF_Err_NONE);
	EXPECT_EQ(plugin->message, "Soften 0.1\rBlurs a layer. The alpha of a matte layer sets how much.");
}
