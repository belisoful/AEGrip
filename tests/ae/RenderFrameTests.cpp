// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Sample.hpp"

#include <aegrip/ae/effect/FrameKernel.hpp>
#include <aegrip/ae/effect/FrameStage.hpp>
#include <aegrip/ae/effect/RenderFrame.hpp>
#include <aegrip/core/Curve.hpp>
#include <aegrip/gpu/KernelCpu.hpp>

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#include <aegrip/gpu/MetalKernelBackend.hpp>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <limits>
#include <thread>

AEGRIP_DECLARE_KERNEL(GripInspect);
AEGRIP_DECLARE_KERNEL(GripTrail);
AEGRIP_DECLARE_KERNEL(GripCurves);

using namespace sample;

namespace {

constexpr PixelFormat kFormats[] = {PixelFormat::Argb8, PixelFormat::Argb16, PixelFormat::Argb32f, PixelFormat::Bgra8, PixelFormat::Bgra16f, PixelFormat::Bgra32f};

class Threads final : public ThreadingService {
public:
	unsigned cpuCount() override { return 3; }
	Error parallelFor(unsigned count, const std::function<void(unsigned, unsigned)>& work) override
	{
		std::atomic<unsigned> next{0};
		std::vector<std::thread> pool;
		for (int i = 0; i < 3; ++i) {
			pool.emplace_back([&]() {
				for (unsigned index = next++; index < count; index = next++) {
					work(index, count);
				}
			});
		}
		for (std::thread& thread : pool) {
			thread.join();
		}
		return Error::none();
	}
	bool isSpawnedThread() override { return false; }
};

/*! Memory a host owns, with padding after each row. */
struct World {
	Bytes bytes;
	HostPixels pixels;

	World(PixelFormat format, const PixelRect& bounds, RowOrder rows = RowOrder::TopFirst, std::size_t padding = 16)
	{
		const std::size_t rowBytes = pixelBytesOf(format) * static_cast<std::size_t>(bounds.width()) + padding;
		bytes.assign(rowBytes * static_cast<std::size_t>(bounds.height()), 0xA5);
		pixels.format = format;
		pixels.bounds = bounds;
		pixels.data = bytes.data();
		pixels.rowBytes = static_cast<std::ptrdiff_t>(rowBytes);
		pixels.rows = rows;
	}
	World(World&&) = default;
	World& operator=(World&&) = default;
	std::uint8_t* pixel(int x, int y)
	{
		const PixelRect& b = pixels.bounds;
		const int row = pixels.rows == RowOrder::TopFirst ? y - b.top : b.bottom - 1 - y;
		return bytes.data() + row * pixels.rowBytes + (x - b.left) * static_cast<std::ptrdiff_t>(pixelBytesOf(pixels.format));
	}
};

class TestHost final : public RenderHost {
public:
	explicit TestHost(World& output) : output_(output) {}
	const HostProfile& profile() const noexcept override { return profile_; }
	Result<HostPixels> layer(const LayerCheckout& checkout) override
	{
		asked.push_back(checkout.request.number);
		return layers.at(checkout.request.number)->pixels;
	}
	Result<HostPixels> output() override { return output_.pixels; }
	ThreadingService& threading() override { return threads_; }
	bool aborted() override { return abort; }

