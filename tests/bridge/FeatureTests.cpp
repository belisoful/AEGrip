// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// The features and the parameter access by ID, through Adobe's entry point.
#include "Scripted.hpp"

#include <aegrip/ae/effect/EffectFeature.hpp>
#include <aegrip/ae/effect/FrameKernel.hpp>
#include <aegrip/ae/features/Licensing.hpp>
#include <aegrip/ae/features/Versioning.hpp>
#include <aegrip/core/LicensingProviders.hpp>

#include <cmath>

AEGRIP_DECLARE_KERNEL(GripInspect);

using namespace scripted;
using namespace aegrip;

namespace {

/*! Marks every frame. */
struct Mark final : EffectFeature {
	std::optional<WatermarkConfiguration> watermark(const RenderSnapshot&) const override
	{
		WatermarkConfiguration mark;
		mark.text = "Lq";
		mark.style = WatermarkStyle::Corner;
		mark.corner = WatermarkCorner::TopLeft;
		// The sizes are those of a frame with 1080 rows.
		mark.inset = 72;
		mark.fontSize = 432;
		mark.angleDegrees = 0;
		mark.color = {1, 0.25, 0, 1};
		mark.opacity = 1;
		return mark;
	}
};

Picture black()
{
	return {80, 60, [](double, double, double) { return PixelF{0, 0, 0, 1}; }};
}

float largestDifference(const Rendered& a, const Rendered& b)
{
	float most = a.pixels.size() == b.pixels.size() ? 0.0f : 1.0f;
	for (std::size_t i = 0; i < std::min(a.pixels.size(), b.pixels.size()); ++i) {
		most = std::max({most, std::abs(a.pixels[i].r - b.pixels[i].r), std::abs(a.pixels[i].g - b.pixels[i].g), std::abs(a.pixels[i].b - b.pixels[i].b), std::abs(a.pixels[i].a - b.pixels[i].a)});
	}
	return most;
}

}  // namespace

TEST_F(Bridge, AWatermarkLandsInItsCornerAndColorAtEveryDepth)
{
	script.describe = [](EffectDescriptor& descriptor) { descriptor.add<Mark>(); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, black());
	RenderSettings settings;
	const Rendered deep = effect.render(settings);
	ASSERT_EQ(deep.error, PF_Err_NONE) << deep.message;
	double top = 0;
	double bottom = 0;
	double left = 0;
	double right = 0;
	for (int y = 0; y < 60; ++y) {
		for (int x = 0; x < 80; ++x) {
			const PixelF pixel = deep.at(x, y);
			(y < 30 ? top : bottom) += pixel.r;
			(x < 40 ? left : right) += pixel.r;
			EXPECT_NEAR(pixel.g, pixel.r * 0.25f, 1e-5f);
			EXPECT_EQ(pixel.b, 0.0f);
		}
	}
	EXPECT_GT(top, 20);
	EXPECT_EQ(bottom, 0);
	EXPECT_GT(left, right);

	// The stem of the "L" stands above its foot, so the rows are not mirrored.
	const auto rowSum = [&](int from, int to) {
		double sum = 0;
		for (int y = from; y < to; ++y) {
			for (int x = 0; x < 18; ++x) {
				sum += deep.at(x, y).r;
			}
		}
		return sum;
	};
	int first = 60;
	int last = 0;
	for (int y = 0; y < 60; ++y) {
		if (rowSum(y, y + 1) > 0.5) {
			first = std::min(first, y);
			last = std::max(last, y);
		}
	}
	const int middle = (first + last) / 2;
	EXPECT_GT(rowSum(middle, last + 1), rowSum(first, middle));

	for (const int bits : {8, 16}) {
		settings.bits = bits;
		EXPECT_LT(largestDifference(effect.render(settings), deep), 1.0f / 255) << bits;
	}
	settings.bits = 32;
	settings.requested = PixelRect{5, 3, 40, 21};
	const Rendered part = effect.render(settings);
	for (int y = 3; y < 21; ++y) {
		for (int x = 5; x < 40; ++x) {
			ASSERT_EQ(part.at(x, y).r, deep.at(x, y).r) << x << " " << y;
		}
	}
}

