// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The conversion between a host's straight frames and premultiplied 32-bit float, on the CPU.
#include <aegrip/core/Image.hpp>
#include <aegrip/gpu/AlphaConversion.hpp>

#include <gtest/gtest.h>

#include <array>
#include <memory>

using namespace aegrip;

namespace {

using Color = std::array<float, 4>;

KernelImage makeImage(const RectI& bounds, BitDepth depth, ChannelOrder order, Premultiplication alpha)
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = bounds;
	desc.depth = depth;
	desc.channelOrder = order;
	desc.premultiplication = alpha;
	const auto pixels = std::make_shared<ImageBuffer>(desc);
	KernelImage image;
	image.connected = true;
	image.cpu = pixels->view();
	image.owner = pixels;
	return image;
}

void put(const KernelImage& image, int x, int y, const Color& color)
{
	for (std::size_t c = 0; c < 4; ++c) {
		writeComponent(image.cpu.pixel(x, y), image.cpu.desc.depth, channelIndex(image.cpu.desc.channelOrder, c), color[c]);
	}
}

Color colorAt(const KernelImage& image, int x, int y)
{
	Color out{};
	for (std::size_t c = 0; c < 4; ++c) {
		out[c] = readComponent(image.cpu.pixel(x, y), image.cpu.desc.depth, channelIndex(image.cpu.desc.channelOrder, c));
	}
	return out;
}

Color sample(int x, int y)
{
	return {static_cast<float>(x) / 8, static_cast<float>(y) / 6, 0.75f, static_cast<float>(x + y) / 14};
}

constexpr RectI kBounds{0, 0, 9, 7};

KernelImage frameOf(BitDepth depth, ChannelOrder order, bool filled)
{
	KernelImage image = makeImage(kBounds, depth, order, Premultiplication::Unpremultiplied);
	for (int y = kBounds.y1; filled && y < kBounds.y2; ++y) {
		for (int x = kBounds.x1; x < kBounds.x2; ++x) {
			put(image, x, y, sample(x, y));
		}
	}
	return image;
}

}  // namespace

TEST(AlphaConversion, AStraightFrameComesBackThroughPremultipliedFloat)
{
	const std::array<std::pair<BitDepth, float>, 3> depths{{{BitDepth::UInt8, 1.0f / 255}, {BitDepth::UInt15, 1.0f / 32768}, {BitDepth::Float, 1e-6f}}};
	for (const auto& [depth, step] : depths) {
		for (const ChannelOrder order : {ChannelOrder::RGBA, ChannelOrder::ARGB, ChannelOrder::BGRA}) {
			const KernelImage frame = frameOf(depth, order, true);
			KernelImage image;
			ASSERT_TRUE(premultipliedImage(frame, {}, image).ok());
			EXPECT_EQ(image.cpu.desc.depth, BitDepth::Float);
			EXPECT_EQ(image.cpu.desc.channelOrder, ChannelOrder::RGBA);
			EXPECT_EQ(image.cpu.desc.premultiplication, Premultiplication::Premultiplied);
			const KernelImage back = frameOf(depth, order, false);
			ASSERT_TRUE(writePremultiplied(image, back, kBounds, {}).ok());
			for (int y = 0; y < 7; ++y) {
				for (int x = 0; x < 9; ++x) {
					const Color straight = colorAt(frame, x, y);
					const Color premultiplied = colorAt(image, x, y);
					const Color again = colorAt(back, x, y);
					EXPECT_NEAR(premultiplied[3], straight[3], 1e-6f);
					EXPECT_NEAR(again[3], straight[3], step);
					for (std::size_t c = 0; c < 3; ++c) {
						EXPECT_NEAR(premultiplied[c], straight[c] * straight[3], 1e-6f);
						EXPECT_NEAR(again[c], straight[3] > 0 ? straight[c] : 0.0f, step) << x << "," << y;
					}
				}
			}
		}
	}
}

TEST(AlphaConversion, APremultipliedFloatImagePassesThrough)
{
	const KernelImage ready = makeImage(kBounds, BitDepth::Float, ChannelOrder::RGBA, Premultiplication::Premultiplied);
	KernelImage out;
	ASSERT_TRUE(premultipliedImage(ready, {}, out).ok());
	EXPECT_EQ(out.cpu.pixel(0, 0), ready.cpu.pixel(0, 0));
	KernelImage none;
	ASSERT_TRUE(premultipliedImage(KernelImage{}, {}, none).ok());
	EXPECT_FALSE(none.connected);
}

TEST(AlphaConversion, AWriteStaysInItsWindow)
{
	KernelImage image;
	ASSERT_TRUE(premultipliedImage(frameOf(BitDepth::Float, ChannelOrder::RGBA, true), {}, image).ok());
	const KernelImage back = frameOf(BitDepth::UInt8, ChannelOrder::ARGB, false);
	ASSERT_TRUE(writePremultiplied(image, back, {2, 1, 100, 4}, {}).ok());
	EXPECT_EQ(colorAt(back, 1, 2), (Color{0, 0, 0, 0}));
	EXPECT_EQ(colorAt(back, 5, 4), (Color{0, 0, 0, 0}));
	EXPECT_NEAR(colorAt(back, 8, 3)[0], 1.0f, 1.0f / 255);
	EXPECT_TRUE(writePremultiplied(image, back, {50, 50, 60, 60}, {}).ok()) << "nothing to write";
}

TEST(AlphaConversion, ACopyKeepsColorsUnderNoAlpha)
{
	const KernelImage frame = frameOf(BitDepth::UInt15, ChannelOrder::ARGB, true);
	const KernelImage copy = frameOf(BitDepth::UInt15, ChannelOrder::ARGB, false);
	ASSERT_TRUE(copyFrame(frame, copy, kBounds, {}).ok());
	for (int y = 0; y < 7; ++y) {
		for (int x = 0; x < 9; ++x) {
			ASSERT_EQ(colorAt(copy, x, y), colorAt(frame, x, y)) << x << "," << y;
		}
	}
}

TEST(AlphaConversion, AnAbortStopsAConversion)
{
	KernelImage out;
	EXPECT_EQ(premultipliedImage(frameOf(BitDepth::Float, ChannelOrder::ARGB, true), {false, nullptr, [] { return true; }}, out).code(), ErrorCode::Cancelled);
}
