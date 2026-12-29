// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Kernel effects in FxGrip's model: declared frames, computed values and images, and draw areas.
#include "../minihost/AfterEffects.hpp"
#include "../minihost/Memory.hpp"

#include <aegrip/adapters/fxgrip/KernelEffect.hpp>
#include <aegrip/ae/bridge/EntryPoint.hpp>

#include <gtest/gtest.h>

#include <algorithm>

AEGRIP_DECLARE_KERNEL(GripTrail);
AEGRIP_DECLARE_KERNEL(GripCurves);
AEGRIP_DECLARE_KERNEL(GripInspect);

using namespace minihost;
using namespace aegrip::fxgrip;
using aegrip::AEGripException;
using aegrip::EmbeddedKernel;
using aegrip::ErrorCode;
using aegrip::ImageBuffer;
using aegrip::KernelMetadata;
using aegrip::KernelValueMap;
using aegrip::RectI;
using aegrip::Value;

namespace {

constexpr float kBoost = 1.5f;

/*! Fills a 4 by 2 image with one premultiplied color. */
ImageBuffer stamp()
{
	aegrip::ImageDesc desc;
	desc.bounds = desc.regionOfDefinition = {0, 0, 4, 2};
	desc.depth = aegrip::BitDepth::UInt8;
	ImageBuffer image(desc);
	for (int y = 0; y < 2; ++y) {
		for (int x = 0; x < 4; ++x) {
			std::uint8_t* pixel = image.view().pixel(x, y);
			pixel[0] = 255;
			pixel[3] = 255;
		}
	}
	return image;
}

class Trail final : public KernelEffect {
public:
	void onKernelValues(const CompiledKernel& kernel, const RenderSnapshot&, KernelValueMap& values) override
	{
		EXPECT_TRUE(setKernelValue(values, kernel.metadata, "boost", Value(static_cast<double>(kBoost))));
	}
	void onKernelImages(const CompiledKernel& kernel, const RenderSnapshot&, KernelImageMap& images) override
	{
		EXPECT_TRUE(setKernelImage(images, kernel.metadata, "stamp", stamp()));
		EXPECT_FALSE(setKernelImage(images, kernel.metadata, "boost", stamp())) << "a number is no image";
		EXPECT_FALSE(setKernelImage(images, kernel.metadata, "nothing", stamp()));
	}
};

EffectManifest manifest()
{
	EffectManifest manifest;
	manifest.identity.pluginId = "org.belisoful.aegrip.trail";
	manifest.identity.name = "Trail";
	manifest.identity.uuid = "0B2B0DB8-3F0E-4A57-9B8A-5A5B57F1F3C1";
	return manifest;
}

/*! Straight color that moves in time. */
PixelF moving(double x, double y, double seconds)
{
	return {static_cast<float>(x / 40), static_cast<float>(seconds / 4), static_cast<float>(y / 60), static_cast<float>(0.5 + y / 60)};
}

float worst(const PixelF& a, const PixelF& b)
{
	return std::max({std::abs(a.r - b.r), std::abs(a.g - b.g), std::abs(a.b - b.b), std::abs(a.a - b.a)});
}

class FxGripKernel : public ::testing::Test {
protected:
	void SetUp() override
	{
		takeBrokenRules();
		handles_ = liveHandles();
		load([]() -> std::unique_ptr<aegrip::Effect> {
			return std::make_unique<ManifestEffect>(std::make_unique<KernelEffectFactoryFor<Trail>>(manifest(), std::vector{AEGRIP_KERNEL(GripTrail)}));
		});
	}
	void load(std::unique_ptr<aegrip::Effect> (*make)())
	{
		plugin.reset();
		module_ = std::make_unique<aegrip::EffectModule>(make);
		plugin = std::make_unique<Plugin>(
			[module = module_.get()](std::int32_t command, void* in, void* out, void** params, void* world, void* extra) { return module->handle(command, in, out, params, world, extra); });
		ASSERT_EQ(plugin->setUp(), PF_Err_NONE) << plugin->message;
	}
	void TearDown() override
	{
		plugin.reset();
		EXPECT_EQ(takeBrokenRules(), std::vector<std::string>{});
		EXPECT_EQ(liveHandles(), handles_) << "a handle leaked";
	}
	/*! The parameters have the order of the metadata block. */
	PF_ParamDef& def(AppliedEffect& effect, int id) { return effect.state.values.at(static_cast<std::size_t>(id)); }
	void place(AppliedEffect& effect, int x, int y)
	{
		def(effect, 3).u.td.x_value = x << 16;
		def(effect, 3).u.td.y_value = y << 16;
	}

	std::unique_ptr<Plugin> plugin;
	const Picture layer{40, 30, &moving};

private:
	std::unique_ptr<aegrip::EffectModule> module_;
	std::size_t handles_{0};
};

/*! The mix of two frames, on straight color. */
PixelF mixed(double x, double y, double now, double before, float amount)
{
	const PixelF a = moving(x, y, now);
	const PixelF b = moving(x, y, before);
	const auto lerp = [amount](float from, float to) { return (from + (to - from) * amount) * kBoost; };
	return {lerp(a.r, b.r), lerp(a.g, b.g), lerp(a.b, b.b), a.a};
}

}  // namespace

