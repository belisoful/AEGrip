// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  NativeForm.hpp
	@brief The forms both adapters give values: text as arbitrary data, points with y up, and names Adobe
	       can store.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/ae/effect/Parameters.hpp>
#include <aegrip/ae/effect/PixelRect.hpp>
#include <aegrip/core/Codec.hpp>
#include <aegrip/core/Types.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace adapters {

/*! The range of a number without limits. Adobe's slider needs some. */
inline constexpr double kNoLimit = 1000000;
/*! Adobe's sliders hold whole numbers exactly up to here. */
inline constexpr double kMostInteger = 16777216;

/*! The text a parameter without an Adobe type holds. */
struct ParameterText {
	static constexpr std::uint16_t kVersion = 1;
	std::string text;
	bool operator==(const ParameterText&) const = default;
	void encode(ByteWriter& writer) const { writer.str(text); }
	static bool decode(ByteReader& reader, std::uint16_t, ParameterText& out) { return reader.str(out.text); }
	std::string toText() const { return text; }
	static bool fromText(std::string_view text, ParameterText& out)
	{
		out.text = std::string(text);
		return true;
	}
};

/*! Where a value was read: the layer in the pixels that native points count, and those pixels against
    full resolution. */
struct PointSpace {
	Point2D layerSize;
	Point2D downsample{1, 1};
};

/*! Text in the form a parameter holds it, and back. */
ParamValue textValue(std::string text);
const std::string& textOf(const ParamValue& value);

/*! Text as arbitrary data. A function blends two keyframes, and without one the first key holds. */
class TextType final : public FlatTypeOf<ParameterText, ArbitraryType> {
public:
	using Blend = std::function<std::string(std::string_view left, std::string_view right, double amount)>;
	TextType(std::string start, Blend blend) : start_(std::move(start)), blend_(std::move(blend)) {}
	std::shared_ptr<void> make() const override { return std::make_shared<ParameterText>(ParameterText{start_}); }
	bool interpolates() const noexcept override { return static_cast<bool>(blend_); }
	std::shared_ptr<void> interpolate(const void* a, const void* b, double t) const override;
	std::partial_ordering compare(const void* a, const void* b) const override { return equal(a, b) ? std::partial_ordering::equivalent : std::partial_ordering::unordered; }
	std::optional<std::string> toText(const void* value) const override { return cast(value).text; }
	std::shared_ptr<void> fromText(std::string_view text) const override { return std::make_shared<ParameterText>(ParameterText{std::string(text)}); }

private:
	std::string start_;
	Blend blend_;
};

/*! A text cut to the 31 bytes Adobe stores, between two characters. */
std::string nativeName(std::string text);

/*! A point of the native layer, y down, in full-size pixels, y up. */
Point2D pointFromNative(Point2D point, const PointSpace& space) noexcept;
Point2D pointToNative(Point2D point, const PointSpace& space) noexcept;

/*! A menu entry's label as Adobe can take it. The host gets the labels as one text with `|` between
    them, and reads `(-` as a line. */
std::string popupLabel(std::string label);

/*! The smallest whole pixels that cover a region in full-size pixels with y up. */
PixelRect pixelsOf(const RectD& region, Point2D scale, int layerHeight);
/*! The reverse. An empty rectangle gives an empty region. */
RectD regionOf(const PixelRect& pixels, Point2D scale, int layerHeight);

}  // namespace adapters

AEGRIP_NAMESPACE_END