	std::map<int, World*> layers;
	std::vector<int> asked;
	std::atomic<bool> abort{false};

private:
	World& output_;
	HostProfile profile_{afterEffects()};
	Threads threads_;
};

/*! An effect whose pre-render and render are a test's. */
struct Rendered : Everything {
	std::function<Error(const RenderFrame&)> work;
	Error render(const RenderFrame& frame) const override { return work ? work(frame) : Effect::render(frame); }
};

constexpr PixelRect kLayer{0, 0, 200, 100};
constexpr PixelRect kPart{50, 20, 90, 50};

/*! Pre-renders and renders the part, the way the bridge does. */
Error render(TestHost& host, std::function<Error(const RenderFrame&)> work, std::function<Error(const Everything&, PreRender&)> pre = {}, bool matte = true, Point2D downsample = {1, 1})
{
	auto effect = std::make_unique<Rendered>();
	effect->work = std::move(work);
	effect->pre = std::move(pre);
	std::vector<Error> problems;
	const std::shared_ptr<const EffectDeclaration> declaration = EffectDeclaration::make(std::move(effect), problems);
	const Instance instance = Instance::create(declaration->descriptor().sequenceType);
	RenderInfo info;
	info.requested = kPart;
	info.layerWidth = kLayer.right;
	info.layerHeight = kLayer.bottom;
	info.downsample = downsample;
	TableHost before(afterEffects());
	before.matteConnected = matte;
	const auto snapshot = PreRender::run(*declaration, instance, info, before);
	EXPECT_TRUE(snapshot.ok());
	return RenderFrame::run(*declaration, *snapshot.value(), host);
}

/*! A color that names its place. */
PixelF colorAt(int x, int y)
{
	return {static_cast<float>(x) / 255.0f, static_cast<float>(y) / 255.0f, 1.0f, static_cast<float>(x + y) / 510.0f};
}

PixelF stored(World& world, int x, int y)
{
	const PixelFormat format = world.pixels.format;
	const auto channel = [&](std::size_t c) { return readComponent(world.pixel(x, y), depthOf(format), channelIndex(channelOrderOf(format), c)); };
	return {channel(0), channel(1), channel(2), channel(3)};
}

/*! A world of colors that name their places. */
World colored(PixelFormat format, const PixelRect& bounds, RowOrder rows = RowOrder::TopFirst)
{
	World world(format, bounds, rows);
	for (int y = bounds.top; y < bounds.bottom; ++y) {
		for (int x = bounds.left; x < bounds.right; ++x) {
			const PixelF color = colorAt(x, y);
			const float channels[4] = {color.r, color.g, color.b, color.a};
			for (std::size_t c = 0; c < 4; ++c) {
				writeComponent(world.pixel(x, y), depthOf(format), channelIndex(channelOrderOf(format), c), channels[c]);
			}
		}
	}
	return world;
}

void expectNear(const PixelF& a, const PixelF& b, float tolerance, const std::string& what = {})
{
	EXPECT_NEAR(a.r, b.r, tolerance) << what;
	EXPECT_NEAR(a.g, b.g, tolerance) << what;
	EXPECT_NEAR(a.b, b.b, tolerance) << what;
	EXPECT_NEAR(a.a, b.a, tolerance) << what;
}

/*! Half a step of the format, or the error of a 16-bit float near 1. */
float toleranceOf(PixelFormat format)
{
	return depthOf(format) == BitDepth::UInt8 ? 0.5f / 255.0f + 1e-6f : 5e-4f;
}

/*! The developer message of a render that misuses the API. */
std::string misuseOf(TestHost& host, std::function<Error(const RenderFrame&)> work)
{
	try {
		(void)render(host, std::move(work));
	} catch (const AEGripException& failure) {
		return failure.error().developerMessage();
	}
	return "nothing thrown";
}

}  // namespace

TEST(RenderFrame, WritesTheBytesAdobeDocuments)
{
	World input(PixelFormat::Argb8, kLayer);
	const auto bytesOf = [&](PixelFormat format) {
		World out(format, kPart);
		TestHost host(out);
		host.layers[1] = &input;
		EXPECT_TRUE(render(host, [](const RenderFrame& frame) { return frame.forEachPixel([](int, int) { return PixelF{1, 0.5f, 0, 1}; }); }).ok());
		return Bytes(out.pixel(60, 30), out.pixel(61, 30));
	};
	EXPECT_EQ(bytesOf(PixelFormat::Argb8), (Bytes{255, 255, 128, 0}));
	EXPECT_EQ(bytesOf(PixelFormat::Bgra8), (Bytes{0, 128, 255, 255}));
	const auto as = [&]<typename T>(PixelFormat format, T) {
		std::array<T, 4> out{};
		const Bytes bytes = bytesOf(format);
		EXPECT_EQ(bytes.size(), sizeof out);
		std::memcpy(out.data(), bytes.data(), sizeof out);
		return out;
	};
	EXPECT_EQ(as(PixelFormat::Argb16, std::uint16_t{}), (std::array<std::uint16_t, 4>{32768, 32768, 16384, 0}));
	EXPECT_EQ(as(PixelFormat::Bgra16f, std::uint16_t{}), (std::array<std::uint16_t, 4>{0, 0x3800, 0x3C00, 0x3C00}));
	EXPECT_EQ(as(PixelFormat::Argb32f, float{}), (std::array<float, 4>{1, 1, 0.5f, 0}));
	EXPECT_EQ(as(PixelFormat::Bgra32f, float{}), (std::array<float, 4>{0, 0.5f, 1, 1}));
}

