// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Kernels over frames in other channel orders, with rows from the top or the bottom, and with a white
// of 32768. The tolerance between the CPU and Metal is 1e-5 for 32-bit float frames and 1e-3 for
// 16-bit float frames, whose own steps reach 5e-4 below 1.
#include <aegrip/gpu/CpuKernelBackend.hpp>
#include <aegrip/gpu/KernelColor.hpp>
#include <aegrip/gpu/KernelCpu.hpp>
#include <aegrip/gpu/KernelEngine.hpp>

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#include <aegrip/gpu/MetalKernelBackend.hpp>
#endif

#include <gtest/gtest.h>

#include <cstring>
#include <memory>
#include <vector>

AEGRIP_DECLARE_KERNEL(GripBlur);
AEGRIP_DECLARE_KERNEL(GripInspect);

using namespace aegrip;

namespace {

/*! A frame whose rows lie in memory from the top or from the bottom, with padding after each row. */
struct Frame {
	ImageDesc desc;
	std::size_t rowBytes{0};
	bool rowsAscend{true};
	Bytes bytes;

	Frame(const RectI& bounds, BitDepth depth, ChannelOrder order, bool ascend, std::size_t padding = 0) : rowsAscend(ascend)
	{
		desc.bounds = bounds;
		desc.regionOfDefinition = bounds;
		desc.depth = depth;
		desc.channelOrder = order;
		desc.premultiplication = Premultiplication::Unpremultiplied;
		rowBytes = desc.minimumRowBytes() + padding;
		bytes.assign(rowBytes * static_cast<std::size_t>(bounds.height()), 0xA5);
	}
	ImageView view()
	{
		ImageView v;
		v.desc = desc;
		const auto step = static_cast<std::ptrdiff_t>(rowBytes);
		v.data = bytes.data() + (rowsAscend ? 0 : step * (desc.bounds.height() - 1));
		v.rowBytes = rowsAscend ? step : -step;
		return v;
	}
	float at(int x, int y, std::size_t channel) { return readComponent(view().pixel(x, y), desc.depth, desc.componentOf(channel)); }
	/*! Four different ramps, so a swapped channel or a flipped row shows. */
	Frame& ramp()
	{
		const RectI& b = desc.bounds;
		for (int y = b.y1; y < b.y2; ++y) {
			for (int x = b.x1; x < b.x2; ++x) {
				const float u = static_cast<float>(x - b.x1) / static_cast<float>(b.width());
				const float v = static_cast<float>(y - b.y1) / static_cast<float>(b.height());
				const float color[4] = {u, v * 0.5f, 1 - u * v, 0.25f + 0.5f * v};
				for (std::size_t c = 0; c < 4; ++c) {
					writeComponent(view().pixel(x, y), desc.depth, desc.componentOf(c), color[c]);
				}
			}
		}
		return *this;
	}
};

KernelImage onCpu(Frame& frame)
{
	KernelImage image;
	image.connected = true;
	image.cpu = frame.view();
	return image;
}

struct Kernel {
	KernelRecord record;
	KernelMetadata metadata;
	KernelLayout layout;
	KernelBindingPlan plan;
	const KernelImplementation* implementation{nullptr};

