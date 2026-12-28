// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// A picture and a text over a frame, and its copy for a window, on the CPU and on Metal.
#include <aegrip/gpu/FrameExtras.hpp>

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#include <aegrip/gpu/MetalKernelBackend.hpp>
#include <aegrip/gpu/MetalLiveImage.hpp>
#endif

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace aegrip;

namespace {

ImageBuffer flat(const RectI& bounds, RGBA color)
{
	ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = bounds;
	desc.depth = BitDepth::Float;
	desc.components = Components::RGBA;
	desc.premultiplication = Premultiplication::Premultiplied;
	ImageBuffer buffer(desc);
	for (int y = bounds.y1; y < bounds.y2; ++y) {
		for (int x = bounds.x1; x < bounds.x2; ++x) {
			auto* pixel = reinterpret_cast<float*>(buffer.view().pixel(x, y));
			pixel[0] = static_cast<float>(color.r);
			pixel[1] = static_cast<float>(color.g);
			pixel[2] = static_cast<float>(color.b);
			pixel[3] = static_cast<float>(color.a);
		}
	}
	return buffer;
}

KernelImage onCpu(const ImageBuffer& buffer)
{
	KernelImage image;
	image.connected = true;
	image.cpu = buffer.view();
	return image;
}

float red(const ImageBuffer& buffer, int x, int y)
{
	return reinterpret_cast<const float*>(buffer.view().pixel(x, y))[0];
}

}  // namespace

TEST(FrameExtras, APictureLandsAtItsBoundsInTheWindowAlone)
{
	const ImageBuffer frame = flat({0, 0, 8, 6}, {0.5f, 0, 0, 1});
	const ImageBuffer picture = flat({2, 1, 20, 4}, {0.25f, 0, 0, 0.5f});
	ASSERT_TRUE(compositeOver(onCpu(frame), {{0, 0, 5, 6}, nullptr, {}}, picture.view()).ok());
	EXPECT_FLOAT_EQ(red(frame, 2, 1), 0.5f);
	EXPECT_FLOAT_EQ(red(frame, 1, 1), 0.5f);
	const ImageBuffer opaque = flat({2, 1, 20, 4}, {1, 0, 0, 1});
	ASSERT_TRUE(compositeOver(onCpu(frame), {{0, 0, 5, 6}, nullptr, {}}, opaque.view(), 0.5f).ok());
	EXPECT_FLOAT_EQ(red(frame, 2, 1), 0.75f);
	EXPECT_FLOAT_EQ(red(frame, 4, 3), 0.75f);
	EXPECT_FLOAT_EQ(red(frame, 5, 3), 0.5f) << "outside the window";
	EXPECT_FLOAT_EQ(red(frame, 2, 4), 0.5f) << "outside the picture";
	EXPECT_TRUE(compositeOver(onCpu(frame), {{}, nullptr, {}}, flat({50, 50, 60, 60}, {1, 1, 1, 1}).view()).ok());
	EXPECT_EQ(compositeOver(onCpu(frame), {}, ImageView{}).code(), ErrorCode::InvalidParameter);
}

TEST(FrameExtras, ATextIsDrawnWhereItStands)
{
	const ImageBuffer frame = flat({0, 0, 60, 40}, {0, 0, 0, 1});
	TextStyle style;
	style.size = 20;
	style.color = {1, 1, 1, 1};
	if (!textRenderingAvailable()) {
		EXPECT_EQ(drawText(onCpu(frame), {}, "HH", style, 5, 5).code(), ErrorCode::Unsupported);
		return;
	}
	ASSERT_TRUE(drawText(onCpu(frame), {}, "HH", style, 5, 5).ok());
	float inside = 0;
	float outside = 0;
	for (int y = 0; y < 40; ++y) {
		for (int x = 0; x < 60; ++x) {
			(x >= 5 && y >= 5 ? inside : outside) += red(frame, x, y);
		}
	}
	EXPECT_GT(inside, 10);
	EXPECT_EQ(outside, 0);
	EXPECT_FALSE(drawText(onCpu(frame), {}, "", style, 5, 5).ok());
}