TEST(RenderFrame, CopiesTheInputByDefaultInEveryFormatAndRowOrder)
{
	for (const PixelFormat format : kFormats) {
		for (const RowOrder rows : {RowOrder::TopFirst, RowOrder::BottomFirst}) {
			World input = colored(format, kLayer, rows);
			// The output holds more than the render has to write.
			const PixelRect larger = kPart.grownBy(3);
			World out(format, larger, rows);
			TestHost host(out);
			host.layers[1] = &input;
			ASSERT_TRUE(render(host, {}).ok());
			for (int y = larger.top; y < larger.bottom; ++y) {
				for (int x = larger.left; x < larger.right; ++x) {
					if (kPart.contains({x, y, x + 1, y + 1})) {
						ASSERT_EQ(std::memcmp(out.pixel(x, y), input.pixel(x, y), pixelBytesOf(format)), 0) << toString(format) << " at " << x << "," << y;
					} else {
						ASSERT_EQ(*out.pixel(x, y), 0xA5) << toString(format) << " at " << x << "," << y;
					}
				}
			}
			EXPECT_EQ(out.bytes.back(), 0xA5) << "the padding changed";
		}
	}
}

TEST(RenderFrame, EachPixelArrivesAsFloatsWithItsPlace)
{
	for (const PixelFormat format : kFormats) {
		World input = colored(format, kLayer);
		World out(format, kPart);
		TestHost host(out);
		host.layers[1] = &input;
		const Error error = render(host, [](const RenderFrame& frame) {
			return frame.forEachPixel(Effect::kInput, [](PixelF color, int x, int y) { return PixelF{color.b, color.r, static_cast<float>(x - y) / 255.0f, color.a}; });
		});
		ASSERT_TRUE(error.ok());
		const PixelF source = colorAt(70, 33);
		expectNear(stored(out, 70, 33), {source.b, source.r, 37.0f / 255.0f, source.a}, 2 * toleranceOf(format), std::string(toString(format)));
	}
}

TEST(RenderFrame, AnIntegerFormatClampsAndAFloatFormatDoesNot)
{
	World input(PixelFormat::Argb8, kLayer);
	const float nan = std::numeric_limits<float>::quiet_NaN();
	for (const PixelFormat format : {PixelFormat::Argb8, PixelFormat::Argb16, PixelFormat::Argb32f}) {
		World out(format, kPart);
		TestHost host(out);
		host.layers[1] = &input;
		ASSERT_TRUE(render(host, [&](const RenderFrame& frame) { return frame.forEachPixel([&](int x, int) { return PixelF{x == 60 ? nan : 4.0f, -1, 0.25f, 1}; }); }).ok());
		const PixelF color = stored(out, 61, 30);
		if (format == PixelFormat::Argb32f) {
			EXPECT_EQ(color, (PixelF{4, -1, 0.25f, 1}));
		} else {
			expectNear(color, {1, 0, 0.25f, 1}, toleranceOf(format));
			EXPECT_EQ(stored(out, 60, 30).r, 0);
		}
	}
}

TEST(RenderFrame, EveryIntegerValueSurvivesTheWayThroughFloats)
{
	// 32769 values of a 16-bit channel in a strip as wide as the layer.
	World input(PixelFormat::Argb16, kLayer);
	for (int i = 0; i <= 32768; ++i) {
		const std::uint16_t value = static_cast<std::uint16_t>(i);
		std::memcpy(input.pixel((i / 4) % 200, i / 800) + 2 * (i % 4), &value, 2);
	}
	World out(PixelFormat::Argb16, kPart.unite(kLayer));
	TestHost host(out);
	host.layers[1] = &input;
	ASSERT_TRUE(render(host, [](const RenderFrame& frame) {
		std::vector<PixelF> row(200);
		for (int y = 0; y < 41; ++y) {
			frame.layer(Effect::kInput).readRow(0, y, row);
			frame.output().writeRow(0, y, row);
		}
		return Error::none();
	}).ok());
	EXPECT_EQ(std::memcmp(out.bytes.data(), input.bytes.data(), 200 * 8 * 40), 0);
	EXPECT_EQ(std::memcmp(out.pixel(192, 40), input.pixel(192, 40), 2), 0);
}