TEST_F(Bridge, AGpuFrameCarriesTheSameWatermark)
{
	static const FrameKernel kernel(AEGRIP_KERNEL(GripInspect));
	script.describe = [](EffectDescriptor& descriptor) {
		descriptor.rendersOnGpu = true;
		descriptor.add<Mark>();
	};
	script.render = [](const Everything&, const RenderFrame& frame) { return kernel.run(frame, {{"radius", 8.0}, {"gain", 1.0}, {"center", Point2D{0, 0}}, {"invert", false}, {"count", 1}, {"level", 0.5}, {"small", 1}, {"byte", 2}, {"MODE", 8}, {"TAPS", 1}, {"FILL", 0.5}}); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No Metal device";
	}
	AppliedEffect effect(*plugin, black());
	for (const int margin : {0, 5}) {
		RenderSettings settings;
		settings.margin = margin;
		settings.requested = PixelRect{3, 2, 71, 47};
		const Rendered onCpu = effect.render(settings);
		settings.gpu = true;
		const Rendered onGpu = effect.render(settings);
		ASSERT_EQ(onGpu.error, PF_Err_NONE) << onGpu.message;
		EXPECT_TRUE(onGpu.gpu);
		EXPECT_LT(largestDifference(onCpu, onGpu), 1e-4f);
		EXPECT_GT(std::count_if(onGpu.pixels.begin(), onGpu.pixels.end(), [](const PixelF& pixel) { return pixel.r > 0.9f && pixel.b < 0.1f; }), 10);
	}
}

TEST_F(Bridge, AFrameOrAnInputTooLargeForTheGpuRendersOnTheCpu)
{
	static const FrameKernel kernel(AEGRIP_KERNEL(GripInspect));
	script.describe = [](EffectDescriptor& descriptor) { descriptor.rendersOnGpu = true; };
	int inputWidth = 0;
	script.pre = [&inputWidth](const Everything&, PreRender& pre) {
		pre.request(Everything::kSource, {0, 0, inputWidth, 2});
		pre.resultFrom(Everything::kSource);
		return Error::none();
	};
	script.render = [](const Everything&, const RenderFrame& frame) { return kernel.run(frame, {{"radius", 8.0}, {"gain", 1.0}, {"center", Point2D{0, 0}}, {"invert", false}, {"count", 1}, {"level", 0.5}, {"small", 1}, {"byte", 2}, {"MODE", 8}, {"TAPS", 1}, {"FILL", 0.5}}); };
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	if (!plugin->setUpGpu()) {
		GTEST_SKIP() << "No Metal device";
	}
	const auto isOnGpu = [&](int input, int result) {
		inputWidth = input;
		AppliedEffect effect(*plugin, {20000, 2, &ramp});
		RenderSettings settings;
		settings.gpu = true;
		settings.requested = PixelRect{0, 0, result, 2};
		const Rendered frame = effect.render(settings);
		EXPECT_EQ(frame.error, PF_Err_NONE) << frame.message;
		EXPECT_EQ(frame.width, std::min(input, result));
		return frame.gpu;
	};
	EXPECT_TRUE(isOnGpu(16384, 16384));
	EXPECT_FALSE(isOnGpu(16385, 16385));
	EXPECT_FALSE(isOnGpu(16385, 10)) << "the input alone is too wide";
}