TEST_F(FxGripKernel, ADeclaredFrameFollowsItsParameter)
{
	EXPECT_TRUE(has(plugin->flags, PF_OutFlag_WIDE_TIME_INPUT));
	AppliedEffect effect(*plugin, layer);
	place(effect, 10, 8);
	RenderSettings settings;
	settings.time = 1001 * 20;
	constexpr double kFrame = 1.001 / 24;
	for (const int spacing : {0, 1, 3}) {
		def(effect, 1).u.fs_d.value = spacing;
		const Rendered frame = effect.render(settings);
		ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_LT(worst(frame.at(30, 20), mixed(30.5, 20.5, 20 * kFrame, (20 - spacing) * kFrame, 0.5f)), 1e-5f) << spacing;
	}
	// A constant of the kernel: the premultiplied color is taken from the alpha.
	def(effect, 1).u.fs_d.value = 0;
	def(effect, 6).u.bd.value = 1;
	const PixelF color = moving(30.5, 20.5, 20 * kFrame);
	EXPECT_LT(worst(effect.render(settings).at(30, 20), {1 - color.r, 1 - color.g, 1 - color.b, color.a}), 1e-5f);
}

TEST_F(FxGripKernel, ADrawAreaGrowsTheOutputAndTheStampLiesOnIt)
{
	AppliedEffect effect(*plugin, layer);
	place(effect, 0, 0);
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_EQ(frame.largest, (PixelRect{-4, -4, 40, 30}));
	EXPECT_LT(worst(frame.at(-1, 0), {1, 0, 0, 1}), 1e-5f) << "the stamp covers 4 by 2 pixels around the center";
	EXPECT_LT(worst(frame.at(1, -1), {1, 0, 0, 1}), 1e-5f);
	const PixelF disk = frame.at(-1, -3);
	EXPECT_NEAR(disk.a, 1, 1e-3f);
	EXPECT_NEAR(disk.r, 0.5f, 0.01f) << "the middle of a gradient from black to white";
	EXPECT_EQ(disk.r, disk.b);
	EXPECT_EQ(frame.at(-4, -4).a, 0) << "a corner outside the disk";
}

TEST_F(FxGripKernel, TheGpuShowsTheSameFramesImagesAndAreas)
{
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No GPU device";
	}
	AppliedEffect effect(*plugin, layer);
	place(effect, 2, 27);
	def(effect, 1).u.fs_d.value = 2;
	RenderSettings settings;
	settings.time = 1001 * 20;
	const Rendered cpu = effect.render(settings);
	settings.gpu = true;
	const Rendered gpu = effect.render(settings);
	plugin->tearDownGpu();
	ASSERT_EQ(gpu.error, PF_Err_NONE) << gpu.message;
	ASSERT_TRUE(gpu.gpu);
	ASSERT_EQ(gpu.result, cpu.result);
	ASSERT_EQ(gpu.pixels.size(), cpu.pixels.size());
	float most = 0;
	for (std::size_t i = 0; i < cpu.pixels.size(); ++i) {
		most = std::max(most, worst(cpu.pixels[i].premultiplied(), gpu.pixels[i].premultiplied()));
	}
	EXPECT_LT(most, 2e-3f);
}

TEST(FxGripKernelSet, KernelsThatDoNotFitEachOtherAreRefused)
{
	using Factory = KernelEffectFactoryFor<KernelEffect>;
	const EmbeddedKernel trail = AEGRIP_KERNEL(GripTrail);
	const EmbeddedKernel inspect = AEGRIP_KERNEL(GripInspect);
	EXPECT_THROW(Factory(manifest(), std::vector{trail, trail}), AEGripException);
	EXPECT_THROW(Factory(manifest(), std::vector{trail, inspect}), AEGripException) << "both declare the identifier 1";
	const Factory factory(manifest(), std::vector{trail});
	EXPECT_NE(factory.kernels().find("GripTrail"), nullptr);
	EXPECT_EQ(factory.kernels().find("GripInspect"), nullptr);
	EXPECT_TRUE(factory.manifest().capabilities.temporalClipAccess);
	EXPECT_EQ(factory.manifest().parameters.size(), 6u) << "a computed value is no parameter";
}

TEST_F(FxGripKernel, EachCurveOfASetHasItsOwnRow)
{
	load([]() -> std::unique_ptr<aegrip::Effect> {
		return std::make_unique<ManifestEffect>(std::make_unique<KernelEffectFactoryFor<KernelEffect>>(manifest(), std::vector{AEGRIP_KERNEL(GripCurves)}));
	});
	AppliedEffect effect(*plugin, layer);
	const Rendered frame = effect.render();
	ASSERT_EQ(frame.error, PF_Err_NONE) << frame.message;
	EXPECT_NEAR(frame.at(10, 10).r, 0.25f, 1e-4f) << "the first curve is row 0";
	EXPECT_NEAR(frame.at(10, 10).g, 0.5f, 1e-4f);
}

TEST(FxGripKernelSet, AnImageOfOneChannelBecomesColorOrAlpha)
{
	KernelSet set;
	ASSERT_TRUE(set.add(AEGRIP_KERNEL(GripTrail)).ok());
	const KernelMetadata& metadata = set.primary()->metadata;
	aegrip::ImageDesc desc;
	desc.bounds = {0, 0, 1, 1};
	desc.depth = aegrip::BitDepth::UInt8;
	for (const auto& [components, expected] : {std::pair{aegrip::Components::Alpha, std::array{0.0f, 0.0f, 0.0f, 0.2f}}, std::pair{aegrip::Components::RGB, std::array{0.2f, 0.4f, 0.6f, 1.0f}}}) {
		desc.components = components;
		ImageBuffer image(desc);
		for (std::size_t c = 0; c < aegrip::componentCount(components); ++c) {
			image.view().pixel(0, 0)[c] = static_cast<std::uint8_t>(51 * (c + 1));
		}
		KernelImageMap images;
		ASSERT_TRUE(setKernelImage(images, metadata, "stamp", image));
		const auto* pixel = reinterpret_cast<const float*>(images.begin()->second->view().pixel(0, 0));
		for (std::size_t c = 0; c < 4; ++c) {
			EXPECT_NEAR(pixel[c], expected[c], 1e-6f) << c;
		}
	}
}