TEST(RenderFrame, ReadsTransparentBlackOutsideALayerAndWithoutOne)
{
	World input = colored(PixelFormat::Argb32f, kLayer);
	World out(PixelFormat::Argb32f, kPart);
	TestHost host(out);
	host.layers[1] = &input;
	const auto pre = [](const Everything& effect, PreRender& request) {
		request.request(Effect::kInput, request.requested());
		request.request(Everything::kMatte, effect.matte, request.requested());
		request.resultFrom(Effect::kInput);
		return Error::none();
	};
	const Error error = render(host, [](const RenderFrame& frame) {
		const FrameImage& source = frame.layer(Effect::kInput);
		EXPECT_EQ(source.at(-1, 5), PixelF{});
		EXPECT_EQ(source.at(5, 100), PixelF{});
		EXPECT_EQ(source.at(199, 99), colorAt(199, 99));
		std::vector<PixelF> row(6, PixelF{9, 9, 9, 9});
		source.readRow(-3, 7, row);
		EXPECT_EQ(row[2], PixelF{});
		EXPECT_EQ(row[3], colorAt(0, 7));
		source.readRow(197, 7, row);
		EXPECT_EQ(row[2], colorAt(199, 7));
		EXPECT_EQ(row[3], PixelF{});
		EXPECT_TRUE(frame.layer(Everything::kMatte).empty());
		EXPECT_EQ(frame.layer(Everything::kMatte).at(60, 30), PixelF{});
		EXPECT_EQ(frame.layer(Everything::kMatte).sample(60, 30), PixelF{});
		EXPECT_FALSE(frame.kernelImage(Everything::kMatte).connected);
		return frame.copy(Everything::kMatte);
	}, pre, false);
	ASSERT_TRUE(error.ok()) << error.describe();
	EXPECT_EQ(host.asked, std::vector<int>{1});
	EXPECT_EQ(stored(out, 60, 30), PixelF{});
}

TEST(RenderFrame, ASampleBlendsByAlpha)
{
	World input(PixelFormat::Argb32f, kLayer);
	std::fill(input.bytes.begin(), input.bytes.end(), std::uint8_t{0});
	const auto put = [&](int x, int y, const PixelF& c) {
		const float argb[4] = {c.a, c.r, c.g, c.b};
		std::memcpy(input.pixel(x, y), argb, sizeof argb);
	};
	put(10, 10, {1, 0, 0, 1});
	put(11, 10, {0, 1, 0, 0});  // its color counts for nothing
	put(0, 0, {0, 0, 1, 1});
	World out(PixelFormat::Argb32f, kPart);
	TestHost host(out);
	host.layers[1] = &input;
	ASSERT_TRUE(render(host, [](const RenderFrame& frame) {
		const FrameImage& source = frame.layer(Effect::kInput);
		EXPECT_EQ(source.sample(10.5, 10.5), (PixelF{1, 0, 0, 1}));
		expectNear(source.sample(11, 10.5), {1, 0, 0, 0.5f}, 1e-6f, "between two pixels");
		expectNear(source.sample(10.5, 11), {1, 0, 0, 0.5f}, 1e-6f, "between two rows");
		expectNear(source.sample(0, 0), {0, 0, 1, 0.25f}, 1e-6f, "at the corner of the layer");
		EXPECT_EQ(source.sample(-40, 5), PixelF{});
		EXPECT_EQ(source.sample(std::numeric_limits<double>::quiet_NaN(), 5), PixelF{});
		return Error::none();
	}).ok());
}

TEST(RenderFrame, StopsWhenTheHostCancelsAndPassesFailuresOn)
{
	World input = colored(PixelFormat::Argb8, kLayer);
	World out(PixelFormat::Argb8, kPart);
	TestHost host(out);
	host.layers[1] = &input;
	EXPECT_EQ(misuseOf(host, [](const RenderFrame& frame) {
		return frame.forEachPixel([&](int, int y) { return frame.layer(LayerRequest{y == 40 ? 7 : 1}).at(0, 0); });
	}), "render reads the layer request 7, which preRender did not make");
	host.abort = true;
	EXPECT_TRUE(render(host, {}).isCancellation());
}

