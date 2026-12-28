// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The sample plug-in, loaded from its bundle and driven through its exported entry points.
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"
#include "../minihost/Panels.hpp"
#include "../minihost/Pipl.hpp"
#include "../minihost/Premiere.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <iterator>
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

/*! How the pixels of a frame lie in the layer. */
struct Grid {
	int width{48};
	int height{32};
	double scale{1};
	int firstRow{0};  /*!< The row of the layer that the frame's top row is. */
	int rowStep{1};   /*!< 2 in a field. */

	double x(int column) const { return (column + 0.5) * scale; }
	double y(int row) const { return (firstRow + row * rowStep + 0.5) * scale; }
};

/*! The blur written once more, straight from its description. `radius` is in the pixels of a row. */
PixelF expected(int x, int y, double radius, double edge, double curve, bool hasMatte, const Grid& grid = {})
{
	const int width = grid.width;
	const int height = grid.height;
	const auto texel = [&](int tx, int ty) {
		if (tx < 0 || ty < 0 || tx >= width || ty >= height) {
			return PixelF{};
		}
		return gradient(grid.x(tx), grid.y(ty), 0).premultiplied();
	};
	PixelF sum{};
	double total = 0;
	for (int dy = -4; dy <= 4; ++dy) {
		for (int dx = -4; dx <= 4; ++dx) {
			if (dx * dx + dy * dy > 16) {
				continue;
			}
			const auto step = [&](int d, int rows) { return static_cast<int>(std::round(d * radius / rows / 4)); };
			const double weight = 1 + (edge - 1) * std::pow(std::sqrt(dx * dx + dy * dy) / 4, curve);
			const PixelF color = texel(x + step(dx, 1), y + step(dy, grid.rowStep));
			const auto w = static_cast<float>(weight);
			sum = {sum.r + color.r * w, sum.g + color.g * w, sum.b + color.b * w, sum.a + color.a * w};
			total += weight;
		}
	}
	const auto t = static_cast<float>(total);
	PixelF soft{sum.r / t, sum.g / t, sum.b / t, sum.a / t};
	if (hasMatte) {
		const PixelF own = texel(x, y);
		const float mix = x < 0 || y < 0 || x >= width || y >= height ? 0.0f : static_cast<float>(grid.x(x) / 48);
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
		load({});
	}
	void load(Options options)
	{
		plugin = std::make_unique<Plugin>(entryPoint(Pipl::read(bundle().resource).entryPoint()), std::move(options));
		ASSERT_EQ(plugin->setUp(), PF_Err_NONE) << plugin->message;
	}
	/*! The plug-in leaves After Effects and starts in Premiere Pro. */
	void moveToPremiere()
	{
		ASSERT_EQ(plugin->tearDown(), PF_Err_NONE);
		load(premiere::options());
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
	EXPECT_EQ(pipl.pair("eSVR"), std::pair(13u, 27u));
	EXPECT_EQ(pipl.pair("ePVR"), std::pair(2u, 0u));
	EXPECT_EQ(pipl.entryPoint(), "EffectMain");
}

#if defined(__APPLE__)
TEST_F(Soften, TheWindowsResourceStatesWhatTheMacOneStates)
{
	std::ifstream stream(AEGRIP_SOFTEN_WINDOWS_PIPL, std::ios::binary);
	const std::string bytes{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
	const Pipl windows = Pipl::fromWindows(bytes);
	const Pipl mac = Pipl::read(bundle().resource);
	for (const char* key : {"kind", "eVER", "eINF", "eGLO", "eGL2", "aeFL"}) {
		EXPECT_EQ(windows.number(key), mac.number(key)) << key;
	}
	for (const char* key : {"name", "catg", "eMNA", "eURL"}) {
		EXPECT_EQ(windows.text(key), mac.text(key)) << key;
	}
	for (const char* key : {"ePVR", "eSVR"}) {
		EXPECT_EQ(windows.pair(key), mac.pair(key)) << key;
	}
	EXPECT_EQ(windows.entryPoint(), mac.entryPoint());
	EXPECT_EQ(mac.text("mi64"), mac.text("ma64"));
}
#endif

TEST_F(Soften, TheRegistrationStatesWhatTheResourceStates)
{
	using Register = std::int32_t (*)(void*, void*, void*, const char*, const char*);
	const auto function = reinterpret_cast<Register>(bundle().symbol("PluginDataEntryFunction2"));
	ASSERT_NE(function, nullptr);
	static std::vector<std::string> seen;
	static std::vector<A_long> numbers;
	seen.clear();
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
	EXPECT_EQ(seen, (std::vector<std::string>{pipl.text("name"), pipl.text("eMNA"), pipl.text("catg"), pipl.entryPoint()}));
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
			ASSERT_LT(worst(frame.at(x, y), expected(x, y, 4, 0.2, 1, false, {24, 16, 2})), 2e-5f) << x << "," << y;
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

// ---- the four paths ---------------------------------------------------------------------------------

namespace {

/*! The state the paths are compared with: a moving radius, a matte, and a falloff with two keyframes. */
void animate(const Plugin& plugin, AppliedEffect& effect)
{
	effect.state.layers[kMatte] = matte();
	effect.state.animated[kRadius] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = 4 + seconds * 8; };
	const Arbitrary falloff(plugin, kFalloff);
	PF_ArbitraryH& first = effect.state.values[kFalloff].u.arb_d.value;
	falloff.dispose(first);
	first = falloff.scan("0.1\t1.0");
	effect.state.secondKeys[kFalloff] = falloff.scan("0.9\t2.0");
}

// Half a second into the clip.
constexpr A_long kHalfSecond = 12000;

}  // namespace

TEST_F(Soften, ItsFourPathsAgree)
{
	// The tolerances that `Docs/Plan.md` states. 8 bits hold steps of 1/255, and 16-bit floats 11 bits.
	constexpr float kFloatTolerance = 1e-4f;
	[[maybe_unused]] constexpr float kHalfTolerance = 2e-3f;
	constexpr float kByteTolerance = 0.01f;
	RenderSettings settings;
	settings.time = kHalfSecond;
	// Premiere Pro shows no pixel beside the layer.
	settings.requested = PixelRect{0, 0, 48, 32};
	const bool hasGpu = plugin->setUpGpu();
	Rendered reference;
	{
		AppliedEffect effect(*plugin, layer());
		animate(*plugin, effect);
		reference = effect.render(settings);
		ASSERT_EQ(reference.error, PF_Err_NONE) << reference.message;
		EXPECT_LT(worst(reference.at(20, 15).premultiplied(), expected(20, 15, 8, 0.5, 1.5, true).premultiplied()), 2e-5f);
		if (hasGpu) {
			settings.gpu = true;
			const Rendered onGpu = effect.render(settings);
			ASSERT_TRUE(onGpu.gpu);
			EXPECT_LT(difference(reference, onGpu), kFloatTolerance) << "After Effects on the GPU";
		}
	}
	moveToPremiere();
	AppliedEffect effect(*plugin, layer());
	animate(*plugin, effect);
	premiere::FrameSettings frame;
	frame.time = kHalfSecond;
	EXPECT_EQ(premiere::statedFormats(), (std::vector<PrPixelFormat>{PrPixelFormat_BGRA_4444_32f, PrPixelFormat_BGRA_4444_8u}));
	for (const PrPixelFormat format : {PrPixelFormat_BGRA_4444_32f, PrPixelFormat_BGRA_4444_8u, PrPixelFormat_ARGB_4444_8u}) {
		for (const bool negativeRows : {false, true}) {
			frame.format = format;
			frame.negativeRows = negativeRows;
			const Rendered inSoftware = premiere::render(*premiere::renderCopy(effect), frame);
			ASSERT_EQ(inSoftware.error, PF_Err_NONE) << inSoftware.message;
			if (format == PrPixelFormat_BGRA_4444_32f) {
				EXPECT_LT(difference(reference, inSoftware), kFloatTolerance) << "Premiere Pro in software";
				continue;
			}
			for (std::size_t i = 0; i < reference.pixels.size(); ++i) {
				ASSERT_LT(worst(reference.pixels[i].premultiplied(), inSoftware.pixels[i].premultiplied()), kByteTolerance) << i;
			}
		}
	}
#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
	if (hasGpu) {
		using Entry = std::int32_t (*)(std::uint32_t, std::int32_t*, std::int32_t, void*, void*, void*);
		const auto entry = reinterpret_cast<Entry>(bundle().symbol("xGPUFilterEntry"));
		ASSERT_NE(entry, nullptr);
		const premiere::GpuFilter filter(entry);
		ASSERT_EQ(filter.started, suiteError_NoError);
		const premiere::GpuInstance instance(filter, effect.values());
		ASSERT_EQ(instance.created, suiteError_NoError);
		premiere::GpuSettings gpu;
		gpu.time = premiere::kTicks / 2;
		gpu.clipStart = premiere::kTicks * 10;
		for (const bool half : {false, true}) {
			gpu.half = half;
			const Rendered onGpu = instance.render(gpu);
			ASSERT_EQ(onGpu.error, PF_Err_NONE);
			EXPECT_LT(difference(reference, onGpu), half ? kHalfTolerance : kFloatTolerance) << "Premiere Pro on the GPU";
			ASSERT_EQ(onGpu.checkouts.size(), 1u) << "the matte";
			EXPECT_EQ(onGpu.checkouts[0].index, kMatte);
			EXPECT_EQ(onGpu.checkouts[0].seconds, 10.5) << "a time of the sequence";
		}
	}
#endif
	if (!hasGpu) {
		GTEST_SKIP() << "No Metal device, so the two CPU paths alone agree";
	}
}

TEST_F(Soften, APremiereFieldBlursByTheSameShare)
{
	moveToPremiere();
	AppliedEffect effect(*plugin, layer());
	setRadius(effect, 8);
	const std::shared_ptr<const Scene> copy = premiere::renderCopy(effect);
	for (const PF_Field field : {PF_Field_UPPER, PF_Field_LOWER}) {
		premiere::FrameSettings settings;
		settings.field = field;
		const Rendered frame = premiere::render(*copy, settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		ASSERT_EQ(frame.result, (PixelRect{0, 0, 48, 16}));
		const Grid grid{48, 16, 1, field == PF_Field_LOWER ? 1 : 0, 2};
		for (int y = 0; y < 16; ++y) {
			for (int x = 0; x < 48; ++x) {
				ASSERT_LT(worst(frame.at(x, y).premultiplied(), expected(x, y, 8, 0.2, 1, false, grid).premultiplied()), 2e-5f) << x << "," << y;
			}
		}
		// 8-bit ARGB holds whole frames.
		settings.format = PrPixelFormat_ARGB_4444_8u;
		EXPECT_EQ(premiere::render(*copy, settings).result, (PixelRect{0, 0, 48, 32}));
	}
}

TEST_F(Soften, ADownsampledPremiereFrameBlursByTheSameShare)
{
	moveToPremiere();
	AppliedEffect effect(*plugin, layer());
	setRadius(effect, 8);
	const Grid grid{24, 16, 2};
	const auto check = [&](const Rendered& frame, float tolerance) {
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		ASSERT_EQ(frame.result, (PixelRect{0, 0, 24, 16}));
		for (int y = 0; y < 16; ++y) {
			for (int x = 0; x < 24; ++x) {
				ASSERT_LT(worst(frame.at(x, y).premultiplied(), expected(x, y, 4, 0.2, 1, false, grid).premultiplied()), tolerance) << x << "," << y;
			}
		}
	};
	premiere::FrameSettings settings;
	settings.downsample = 2;
	check(premiere::render(*premiere::renderCopy(effect), settings), 2e-5f);
#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)
	using Entry = std::int32_t (*)(std::uint32_t, std::int32_t*, std::int32_t, void*, void*, void*);
	const premiere::GpuFilter filter(reinterpret_cast<Entry>(bundle().symbol("xGPUFilterEntry")));
	const premiere::GpuInstance instance(filter, effect.values());
	if (instance.created != suiteError_NoError) {
		GTEST_SKIP() << "No Metal device";
	}
	premiere::GpuSettings gpu;
	gpu.downsample = 2;
	check(instance.render(gpu), 1e-4f);
#endif
}

// ---- user interface ---------------------------------------------------------------------------------

TEST_F(Soften, TheCircleOverTheLayerSetsTheRadius)
{
	AppliedEffect effect(*plugin, layer());
	View view;
	view.zoom = 4;
	view.origin = {200, 100};
	Panel panel(effect, view);
	const std::vector<Drawing> drawn = panel.draw();
	const auto ring = std::find_if(drawn.begin(), drawn.end(), [](const Drawing& d) { return d.op == "stroke" && d.closed && d.runs[0].size() > 8 && d.color.red > 0.5f; });
	ASSERT_NE(ring, drawn.end());
	const Place center = panel.fromLayer({24, 16});
	for (const Place& p : ring->runs[0]) {
		ASSERT_NEAR(std::hypot(p.x - center.x, p.y - center.y), 40, 0.01);
	}
	EXPECT_FALSE(panel.click({center.x, center.y + 40}).handled()) << "only the handle takes a click";
	EXPECT_EQ(panel.hover({center.x + 40, center.y}).cursor, PF_Cursor_FINGER_POINTER);
	ASSERT_TRUE(panel.click({center.x + 40, center.y}).drags);
	panel.drag({center.x + 60, center.y});
	panel.drag({center.x, center.y + 20}, true);
	EXPECT_EQ(effect.state.values[kRadius].u.fs_d.value, 5);
	const Rendered frame = effect.render();
	EXPECT_EQ(frame.result, (PixelRect{-5, -5, 53, 37}));
}

TEST_F(Soften, TheCurveInTheEffectControlsPanelSetsTheFalloff)
{
	EXPECT_TRUE(has(plugin->params[kFalloff].ui_flags, PF_PUI_CONTROL));
	AppliedEffect effect(*plugin, layer());
	View view;
	view.window = PF_Window_EFFECT;
	Panel panel(effect, view);
	EXPECT_FALSE(panel.draw(kFalloff).empty());
	const Place corner = panel.row(kFalloff);
	// The plot is 64 high inside a margin of 8. The rim starts at 0.2, and the middle at 0.6.
	const auto at = [&](double x, double weight) { return Place{corner.x + 8 + x * 184, corner.y + 72 - weight * 64}; };
	ASSERT_TRUE(panel.click(at(1, 0.2), 1, PF_Mod_NONE, kFalloff).drags);
	panel.drag(at(1, 0.5), true);
	ASSERT_TRUE(panel.click(at(0.5, 0.75), 1, PF_Mod_NONE, kFalloff).drags);
	panel.drag(at(0.5, 0.875), true);
	Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_LT(worst(frame.at(20, 12).premultiplied(), expected(20, 12, 10, 0.5, 2, false).premultiplied()), 2e-5f);
	// A double click on the rim's handle brings its weight back.
	panel.click(at(1, 0.5), 1, PF_Mod_NONE, kFalloff);
	panel.drag(at(1, 0.5), true);
	EXPECT_TRUE(panel.click(at(1, 0.5), 2, PF_Mod_NONE, kFalloff).handled());
	frame = effect.render();
	EXPECT_LT(worst(frame.at(20, 12).premultiplied(), expected(20, 12, 10, 0.2, 2, false).premultiplied()), 2e-5f);
}

TEST_F(Soften, PremiereProGetsNoControls)
{
	moveToPremiere();
	EXPECT_EQ(plugin->panelEvents, 0);
	EXPECT_FALSE(has(plugin->flags, PF_OutFlag_CUSTOM_UI));
	EXPECT_FALSE(has(plugin->params[kFalloff].ui_flags, PF_PUI_CONTROL));
	EXPECT_TRUE(has(plugin->params[kFalloff].ui_flags, PF_PUI_NO_ECW_UI));
}