TEST_F(Bridge, AMaskReachesTheRenderInItsPixels)
{
	std::vector<PathData> read;
	script.render = [&](const Everything& effect, const RenderFrame& frame) {
		read.push_back(frame.path(effect.path));
		return frame.copy(Everything::kInput);
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	{
		AppliedEffect effect(*plugin, layer());
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		EXPECT_TRUE(read.back().empty()) << "no mask is chosen";

		effect.state.values[kPath].u.path_d.path_id = 77;
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		EXPECT_TRUE(read.back().empty()) << "the chosen mask is gone";

		effect.state.masks[77] = {false, {{10, 4, -2, 0, 2, 1}, {30, 4, 0, 0, 0, 0}, {20, 24, 0, 0, 0, 0}}};
		RenderSettings half;
		half.downsampleX = 2;
		half.downsampleY = 2;
		ASSERT_EQ(effect.render(half).error, PF_Err_NONE);
		const PathData& mask = read.back();
		EXPECT_TRUE(mask.closed());
		ASSERT_EQ(mask.vertices().size(), 3u);
		EXPECT_EQ(mask.vertices()[0].location, (Point2D{5, 2}));
		EXPECT_EQ(mask.vertices()[0].inTangent, (Point2D{-1, 0}));
		EXPECT_EQ(mask.vertices()[0].outTangent, (Point2D{1, 0.5}));
		EXPECT_EQ(mask.vertices()[2].location, (Point2D{10, 12}));

		effect.state.masks[77].open = true;
		ASSERT_EQ(effect.render().error, PF_Err_NONE);
		EXPECT_FALSE(read.back().closed());
		EXPECT_EQ(read.back().vertices().size(), 3u);
	}

	ASSERT_EQ(load({kAppID_AfterEffects, {13, 27}, {kPFPathQuerySuite}}), PF_Err_NONE);
	AppliedEffect other(*plugin, layer());
	other.state.values[kPath].u.path_d.path_id = 77;
	ASSERT_EQ(other.render().error, PF_Err_NONE);
	EXPECT_TRUE(read.back().empty()) << "a host without masks";
}

TEST_F(Bridge, AChangeReadsKeysAndTimesAndShowsAMessage)
{
	Result<std::vector<HostTime>> keys = Error::none();
	double early = 0;
	HostTime now;
	script.changed = [&](const Everything& effect, ParamChange& change) {
		keys = change.keyTimes(effect.radius.id);
		early = change.readAt(effect.radius.id, HostTime(1, 1)).value.toDouble();
		now = change.currentTime();
		change.showMessage("Reset is done.");
		return Error::none();
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	AppliedEffect effect(*plugin, layer());
	effect.state.animated[kRadius] = [](double seconds, PF_ParamDef& def) { def.u.fs_d.value = seconds * 10; };
	effect.state.keys[kRadius] = {0.5, 2};
	effect.time = 48048;
	ASSERT_EQ(effect.change(kReset), PF_Err_NONE);
	ASSERT_TRUE(keys.ok());
	EXPECT_EQ(keys.value(), (std::vector<HostTime>{HostTime(1, 2), HostTime(2, 1)}));
	EXPECT_EQ(early, 10);
	EXPECT_EQ(now, HostTime(48048, 24000));
	EXPECT_EQ(effect.message, "Reset is done.");
	EXPECT_FALSE(has(effect.lastFlags, PF_OutFlag_DISPLAY_ERROR_MESSAGE)) << "a message is no error";

	effect.state.keys.clear();
	ASSERT_EQ(effect.change(kReset), PF_Err_NONE);
	EXPECT_TRUE(keys.ok() && keys.value().empty());
}

TEST_F(Bridge, AnOldProjectIsMigratedInItsRendersAndByTheFirstEdit)
{
	// The first release has no state.
	std::vector<double> radii;
	script.render = [&](const Everything& effect, const RenderFrame& frame) {
		radii.push_back(frame.value(effect.radius));
		return frame.copy(Everything::kInput);
	};
	ASSERT_EQ(load(), PF_Err_NONE);
	Project project;
	{
		AppliedEffect effect(*plugin, layer());
		effect.state.values[kRadius].u.fs_d.value = 20;
		project = effect.project();
	}
	script.describe = [](EffectDescriptor& descriptor) {
		descriptor.add<Versioning>(StoredVersion{1, {2, 0, 0}}, std::vector<SchemaMoves>{}, [](const StoredVersion& from, const StoredVersion&, MigrationValues& values) {
			EXPECT_EQ(from.schema, 0u);
			return values.write(1, {Value(values.read(1).value.toDouble() * 2), nullptr});
		});
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	{
		AppliedEffect fresh(*plugin, layer());
		ASSERT_EQ(fresh.render().error, PF_Err_NONE);
		EXPECT_EQ(radii.back(), 10) << "a new effect is current";
		AppliedEffect old(*plugin, layer(), project);
		ASSERT_EQ(old.render().error, PF_Err_NONE);
		EXPECT_EQ(radii.back(), 40);
		EXPECT_EQ(old.state.values[kRadius].u.fs_d.value, 20) << "a render writes nothing";
		ASSERT_EQ(old.change(kReset), PF_Err_NONE);
		EXPECT_EQ(old.state.values[kRadius].u.fs_d.value, 40);
		ASSERT_EQ(old.render().error, PF_Err_NONE);
		EXPECT_EQ(radii.back(), 40);
		project = old.project();
	}
	AppliedEffect again(*plugin, layer(), project);
	ASSERT_EQ(again.render().error, PF_Err_NONE);
	EXPECT_EQ(radii.back(), 40) << "the project holds the new record";
}

TEST_F(Bridge, AnUnlicensedRenderIsMarkedAndAnotherStatusIsAnotherCacheKey)
{
	const auto provider = std::make_shared<StaticLicensingProvider>();
	script.describe = [&](EffectDescriptor& descriptor) {
		LicensingSpec spec;
		spec.provider = "static";
		descriptor.add<Licensing>(spec, LicensedProduct{"com.example", "Everything", {1, 0, 0}}, nullptr, provider);
	};
	ASSERT_EQ(load(), PF_Err_NONE) << plugin->message;
	AppliedEffect effect(*plugin, black());
	const Rendered licensed = effect.render();
	provider->setStatus(LicenseStatus::Unlicensed);
	const Rendered unlicensed = effect.render();
	EXPECT_NE(licensed.dependencies, unlicensed.dependencies);
	EXPECT_GT(largestDifference(licensed, unlicensed), 0.5f);
	provider->setStatus(LicenseStatus::Licensed);
	EXPECT_TRUE(effect.render() == licensed);
}