TEST(RenderFrame, RefusesPixelsItCannotUse)
{
	World input = colored(PixelFormat::Argb8, kLayer);
	World out(PixelFormat::Argb8, kPart);
	const auto codeWith = [&](const std::function<void(HostPixels&, HostPixels&)>& change) {
		const HostPixels keptInput = input.pixels;
		const HostPixels keptOutput = out.pixels;
		change(input.pixels, out.pixels);
		TestHost host(out);
		host.layers[1] = &input;
		const Error error = render(host, {});
		input.pixels = keptInput;
		out.pixels = keptOutput;
		return error.code();
	};
	EXPECT_EQ(codeWith([](HostPixels&, HostPixels&) {}), ErrorCode::None);
	EXPECT_EQ(codeWith([](HostPixels&, HostPixels& o) { o.data = nullptr; }), ErrorCode::HostCall);
	EXPECT_EQ(codeWith([](HostPixels& i, HostPixels&) { i.rowBytes = 40; }), ErrorCode::HostCall);
	EXPECT_EQ(codeWith([](HostPixels& i, HostPixels&) { i.api = GpuApi::Metal; }), ErrorCode::HostCall);
	EXPECT_EQ(codeWith([](HostPixels&, HostPixels& o) { o.api = GpuApi::Metal; o.rows = RowOrder::BottomFirst; }), ErrorCode::HostCall);
	// An output outside the result needs no render. The layers are fetched first, as After Effects asks.
	EXPECT_EQ(codeWith([](HostPixels&, HostPixels& o) { o.bounds = {0, 0, 10, 10}; }), ErrorCode::None);
	EXPECT_EQ(codeWith([](HostPixels& i, HostPixels& o) { o.bounds = {0, 0, 10, 10}; i.data = nullptr; }), ErrorCode::HostCall);
}

namespace {

// GripInspect's MODE and its values: the place of each pixel, and first minus second.
constexpr ParameterId kMode = 9;
constexpr int kPosition = 1;
constexpr int kDifference = 3;

struct Kernel {
	KernelRecord record{kernelRecordFor(AEGRIP_KERNEL(GripInspect))};
	KernelMetadata metadata;
	KernelLayout layout;
	KernelBindingPlan plan;
	KernelDispatch dispatch;

	Kernel(GpuApi api, int mode)
	{
		EXPECT_TRUE(KernelMetadata::scan(record.slangSource, metadata).ok());
		for (const KernelImplementation& candidate : record.implementations) {
			if (candidate.api == api) {
				dispatch.implementation = &candidate;
			}
		}
		EXPECT_TRUE(KernelLayout::parse(dispatch.implementation->layoutJson, layout).ok());
		EXPECT_TRUE(KernelBindingPlan::resolve(layout, metadata, plan).ok());
		dispatch.layout = &layout;
		dispatch.plan = &plan;
		dispatch.cacheKey = "aegrip.frame";
		dispatch.uniforms = packKernelUniforms(layout, plan, {{kMode, Value(mode)}}, 1);
		dispatch.constants = packKernelConstants(plan, {{kMode, Value(mode)}}, 1);
	}
};

/*! Requests more of the input than the output takes, as a blur does. */
Error requestWider(const Everything&, PreRender& pre)
{
	pre.request(Effect::kInput, pre.requested().grownBy(4));
	pre.setResult(pre.requested(), kLayer);
	return Error::none();
}

}  // namespace

TEST(RenderFrame, AKernelSeesTheLayerWithYUp)
{
	for (const PixelFormat format : {PixelFormat::Argb32f, PixelFormat::Bgra32f}) {
		for (const RowOrder rows : {RowOrder::TopFirst, RowOrder::BottomFirst}) {
			World input = colored(format, kPart.grownBy(4), rows);
			World out(format, kPart, rows);
			TestHost host(out);
			host.layers[1] = &input;
			const auto run = [&](int mode) {
				return render(host, [mode](const RenderFrame& frame) {
					Kernel kernel(GpuApi::None, mode);
					frame.bind(kernel.dispatch);
					EXPECT_EQ(kernelImageBounds(kernel.dispatch), (RectI{0, 0, 200, 100}));
					return KernelEngine::shared().run(kernel.dispatch);
				}, requestWider, true, {0.5, 0.25});
			};
			ASSERT_TRUE(run(kPosition).ok());
			// The pixel (60, 30) from the top is the pixel (60, 69) from the bottom of 100 rows.
			EXPECT_EQ(stored(out, 60, 30), (PixelF{60.5f, 69.5f, 0.5f, 0.25f}));
			// The second image is missing, so the difference is the input itself.
			ASSERT_TRUE(run(kDifference).ok());
			expectNear(stored(out, 60, 30), colorAt(60, 30), 1e-6f, std::string(toString(format)));
		}
	}
}

