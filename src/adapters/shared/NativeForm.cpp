// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "NativeForm.hpp"

#include <aegrip/ae/effect/EffectDescriptor.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace adapters {

ParamValue textValue(std::string text)
{
	return {{}, std::make_shared<const ParameterText>(ParameterText{std::move(text)})};
}

const std::string& textOf(const ParamValue& value)
{
	static const std::string none;
	return value.arbitrary == nullptr ? none : static_cast<const ParameterText*>(value.arbitrary.get())->text;
}

std::shared_ptr<void> TextType::interpolate(const void* a, const void* b, double t) const
{
	return blend_ ? std::make_shared<ParameterText>(ParameterText{blend_(cast(a).text, cast(b).text, t)}) : copy(t < 1.0 ? a : b);
}

std::string nativeName(std::string text)
{
	if (text.size() <= kMaxNameBytes) {
		return text;
	}
	std::size_t end = kMaxNameBytes;
	while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80) {
		--end;
	}
	text.resize(end);
	return text;
}

Point2D pointFromNative(Point2D point, const PointSpace& space) noexcept
{
	return {point.x / space.downsample.x, (space.layerSize.y - point.y) / space.downsample.y};
}

Point2D pointToNative(Point2D point, const PointSpace& space) noexcept
{
	return {point.x * space.downsample.x, space.layerSize.y - point.y * space.downsample.y};
}

std::string popupLabel(std::string label)
{
	std::replace(label.begin(), label.end(), '|', '/');
	if (label.rfind("(-", 0) == 0) {
		label.insert(0, " ");
	}
	return label;
}

PixelRect pixelsOf(const RectD& region, Point2D scale, int layerHeight)
{
	if (region.empty()) {
		return {};
	}
	const auto whole = [](double side) { return static_cast<int>(std::clamp<double>(side, -PixelRect::kFar, PixelRect::kFar)); };
	// A side that lies on a pixel's edge stays there, whatever the division left behind it.
	constexpr double kEdge = 1e-6;
	const RectI pixels{whole(std::floor(region.x1 * scale.x + kEdge)), whole(std::floor(region.y1 * scale.y + kEdge)), whole(std::ceil(region.x2 * scale.x - kEdge)), whole(std::ceil(region.y2 * scale.y - kEdge))};
	return PixelRect::fromRectI(pixels, layerHeight);
}

RectD regionOf(const PixelRect& pixels, Point2D scale, int layerHeight)
{
	if (pixels.empty()) {
		return {};
	}
	const RectI r = pixels.toRectI(layerHeight);
	return {r.x1 / scale.x, r.y1 / scale.y, r.x2 / scale.x, r.y2 / scale.y};
}

}  // namespace adapters

AEGRIP_NAMESPACE_END