	Kernel(const EmbeddedKernel& embedded, GpuApi api) : record(kernelRecordFor(embedded))
	{
		EXPECT_TRUE(KernelMetadata::scan(record.slangSource, metadata).ok());
		for (const KernelImplementation& candidate : record.implementations) {
			if (candidate.api == api) {
				implementation = &candidate;
			}
		}
		EXPECT_TRUE(KernelLayout::parse(implementation->layoutJson, layout).ok());
		EXPECT_TRUE(KernelBindingPlan::resolve(layout, metadata, plan).ok());
	}
	KernelDispatch dispatch(const KernelValueMap& values) const
	{
		KernelDispatch d;
		d.layout = &layout;
		d.implementation = implementation;
		d.plan = &plan;
		d.cacheKey = "aegrip.format." + record.name;
		d.uniforms = packKernelUniforms(layout, plan, values, 1.0);
		d.constants = packKernelConstants(plan, values, 1.0);
		return d;
	}
};

// GripInspect's parameters: MODE, and the keyed gradient and image.
constexpr ParameterId kMode = 9;
constexpr ParameterId kRamp = 12;
constexpr ParameterId kMask = 13;
// Its modes: the pixel's position, first minus second, a keyed image with a texel read by index, and the
// first image's red and alpha.
constexpr int kPosition = 1;
constexpr int kDifference = 3;
constexpr int kKeyed = 6;
constexpr int kRedAndAlpha = 7;

const std::vector<std::pair<BitDepth, ChannelOrder>> kAdobeFormats = {
	{BitDepth::UInt8, ChannelOrder::ARGB}, {BitDepth::UInt15, ChannelOrder::ARGB}, {BitDepth::Float, ChannelOrder::ARGB},
	{BitDepth::UInt8, ChannelOrder::BGRA}, {BitDepth::Half, ChannelOrder::BGRA}, {BitDepth::Float, ChannelOrder::BGRA},
};

}  // namespace

TEST(KernelFormat, TheCpuReadsAndWritesEveryOrderInEveryRowDirection)
{
	const RectI bounds{-3, 2, 14, 11};
	const Kernel blur(AEGRIP_KERNEL(GripBlur), GpuApi::None);
	for (const auto& [depth, order] : kAdobeFormats) {
		for (const bool ascend : {true, false}) {
			// Radius 0 with a tint of 1 passes the color through, times the matte's alpha.
			Frame source(bounds, depth, order, ascend, 12);
			source.ramp();
			Frame matte(bounds, BitDepth::Float, ChannelOrder::ARGB, !ascend);
			for (float& component : std::span(reinterpret_cast<float*>(matte.bytes.data()), matte.bytes.size() / 4)) {
				component = 1;
			}
			Frame out(bounds, depth, order, ascend, 20);
			KernelDispatch d = blur.dispatch({{1, Value(0.0)}, {2, Value(1)}, {3, Value(false)}, {11, Value(RGB{1, 1, 1})}});
			d.rowsAscend = ascend;
			d.destination = onCpu(out);
			d.sources = {onCpu(source)};
			d.keyedImages[12] = onCpu(matte);
			d.window = {0, 4, 9, 8};
			const Error e = KernelEngine::shared().run(d);
			ASSERT_TRUE(e.ok()) << e.describe();
			for (int y = bounds.y1; y < bounds.y2; ++y) {
				for (int x = bounds.x1; x < bounds.x2; ++x) {
					const std::uint8_t* pixel = out.view().pixel(x, y);
					if (d.window.contains(x, y)) {
						ASSERT_EQ(std::memcmp(pixel, source.view().pixel(x, y), out.desc.pixelBytes()), 0) << toString(depth) << " " << toString(order) << " at " << x << "," << y;
					} else {
						ASSERT_EQ(pixel[0], 0xA5) << "a pixel outside the window changed at " << x << "," << y;
					}
				}
			}
			EXPECT_EQ(out.bytes[out.desc.minimumRowBytes()], 0xA5) << "the padding changed";
		}
	}
}

TEST(KernelFormat, APositionIsTheSameInBothRowDirections)
{
	const RectI bounds{0, 0, 7, 5};
	const Kernel inspect(AEGRIP_KERNEL(GripInspect), GpuApi::None);
	for (const bool ascend : {true, false}) {
		Frame out(bounds, BitDepth::Float, ChannelOrder::ARGB, true);
		KernelDispatch d = inspect.dispatch({{kMode, Value(kPosition)}});
		d.rowsAscend = ascend;
		d.destination = onCpu(out);
		ASSERT_TRUE(KernelEngine::shared().run(d).ok());
		EXPECT_FLOAT_EQ(out.at(6, 0, 0), 6.5f);
		EXPECT_FLOAT_EQ(out.at(6, 0, 1), 0.5f);
		EXPECT_FLOAT_EQ(out.at(0, 4, 1), 4.5f);
	}
}

#if defined(AEGRIP_HAS_METAL)

namespace {

/*! A frame in a Metal buffer, as a host hands it in. */
struct MetalFrame {
	metal::MetalBuffer buffer;
	KernelImage image;