TEST(FrameKernel, GivesTheKernelItsValuesInTheFramesPixels)
{
	// The kernel's center, declared as a place in the image.
	EmbeddedKernel embedded = AEGRIP_KERNEL(GripInspect);
	std::string source(reinterpret_cast<const char*>(embedded.slangSource), embedded.slangLength);
	const std::string plain = R"(key: "center")";
	source.replace(source.find(plain), plain.size(), R"(key: "center", pixelUnits: true)");
	embedded.slangSource = reinterpret_cast<const unsigned char*>(source.data());
	embedded.slangLength = source.size();
	const FrameKernel kernel(embedded);
	EXPECT_TRUE(kernel.runsOn(GpuApi::None));
	EXPECT_FALSE(kernel.runsOn(GpuApi::Cuda));

	World input = colored(PixelFormat::Argb32f, kLayer);
	World out(PixelFormat::Argb32f, kPart);
	TestHost host(out);
	host.layers[1] = &input;
	const auto run = [&](int mode) {
		const Error error = render(host, [&](const RenderFrame& frame) {
			return kernel.run(frame, {{"radius", 8.0}, {"gain", 2.0}, {"center", Point2D{30, 10}}, {"invert", true}, {"count", 6}, {"level", 0.5}, {"small", 1}, {"byte", 2}, {"MODE", mode}, {"TAPS", 4}, {"FILL", 0.0}});
		}, {}, true, {0.5, 0.5});
		EXPECT_TRUE(error.ok()) << error.describe();
		return stored(out, 60, 30);
	};
	EXPECT_EQ(run(0), (PixelF{4, 2, 2, 1})) << "a length follows the frame's scale";
	EXPECT_EQ(run(4), (PixelF{30, 90, 1, 6})) << "a point is in the frame's pixels already, and y counts up";

	EXPECT_EQ(misuseOf(host, [&](const RenderFrame& frame) { return kernel.run(frame, {{"radios", 8.0}}); }), "the kernel has no key radios");
	EXPECT_EQ(misuseOf(host, [&](const RenderFrame& frame) { return kernel.run(frame, {{"radius", 8.0}}); }), "the kernel gets no value for gain");
}

namespace {

Error requestBoth(const Everything&, PreRender& pre)
{
	pre.request(Everything::kSource, kLayer);
	pre.request(Everything::kMatte, kLayer);
	pre.setResult(pre.requested(), kLayer);
	return Error::none();
}

/*! A color without a place. */
World filled(PixelFormat format, const PixelF& color)
{
	World world(format, kLayer);
	const float channels[4] = {color.r, color.g, color.b, color.a};
	for (int y = kLayer.top; y < kLayer.bottom; ++y) {
		for (int x = kLayer.left; x < kLayer.right; ++x) {
			for (std::size_t c = 0; c < 4; ++c) {
				writeComponent(world.pixel(x, y), depthOf(format), channelIndex(channelOrderOf(format), c), channels[c]);
			}
		}
	}
	return world;
}

/*! Renders the part from two layers on the CPU, checks that a GPU gives the same, and returns the CPU's. */
World onEachDevice(World& source, World& matte, const std::function<Error(const RenderFrame&)>& work, const std::function<Error(const Everything&, PreRender&)>& pre = requestBoth)
{
	const PixelFormat format = source.pixels.format;
	World onCpu(format, kPart);
	const auto run = [&](World& out) {
		TestHost host(out);
		host.layers[1] = &source;
		host.layers[2] = &matte;
		const Error error = render(host, work, pre);
		EXPECT_TRUE(error.ok()) << error.describe();
	};
	run(onCpu);
#if defined(AEGRIP_HAS_METAL)
	if (const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault()) {
		MetalKernelBackend::registerWithEngine();
		World onGpu(format, kPart);
		std::vector<metal::MetalBuffer> buffers;
		std::vector<HostPixels> before;
		for (World* world : {&source, &matte, &onGpu}) {
			before.push_back(world->pixels);
			buffers.push_back(context->newBuffer(world->bytes.size(), world->bytes.data()));
			world->pixels.api = GpuApi::Metal;
			world->pixels.queue = context->queue();
			world->pixels.data = buffers.back().handle();
		}
		run(onGpu);
		EXPECT_TRUE(context->waitIdle().ok());
		std::memcpy(onGpu.bytes.data(), buffers[2].contents(), onGpu.bytes.size());
		source.pixels = before[0];
		matte.pixels = before[1];
		onGpu.pixels = before[2];
		for (int y = kPart.top; y < kPart.bottom; ++y) {
			for (int x = kPart.left; x < kPart.right; ++x) {
				expectNear(stored(onCpu, x, y), stored(onGpu, x, y), 1e-4f, "on the GPU at " + std::to_string(x) + "," + std::to_string(y));
			}
		}
	}
#endif
	return onCpu;
}

/*! A blend of two straight colors by their alpha. */
PixelF blended(const PixelF& a, const PixelF& b, float amount)
{
	const float alpha = a.a + (b.a - a.a) * amount;
	const auto channel = [&](float x, float y) { return (x * a.a * (1 - amount) + y * b.a * amount) / alpha; };
	return {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), alpha};
}