TEST(FrameExtras, APublishedFrameReachesAFeedAWindowShows)
{
	const auto feed = std::make_shared<LiveImageFeed>(1, 64);
	LiveImagePublisher publisher(feed);
	const ImageBuffer frame = flat({0, 0, 8, 6}, {1, 0, 0, 1});
	EXPECT_FALSE(publisher.publish(0, onCpu(frame))) << "no window";
	LiveImageView view(feed);
	view.movedToWindow(true);
	EXPECT_TRUE(publisher.publish(0, onCpu(frame)));
	EXPECT_NE(feed->frame(0), nullptr);
	EXPECT_FALSE(publisher.publish(1, onCpu(frame)));
	EXPECT_FALSE(publisher.publish(0, {}));
	KernelImage unknown;
	unknown.connected = true;
	unknown.gpu.api = GpuApi::Cuda;
	EXPECT_FALSE(publisher.publish(0, unknown)) << "no library drives the device";
	EXPECT_NE(LiveImagePublisher(nullptr).feed(), nullptr);
}

#if defined(AEGRIP_HAS_METAL)
TEST(FrameExtras, MetalDrawsAndPublishesTheSamePixels)
{
	using namespace aegrip::metal;
	const std::shared_ptr<MetalContext> context = MetalContext::systemDefault();
	if (!context) {
		GTEST_SKIP() << "No Metal device";
	}
	MetalKernelBackend::registerWithEngine();
	registerMetalLivePublisher();
	const ImageBuffer cpu = flat({0, 0, 16, 12}, {0.5f, 0.25f, 0, 1});
	const MetalBuffer memory = context->newBuffer(cpu.bytes().size(), cpu.bytes().data());
	KernelImage frame;
	frame.connected = true;
	frame.gpu.api = GpuApi::Metal;
	frame.gpu.device = context->device();
	frame.gpu.queue = context->queue();
	frame.gpu.handle = memory.handle();
	frame.gpu.desc = cpu.desc();
	frame.gpu.rowBytes = static_cast<std::ptrdiff_t>(cpu.rowBytes());
	const ImageBuffer picture = flat({3, 2, 9, 30}, {0.75f, 0, 0.5f, 0.75f});
	ASSERT_TRUE(compositeOver(frame, {}, picture.view(), 0.5f).ok());
	ASSERT_TRUE(compositeOver(onCpu(cpu), {}, picture.view(), 0.5f).ok());
	ASSERT_TRUE(context->waitIdle().ok());
	const auto* top = static_cast<const float*>(memory.contents());
	const float* bottom = top + 11 * cpu.rowBytes() / sizeof(float);
	EXPECT_GT(top[4 * 4 + 2], 0) << "Adobe's GPU frames start at the top row, which the picture covers";
	EXPECT_EQ(bottom[4 * 4 + 2], 0);

	const auto feed = std::make_shared<LiveImageFeed>(2, 64);
	LiveImageView view(feed);
	view.movedToWindow(true);
	{
		LiveImagePublisher publisher(feed);
		ASSERT_TRUE(publisher.publish(0, frame));
		ASSERT_TRUE(publisher.publish(1, onCpu(cpu)));
	}
	ASSERT_NE(feed->frame(0), nullptr) << "the publisher waits for its copies";
	const auto& gpu = feed->frame(0)->pixels.bytes();
	const auto& same = feed->frame(1)->pixels.bytes();
	ASSERT_EQ(gpu.size(), same.size());
	int worst = 0;
	for (std::size_t i = 0; i < gpu.size(); ++i) {
		worst = std::max(worst, std::abs(gpu[i] - same[i]));
	}
	EXPECT_LE(worst, 1);
}
#endif