	MetalFrame(metal::MetalContext& context, const Frame& frame) : buffer(context.newBuffer(frame.bytes.size(), frame.bytes.data()))
	{
		image.connected = true;
		image.gpu.api = GpuApi::Metal;
		image.gpu.queue = context.queue();
		image.gpu.handle = buffer.handle();
		image.gpu.desc = frame.desc;
		image.gpu.rowBytes = static_cast<std::ptrdiff_t>(frame.rowBytes);
	}
	void readInto(Frame& frame) const { std::memcpy(frame.bytes.data(), buffer.contents(), frame.bytes.size()); }
};

void expectAlike(Frame& cpu, Frame& gpu, const std::string& what)
{
	const RectI& b = cpu.desc.bounds;
	const float tolerance = cpu.desc.depth == BitDepth::Half ? 1e-3f : 1e-5f;
	for (int y = b.y1; y < b.y2; ++y) {
		for (int x = b.x1; x < b.x2; ++x) {
			for (std::size_t c = 0; c < 4; ++c) {
				ASSERT_NEAR(cpu.at(x, y, c), gpu.at(x, y, c), tolerance) << what << " at " << x << "," << y << " channel " << c;
			}
		}
	}
}

/*! No padding, and whole pixels that leave a row off a texture's alignment, so the backend copies. */
constexpr std::size_t kPaddings[] = {0, 48};

}  // namespace

TEST(KernelFormat, MetalMatchesTheCpuInEveryOrderRowDirectionAndWindow)
{
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	const Kernel onCpuBuild(AEGRIP_KERNEL(GripInspect), GpuApi::None);
	const Kernel onMetalBuild(AEGRIP_KERNEL(GripInspect), GpuApi::Metal);
	const RectI bounds{-3, 2, 30, 19};
	for (const BitDepth depth : {BitDepth::Half, BitDepth::Float}) {
		for (const ChannelOrder order : {ChannelOrder::RGBA, ChannelOrder::BGRA}) {
			for (const bool ascend : {true, false}) {
				for (const std::size_t padding : kPaddings) {
					for (const RectI& window : {bounds, RectI{1, 4, 20, 9}}) {
						for (const int mode : {kPosition, kDifference, kKeyed, kRedAndAlpha}) {
							Frame first(bounds, depth, order, ascend, padding);
							first.ramp();
							Frame second(RectI{0, 0, 16, 16}, depth, order, ascend, padding);
							second.ramp();
							Frame keyed(RectI{0, 0, 8, 4}, BitDepth::Float, ChannelOrder::RGBA, ascend);
							keyed.ramp();
							Frame cpuOut(bounds, depth, order, ascend, padding);
							Frame gpuOut = cpuOut;
							const KernelValueMap values{{kMode, Value(mode)}};

							KernelDispatch c = onCpuBuild.dispatch(values);
							c.rowsAscend = ascend;
							c.window = window;
							c.destination = onCpu(cpuOut);
							c.sources = {onCpu(first), onCpu(second)};
							c.keyedImages[kRamp] = onCpu(keyed);
							c.keyedImages[kMask] = onCpu(second);
							Error e = KernelEngine::shared().run(c);
							ASSERT_TRUE(e.ok()) << e.describe();

							const MetalFrame out(*context, gpuOut);
							const MetalFrame one(*context, first);
							const MetalFrame two(*context, second);
							KernelDispatch g = onMetalBuild.dispatch(values);
							g.rowsAscend = ascend;
							g.window = window;
							g.destination = out.image;
							g.sources = {one.image, two.image};
							g.keyedImages[kRamp] = onCpu(keyed);
							g.keyedImages[kMask] = two.image;
							e = KernelEngine::shared().run(g);
							ASSERT_TRUE(e.ok()) << e.describe();
							ASSERT_TRUE(context->waitIdle().ok());
							out.readInto(gpuOut);
							const std::string what = std::string(toString(depth)) + " " + std::string(toString(order)) + (ascend ? " up" : " down") + " mode " + std::to_string(mode) + " padding " + std::to_string(padding);
							expectAlike(cpuOut, gpuOut, what);
							if (::testing::Test::HasFatalFailure()) {
								return;
							}
						}
					}
				}
			}
		}
	}
}