std::shared_ptr<const ImageBuffer> picture(int side, const PixelF& color)
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = {0, 0, side, side};
	auto made = std::make_shared<ImageBuffer>(desc);
	for (int y = 0; y < side; ++y) {
		for (int x = 0; x < side; ++x) {
			std::memcpy(made->view().pixel(x, y), &color, sizeof color);
		}
	}
	return made;
}

}  // namespace

TEST(FrameKernel, APremultipliedKernelGetsItsLayersPicturesAndPlaces)
{
	const FrameKernel kernel(AEGRIP_KERNEL(GripTrail), KernelAlpha::Premultiplied);
	const PixelF other{0.25f, 0.5f, 0, 0.25f};
	World source = colored(PixelFormat::Bgra32f, kLayer);
	World matte = filled(PixelFormat::Bgra32f, other);
	const std::shared_ptr<const ImageBuffer> red = picture(6, {1, 0, 0, 1});
	const std::shared_ptr<const ImageBuffer> green = picture(4, {0, 1, 0, 1});
	const auto run = [&](double stampScale) {
		return onEachDevice(source, matte, [&](const RenderFrame& frame) {
			KernelRun given;
			given.inputs = {{"mix", 0.25}, {"center", Point2D{80, 40}}, {"radius", 5.0}, {"boost", 1.0}, {"INVERT", false}};
			given.layers = {{"previous", Everything::kMatte}};
			given.pictures = {{"stamp", red}, {"ramp", green}};
			given.placements = {{.key = "stamp", .center = {60, 30}, .scale = stampScale}};
			return kernel.run(frame, given);
		});
	};
	World out = run(1);
	expectNear(stored(out, 52, 45), blended(colorAt(52, 45), other, 0.25f), 1e-5f, "both layers");
	expectNear(stored(out, 80, 40), {0, 1, 0, 1}, 1e-5f, "the disk in the color of the ramp");
	expectNear(stored(out, 60, 30), {1, 0, 0, 1}, 1e-5f, "the placed picture");
	expectNear(stored(out, 66, 30), blended(colorAt(66, 30), other, 0.25f), 1e-5f, "beside the picture");
	out = run(0);
	expectNear(stored(out, 60, 30), blended(colorAt(60, 30), other, 0.25f), 1e-5f, "a picture without a size");
}

TEST(FrameKernel, EachCurveOfASetHasItsOwnRow)
{
	const FrameKernel kernel(AEGRIP_KERNEL(GripCurves));
	const std::vector<CurveChannel> channels{{"tone", "Tone", CurveRole::Remap, CurveDomain::Linear}, {"hue", "Hue", CurveRole::Shift, CurveDomain::Circular}};
	const auto curves = std::make_shared<const ImageBuffer>(curveSetImage(CurveSet{}, channels));
	World source = filled(PixelFormat::Bgra32f, {0, 0, 0.75f, 1});
	World matte = filled(PixelFormat::Bgra32f, {});
	World out = onEachDevice(source, matte, [&](const RenderFrame& frame) {
		KernelRun given;
		given.pictures = {{"curves", curves}};
		return kernel.run(frame, given);
	});
	expectNear(stored(out, 60, 30), {0.25f, 0.5f, 0.75f, 1}, 1e-4f, "the first curve is row 0");
}

TEST(FrameStage, ADissolveBlendsByAlpha)
{
	const PixelF other{0.25f, 0.5f, 0, 0.25f};
	World source = colored(PixelFormat::Bgra32f, kLayer);
	World matte = filled(PixelFormat::Bgra32f, other);
	for (const float amount : {0.0f, 0.25f, 1.0f}) {
		World out = onEachDevice(source, matte, [amount](const RenderFrame& frame) { return drawDissolve(frame, Everything::kSource, Everything::kMatte, amount); });
		expectNear(stored(out, 70, 30), blended(colorAt(70, 30), other, amount), 1e-5f, std::to_string(amount));
	}
}

