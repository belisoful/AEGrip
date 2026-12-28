// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// AEGrip's additions to the image tools: the channel order, and the 16-bit depth whose white is 32768.
#include <aegrip/core/CompressedImage.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/Inference.hpp>

#include <gtest/gtest.h>

#include <cstring>
#include <cmath>
#include <limits>
#include <optional>

using namespace aegrip;

namespace {

constexpr ChannelOrder kOrders[] = {ChannelOrder::RGBA, ChannelOrder::ARGB, ChannelOrder::BGRA};

ImageBuffer filled(ChannelOrder order, const float (&rgba)[4], BitDepth depth = BitDepth::Float)
{
	ImageDesc desc;
	desc.bounds = {0, 0, 3, 2};
	desc.regionOfDefinition = desc.bounds;
	desc.depth = depth;
	desc.channelOrder = order;
	ImageBuffer out(desc);
	for (int y = 0; y < 2; ++y) {
		for (int x = 0; x < 3; ++x) {
			for (std::size_t c = 0; c < 4; ++c) {
				writeComponent(out.view().pixel(x, y), depth, desc.componentOf(c), rgba[c]);
			}
		}
	}
	return out;
}

}  // namespace

TEST(ChannelOrder, NamesThePlaceOfEachChannel)
{
	const std::size_t argb[4] = {1, 2, 3, 0};
	const std::size_t bgra[4] = {2, 1, 0, 3};
	for (std::size_t c = 0; c < 4; ++c) {
		EXPECT_EQ(channelIndex(ChannelOrder::RGBA, c), c);
		EXPECT_EQ(channelIndex(ChannelOrder::ARGB, c), argb[c]);
		EXPECT_EQ(channelIndex(ChannelOrder::BGRA, c), bgra[c]);
	}
	EXPECT_EQ(toString(ChannelOrder::RGBA), "rgba");
	EXPECT_EQ(toString(ChannelOrder::ARGB), "argb");
	EXPECT_EQ(toString(ChannelOrder::BGRA), "bgra");
	// An image of one channel has one order.
	ImageDesc alpha;
	alpha.components = Components::Alpha;
	alpha.channelOrder = ChannelOrder::ARGB;
	EXPECT_EQ(alpha.componentOf(0), 0u);
}

TEST(ChannelOrder, ACompositeAndAnAverageReadTheRightChannels)
{
	for (const ChannelOrder from : kOrders) {
		for (const ChannelOrder to : kOrders) {
			const ImageBuffer overlay = filled(from, {0.5f, 0.25f, 0, 0.5f});
			ImageBuffer under = filled(to, {0, 0.5f, 1, 1});
			compositeOver(overlay.view(), 1, under.view());
			const RGBA mean = averageColor(under.view());
			EXPECT_FLOAT_EQ(static_cast<float>(mean.r), 0.5f);
			EXPECT_FLOAT_EQ(static_cast<float>(mean.g), 0.5f);
			EXPECT_FLOAT_EQ(static_cast<float>(mean.b), 0.5f);
			EXPECT_FLOAT_EQ(static_cast<float>(mean.a), 1.0f);
		}
	}
}

TEST(ChannelOrder, ACopyNeedsEqualOrdersAndAFingerprintTellsThemApart)
{
	const ImageBuffer argb = filled(ChannelOrder::ARGB, {1, 1, 1, 1});
	const ImageBuffer bgra = filled(ChannelOrder::BGRA, {1, 1, 1, 1});
	EXPECT_EQ(bgra.view().copyFrom(argb.view()).code(), ErrorCode::Format);
	EXPECT_TRUE(argb.view().copyFrom(argb.view()).ok());
	EXPECT_NE(pixelFingerprint(argb.view()), pixelFingerprint(bgra.view()));
}

TEST(BitDepth, SixteenBitsWithWhiteAt32768)
{
	EXPECT_EQ(bytesPerComponent(BitDepth::UInt15), 2u);
	BitDepth parsed = BitDepth::None;
	EXPECT_TRUE(parseBitDepth(toString(BitDepth::UInt15), parsed));
	EXPECT_EQ(parsed, BitDepth::UInt15);
	const auto written = [](float value) {
		std::uint8_t bytes[2];
		writeComponent(bytes, BitDepth::UInt15, 0, value);
		std::uint16_t out = 0;
		std::memcpy(&out, bytes, 2);
		EXPECT_FLOAT_EQ(readComponent(bytes, BitDepth::UInt15, 0), static_cast<float>(out) / 32768.0f);
		return out;
	};
	EXPECT_EQ(written(1), 32768);
	EXPECT_EQ(written(0.5f), 16384);
	EXPECT_EQ(written(7), 32768);
	EXPECT_EQ(written(-1), 0);
}

TEST(BitDepth, AnIntegerDepthStoresANanAsZero)
{
	for (const BitDepth depth : {BitDepth::UInt8, BitDepth::UInt16, BitDepth::UInt15}) {
		std::uint8_t bytes[2] = {9, 9};
		writeComponent(bytes, depth, 0, std::numeric_limits<float>::quiet_NaN());
		EXPECT_EQ(readComponent(bytes, depth, 0), 0.0f) << toString(depth);
	}
}

TEST(ChannelOrder, ACompressedImageKeepsTheColors)
{
	for (const ChannelOrder order : kOrders) {
		const std::optional<CompressedImage> made = CompressedImage::make(filled(order, {1, 0.5f, 0, 1}).view(), Compression::LZ4);
		ASSERT_TRUE(made.has_value());
		const std::optional<ImageBuffer> back = made->toImage();
		ASSERT_TRUE(back.has_value());
		EXPECT_EQ(averageColor(back->view()), (RGBA{1, 0.5, 0, 1})) << toString(order);
	}
}

TEST(ChannelOrder, AnInferenceImageConvertsBetweenOrders)
{
	for (const ChannelOrder from : kOrders) {
		for (const ChannelOrder to : kOrders) {
			ImageBuffer out = filled(to, {0, 0, 0, 0});
			ASSERT_TRUE(convertInferenceImage(filled(from, {1, 0.5f, 0, 1}).view(), out.view(), {}).ok());
			EXPECT_EQ(averageColor(out.view()), (RGBA{1, 0.5, 0, 1})) << toString(from) << " " << toString(to);
		}
	}
}

TEST(ChannelOrder, AHalfKeepsANanAndAnInfinity)
{
	constexpr float kInfinity = std::numeric_limits<float>::infinity();
	EXPECT_TRUE(std::isnan(halfToFloat(floatToHalf(std::numeric_limits<float>::quiet_NaN()))));
	EXPECT_TRUE(std::isnan(halfToFloat(floatToHalf(-std::numeric_limits<float>::signaling_NaN()))));
	EXPECT_EQ(halfToFloat(floatToHalf(kInfinity)), kInfinity);
	EXPECT_EQ(halfToFloat(floatToHalf(-kInfinity)), -kInfinity);
	EXPECT_EQ(halfToFloat(floatToHalf(1e6f)), kInfinity);
	EXPECT_EQ(halfToFloat(floatToHalf(0.5f)), 0.5f);
}

TEST(ChannelOrder, AUnitIsClampedAndANanIsZero)
{
	EXPECT_EQ(clampedToUnit(std::numeric_limits<float>::quiet_NaN()), 0.0f);
	EXPECT_EQ(clampedToUnit(-1.0f), 0.0f);
	EXPECT_EQ(clampedToUnit(0.25f), 0.25f);
	EXPECT_EQ(clampedToUnit(std::numeric_limits<float>::infinity()), 1.0f);
}