TEST(KernelFormat, TheOrderChangeJoinsTheColorConversion)
{
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	const Kernel onCpuBuild(AEGRIP_KERNEL(GripInspect), GpuApi::None);
	const Kernel onMetalBuild(AEGRIP_KERNEL(GripInspect), GpuApi::Metal);
	const RectI bounds{0, 0, 21, 13};
	KernelColorPass color;
	color.toKernel = colorConversion({ColorPrimaries::Rec709, ColorTransfer::Srgb}, {ColorPrimaries::Rec2020, ColorTransfer::Linear});
	color.toHost = colorConversion({ColorPrimaries::Rec2020, ColorTransfer::Linear}, {ColorPrimaries::Rec709, ColorTransfer::Srgb});
	Frame source(bounds, BitDepth::Float, ChannelOrder::BGRA, false);
	source.ramp();
	Frame cpuOut(bounds, BitDepth::Float, ChannelOrder::BGRA, false);
	Frame gpuOut = cpuOut;
	const KernelValueMap values{{kMode, Value(kRedAndAlpha)}};
	KernelDispatch c = onCpuBuild.dispatch(values);
	c.rowsAscend = false;
	c.color = color;
	c.destination = onCpu(cpuOut);
	c.sources = {onCpu(source)};
	ASSERT_TRUE(KernelEngine::shared().run(c).ok());
	const MetalFrame out(*context, gpuOut);
	const MetalFrame in(*context, source);
	KernelDispatch g = onMetalBuild.dispatch(values);
	g.rowsAscend = false;
	g.color = color;
	g.destination = out.image;
	g.sources = {in.image};
	ASSERT_TRUE(KernelEngine::shared().run(g).ok());
	ASSERT_TRUE(context->waitIdle().ok());
	out.readInto(gpuOut);
	const RectI& b = bounds;
	for (int y = b.y1; y < b.y2; ++y) {
		for (int x = b.x1; x < b.x2; ++x) {
			for (std::size_t channel = 0; channel < 4; ++channel) {
				// The transfer curves use the GPU's own exponential, which is less exact than arithmetic.
				ASSERT_NEAR(cpuOut.at(x, y, channel), gpuOut.at(x, y, channel), 1e-3f) << x << "," << y << " channel " << channel;
			}
		}
	}
}

TEST(KernelFormat, MetalRefusesAFrameItCannotReadRight)
{
	const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	const Kernel inspect(AEGRIP_KERNEL(GripInspect), GpuApi::Metal);
	const auto run = [&](BitDepth depth, ChannelOrder order) {
		const MetalFrame out(*context, Frame({0, 0, 8, 8}, depth, order, false));
		KernelDispatch d = inspect.dispatch({{kMode, Value(kPosition)}});
		d.destination = out.image;
		return KernelEngine::shared().run(d).code();
	};
	EXPECT_EQ(run(BitDepth::Float, ChannelOrder::ARGB), ErrorCode::Format);
	EXPECT_EQ(run(BitDepth::UInt15, ChannelOrder::RGBA), ErrorCode::Format);
	const MetalFrame uneven(*context, Frame({0, 0, 8, 8}, BitDepth::Float, ChannelOrder::RGBA, false, 24));
	KernelDispatch u = inspect.dispatch({{kMode, Value(kPosition)}});
	u.destination = uneven.image;
	EXPECT_EQ(KernelEngine::shared().run(u).code(), ErrorCode::Format);
	u.window = {1, 1, 3, 3};
	EXPECT_EQ(KernelEngine::shared().run(u).code(), ErrorCode::Format);
	// Handed to the backend without the engine, a BGRA frame would come out with red and blue swapped.
	const MetalFrame out(*context, Frame({0, 0, 8, 8}, BitDepth::Float, ChannelOrder::BGRA, false));
	KernelDispatch d = inspect.dispatch({{kMode, Value(kPosition)}});
	d.destination = out.image;
	EXPECT_EQ(MetalKernelBackend().dispatch(d).code(), ErrorCode::Format);
}

#endif