TEST(FrameStage, ALayerIsDrawnThroughItsMatrix)
{
	World source = colored(PixelFormat::Bgra32f, kLayer);
	World matte = filled(PixelFormat::Bgra32f, {});
	const Transform2D matrix = Transform2D::translation({-60, 7}) * Transform2D::scaling({1, -1}).about({0, 50});
	World out = onEachDevice(source, matte, [&](const RenderFrame& frame) { return drawTransformed(frame, Everything::kSource, matrix, ResampleFilter::Bilinear); }, [&](const Everything& effect, PreRender& pre) {
		static_cast<void>(effect);
		return requestTransformed(pre, Everything::kSource, matrix, ResampleFilter::Bilinear);
	});
	// The pixel shows the layer 60 to the right, mirrored about the middle, 7 rows up.
	expectNear(stored(out, 70, 30), colorAt(130, 99 - 23), 1e-5f);
	expectNear(stored(out, 50, 20), colorAt(110, 99 - 13), 1e-5f);
}

TEST(FrameStage, AMatrixMovesTheRectangleOfTheLayer)
{
	EXPECT_EQ(transformedRect({0, 0, 10, 10}, Transform2D::scaling({2, 0.25})), (PixelRect{0, 0, 20, 3}));
	EXPECT_TRUE(transformedRect({}, Transform2D::scaling({2, 2})).empty());
	EXPECT_TRUE(transformedRect({0, 0, 10, 10}, Transform2D::scaling({0, 1})).empty());
}

#if defined(AEGRIP_HAS_METAL)

TEST(RenderFrame, AGpuFrameRendersLikeACpuFrame)
{
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	for (const PixelFormat format : {PixelFormat::Bgra16f, PixelFormat::Bgra32f}) {
		for (const int mode : {kPosition, kDifference}) {
			World input = colored(format, kPart.grownBy(4));
			World onCpu(format, kPart.grownBy(2));
			World onGpu(format, kPart.grownBy(2));
			const auto run = [&](GpuApi api, World& out) {
				TestHost host(out);
				host.layers[1] = &input;
				return render(host, [api, mode](const RenderFrame& frame) {
					EXPECT_EQ(frame.isGpu(), api != GpuApi::None);
					Kernel kernel(api, mode);
					frame.bind(kernel.dispatch);
					return KernelEngine::shared().run(kernel.dispatch);
				}, requestWider);
			};
			ASSERT_TRUE(run(GpuApi::None, onCpu).ok());

			const metal::MetalBuffer source = context->newBuffer(input.bytes.size(), input.bytes.data());
			const metal::MetalBuffer target = context->newBuffer(onGpu.bytes.size(), onGpu.bytes.data());
			const auto place = [&](World& world, const metal::MetalBuffer& buffer) {
				world.pixels.api = GpuApi::Metal;
				world.pixels.queue = context->queue();
				world.pixels.data = buffer.handle();
			};
			place(input, source);
			place(onGpu, target);
			const Error error = run(GpuApi::Metal, onGpu);
			ASSERT_TRUE(error.ok()) << error.describe();
			ASSERT_TRUE(context->waitIdle().ok());
			std::memcpy(onGpu.bytes.data(), target.contents(), onGpu.bytes.size());
			const float tolerance = format == PixelFormat::Bgra32f ? 1e-5f : 1e-3f;
			for (int y = kPart.top; y < kPart.bottom; ++y) {
				for (int x = kPart.left; x < kPart.right; ++x) {
					expectNear(stored(onCpu, x, y), stored(onGpu, x, y), tolerance, std::string(toString(format)) + " at " + std::to_string(x) + "," + std::to_string(y));
				}
			}
			EXPECT_EQ(*onGpu.pixel(kPart.left - 1, kPart.top), 0xA5) << "a pixel outside the result changed";
		}
	}
	World input(PixelFormat::Bgra32f, kLayer);
	World out(PixelFormat::Bgra32f, kPart);
	const metal::MetalBuffer memory = context->newBuffer(input.bytes.size(), input.bytes.data());
	for (World* world : {&input, &out}) {
		world->pixels.api = GpuApi::Metal;
		world->pixels.data = memory.handle();
	}
	TestHost host(out);
	host.layers[1] = &input;
	EXPECT_EQ(misuseOf(host, {}), "render reads the pixels of a GPU frame. A kernel does that");
}

#endif
