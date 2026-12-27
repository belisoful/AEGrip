// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Drawbot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iterator>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr int kEllipseSides = 64;
/*! The share of a font's size above and below the baseline, and the width of a character. */
constexpr double kAscent = 0.8;
constexpr double kDescent = 0.2;
constexpr double kCharacterWidth = 0.55;

void drawn(SPErr code, const char* function)
{
	require(static_cast<PF_Err>(code), function);
}

DRAWBOT_ColorRGBA toHost(const OverlayColor& color) noexcept
{
	return {color.r, color.g, color.b, color.a};
}

/*! The text as Drawbot takes it: UTF-16 with a zero at the end. A broken character gives U+FFFD. */
std::vector<DRAWBOT_UTF16Char> toUtf16(const std::string& utf8)
{
	std::vector<DRAWBOT_UTF16Char> out;
	for (std::size_t i = 0; i < utf8.size();) {
		const auto first = static_cast<unsigned char>(utf8[i++]);
		const int more = first < 0x80 ? 0 : first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : -1;
		std::uint32_t code = more == 0 ? first : first & (0x3F >> std::max(more, 0));
		int found = 0;
		while (found < more && i < utf8.size() && (static_cast<unsigned char>(utf8[i]) & 0xC0) == 0x80) {
			code = code << 6 | (static_cast<unsigned char>(utf8[i++]) & 0x3F);
			++found;
		}
		if (more < 0 || found < more || code > 0x10FFFF) {
			code = 0xFFFD;
		}
		if (code >= 0x10000) {
			out.push_back(static_cast<DRAWBOT_UTF16Char>(0xD800 + ((code - 0x10000) >> 10)));
			code = 0xDC00 + ((code - 0x10000) & 0x3FF);
		}
		out.push_back(static_cast<DRAWBOT_UTF16Char>(code));
	}
	out.push_back(0);
	return out;
}

/*! The lengths of the dashes and the gaps, in line widths. */
std::vector<float> dashes(OverlayStipple stipple, float width)
{
	std::vector<float> lengths;
	switch (stipple) {
	case OverlayStipple::Solid:
		break;
	case OverlayStipple::Dot:
		lengths = {1, 2};
		break;
	case OverlayStipple::Dash:
	case OverlayStipple::AltDash:
		lengths = {4, 4};
		break;
	case OverlayStipple::DotDash:
		lengths = {4, 2, 1, 2};
		break;
	}
	for (float& length : lengths) {
		length *= width;
	}
	return lengths;
}

}  // namespace

DRAWBOT_DrawRef drawingReference(const PF_InData& in, PF_ContextH context)
{
	DRAWBOT_DrawRef reference = nullptr;
	const Suite<PF_EffectCustomUISuite1> suite(in);
	require(suite.required().PF_GetDrawingReference(context, &reference), "PF_GetDrawingReference");
	return reference;
}

DrawbotKit::DrawbotKit(const PF_InData& in, DRAWBOT_DrawRef reference, const CanvasMap& map, bool isOverlay)
: drawbot_(in), supplier_(in), surface_(in), paths_(in), pens_(in), theme_(in), map_(map), isOverlay_(isOverlay)
{
	drawn(drawbot_.required().GetSupplier(reference, &supplierRef_), "GetSupplier");
	drawn(drawbot_->GetSurface(reference, &surfaceRef_), "GetSurface");
	static_cast<void>(supplier_.required());
	static_cast<void>(paths_.required());
	if (theme_ && isOverlay_) {
		DRAWBOT_ColorRGBA color{};
		A_LPoint offset{};
		require(theme_->PF_GetPreferredShadowColor(&color), "PF_GetPreferredShadowColor");
		require(theme_->PF_GetPreferredShadowOffset(&offset), "PF_GetPreferredShadowOffset");
		shadow_ = color;
		shadowOffset_ = {static_cast<double>(offset.x), static_cast<double>(offset.y)};
	}
	// The destructor runs only after a constructor that ends, so the state is pushed last.
	drawn(surface_.required().PushStateStack(surfaceRef_), "PushStateStack");
	surface_->SetAntiAliasPolicy(surfaceRef_, kDRAWBOT_AntiAliasPolicy_High);
	if (!isOverlay_) {
		const RectD area = map_.bounds();
		const Point2D top = map_.toPanel({area.x1, area.y2});
		const DRAWBOT_Rect32 clip{static_cast<int>(top.x), static_cast<int>(top.y), static_cast<int>(area.x2 - area.x1), static_cast<int>(area.y2 - area.y1)};
		surface_->Clip(surfaceRef_, supplierRef_, &clip);
	}
}

DrawbotKit::~DrawbotKit()
{
	surface_->PopStateStack(surfaceRef_);
}

double DrawbotKit::screenPixelRatio() const
{
	float scale = 1;
	const SPErr error = surface_->GetTransformToScreenScale(surfaceRef_, &scale);
	return error == kSPNoError && scale > 1 ? static_cast<double>(scale) : 1.0;
}

OverlayColor DrawbotKit::standardColor(OverlayColorRole role)
{
	const bool isForeground = role == OverlayColorRole::Deselected || role == OverlayColorRole::Text || role == OverlayColorRole::MarqueeForeground;
	if (theme_ && isForeground) {
		DRAWBOT_ColorRGBA color{};
		require(theme_->PF_GetPreferredForegroundColor(&color), "PF_GetPreferredForegroundColor");
		return {color.red, color.green, color.blue, color.alpha};
	}
	return RecordingDrawKit().standardColor(role);
}

DrawbotKit::Path DrawbotKit::newPath() const
{
	return {*supplier_.operator->(), "NewPath", [&](DRAWBOT_PathRef* out) { return supplier_->NewPath(supplierRef_, out); }};
}

void DrawbotKit::add(const Path& path, const Point2D* points, std::size_t count, bool closed, const Point2D& offset) const
{
	for (std::size_t i = 0; i < count; ++i) {
		const Point2D at = map_.toPanel(points[i]);
		const auto x = static_cast<float>(at.x + offset.x);
		const auto y = static_cast<float>(at.y + offset.y);
		drawn(i == 0 ? paths_->MoveTo(path.get(), x, y) : paths_->LineTo(path.get(), x, y), "a path's line");
	}
	if (closed) {
		drawn(paths_->Close(path.get()), "Close");
	}
}

void DrawbotKit::strokeOnce(const Path& path, const DRAWBOT_ColorRGBA& color)
{
	const Drawn<DRAWBOT_PenRef> pen(*supplier_.operator->(), "NewPen", [&](DRAWBOT_PenRef* out) { return supplier_->NewPen(supplierRef_, &color, width_, out); });
	const std::vector<float> pattern = dashes(stipple_, width_);
	if (!pattern.empty() && pens_) {
		drawn(pens_->SetDashPattern(pen.get(), pattern.data(), static_cast<int>(pattern.size())), "SetDashPattern");
	}
	drawn(surface_->StrokePath(surfaceRef_, pen.get(), path.get()), "StrokePath");
}

void DrawbotKit::strokePath(const std::function<void(const Path& path, const Point2D& offset)>& fill)
{
	if (shadow_) {
		const Path under = newPath();
		fill(under, shadowOffset_);
		DRAWBOT_ColorRGBA color = *shadow_;
		color.alpha *= color_.a;
		strokeOnce(under, color);
	}
	const Path path = newPath();
	fill(path, {0, 0});
	strokeOnce(path, toHost(color_));
}

void DrawbotKit::stroke(const std::vector<Point2D>& points, bool closed)
{
	if (points.size() < 2) {
		return;
	}
	strokePath([&](const Path& path, const Point2D& offset) { add(path, points.data(), points.size(), closed, offset); });
}

void DrawbotKit::lines(const std::vector<Point2D>& points)
{
	if (points.size() < 2) {
		return;
	}
	strokePath([&](const Path& path, const Point2D& offset) {
		for (std::size_t i = 0; i + 1 < points.size(); i += 2) {
			add(path, &points[i], 2, false, offset);
		}
	});
}

void DrawbotKit::polygon(const std::vector<Point2D>& points)
{
	if (points.size() < 3) {
		return;
	}
	const Path path = newPath();
	add(path, points.data(), points.size(), true, {0, 0});
	const DRAWBOT_ColorRGBA color = toHost(color_);
	const Drawn<DRAWBOT_BrushRef> brush(*supplier_.operator->(), "NewBrush", [&](DRAWBOT_BrushRef* out) { return supplier_->NewBrush(supplierRef_, &color, out); });
	drawn(surface_->FillPath(surfaceRef_, brush.get(), path.get(), kDRAWBOT_FillType_Default), "FillPath");
}

void DrawbotKit::ellipse(const Point2D& a, const Point2D& b)
{
	std::vector<Point2D> rim;
	const Point2D center{(a.x + b.x) / 2, (a.y + b.y) / 2};
	for (int i = 0; i < kEllipseSides; ++i) {
		const double turn = 2 * kPi * i / kEllipseSides;
		rim.push_back({center.x + std::cos(turn) * (b.x - a.x) / 2, center.y + std::sin(turn) * (b.y - a.y) / 2});
	}
	stroke(rim, true);
}

float DrawbotKit::fontSize()
{
	if (fontSize_ <= 0) {
		drawn(supplier_->GetDefaultFontSize(supplierRef_, &fontSize_), "GetDefaultFontSize");
	}
	return fontSize_;
}

Point2D DrawbotKit::textSize(const std::string& utf8)
{
	const auto characters = std::count_if(utf8.begin(), utf8.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; });
	const double size = static_cast<double>(fontSize());
	return {static_cast<double>(characters) * size * kCharacterWidth, size * (kAscent + kDescent)};
}

void DrawbotKit::text(const std::string& utf8, const Point2D& position, OverlayTextAlign align)
{
	DRAWBOT_Boolean supported = 0;
	drawn(supplier_->SupportsText(supplierRef_, &supported), "SupportsText");
	if (utf8.empty() || supported == 0) {
		return;
	}
	const double size = static_cast<double>(fontSize());
	if (font_.get() == nullptr) {
		font_ = Drawn<DRAWBOT_FontRef>(*supplier_.operator->(), "NewDefaultFont", [&](DRAWBOT_FontRef* out) { return supplier_->NewDefaultFont(supplierRef_, fontSize_, out); });
	}
	const Point2D anchor = map_.toPanel(position);
	const bool isTop = align == OverlayTextAlign::LeftTop || align == OverlayTextAlign::CenterTop || align == OverlayTextAlign::RightTop;
	const double baseline = isTop ? kAscent : align == OverlayTextAlign::Center ? (kAscent - kDescent) / 2 : -kDescent;
	const bool isLeft = align == OverlayTextAlign::LeftBottom || align == OverlayTextAlign::LeftTop;
	const bool isRight = align == OverlayTextAlign::RightBottom || align == OverlayTextAlign::RightTop;
	const DRAWBOT_TextAlignment side = isLeft ? kDRAWBOT_TextAlignment_Left : isRight ? kDRAWBOT_TextAlignment_Right : kDRAWBOT_TextAlignment_Center;
	const std::vector<DRAWBOT_UTF16Char> characters = toUtf16(utf8);
	const auto write = [&](const DRAWBOT_ColorRGBA& color, const Point2D& offset) {
		const Drawn<DRAWBOT_BrushRef> brush(*supplier_.operator->(), "NewBrush", [&](DRAWBOT_BrushRef* out) { return supplier_->NewBrush(supplierRef_, &color, out); });
		const DRAWBOT_PointF32 at{static_cast<float>(anchor.x + offset.x), static_cast<float>(anchor.y + baseline * size + offset.y)};
		drawn(surface_->DrawString(surfaceRef_, brush.get(), font_.get(), characters.data(), &at, side, kDRAWBOT_TextTruncation_None, 0), "DrawString");
	};
	if (shadow_) {
		DRAWBOT_ColorRGBA color = *shadow_;
		color.alpha *= color_.a;
		write(color, shadowOffset_);
	}
	write(toHost(color_), {0, 0});
}

void DrawbotKit::image(const ImageView& image, const Point2D& a, const Point2D& b)
{
	if (!image.valid() || image.desc.components != Components::RGBA || image.desc.depth != BitDepth::UInt8) {
		return;
	}
	// The image's first row lies at `a`, and its first column too.
	const Point2D origin = map_.toPanel(a);
	const Point2D right = map_.toPanel({b.x, a.y});
	const Point2D up = map_.toPanel({a.x, b.y});
	const Point2D u{right.x - origin.x, right.y - origin.y};
	const Point2D v{up.x - origin.x, up.y - origin.y};
	const double area = u.x * v.y - u.y * v.x;
	DRAWBOT_Rect32 clip{};
	drawn(surface_->GetClipBounds(surfaceRef_, &clip), "GetClipBounds");
	const double corners[2][4] = {{origin.x, right.x, up.x, right.x + v.x}, {origin.y, right.y, up.y, right.y + v.y}};
	const auto inside = [](const double (&values)[4], int from, int size) {
		const auto [least, most] = std::minmax_element(std::begin(values), std::end(values));
		const double low = std::clamp(std::floor(*least), static_cast<double>(from), static_cast<double>(from) + size);
		const double high = std::clamp(std::ceil(*most), static_cast<double>(from), static_cast<double>(from) + size);
		return std::pair{static_cast<int>(low), static_cast<int>(high)};
	};
	const auto [left, rightEdge] = inside(corners[0], clip.left, clip.width);
	const auto [top, bottom] = inside(corners[1], clip.top, clip.height);
	const int width = rightEdge - left;
	const int height = bottom - top;
	if (std::abs(area) < 1e-6 || width <= 0 || height <= 0) {
		return;
	}
	DRAWBOT_Boolean isBgra = 0;
	drawn(supplier_->PrefersPixelLayoutBGRA(supplierRef_, &isBgra), "PrefersPixelLayoutBGRA");
	const std::array<std::size_t, 4> order = isBgra != 0 ? std::array<std::size_t, 4>{2, 1, 0, 3} : std::array<std::size_t, 4>{3, 0, 1, 2};
	const RectI bounds = image.desc.bounds;
	const auto place = [](double share, int count) { return std::min(static_cast<int>(share * count), count - 1); };
	std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
	for (int y = 0; y < height; ++y) {
		for (int x = 0; x < width; ++x) {
			const Point2D d{left + x + 0.5 - origin.x, top + y + 0.5 - origin.y};
			const double s = (d.x * v.y - d.y * v.x) / area;
			const double t = (u.x * d.y - u.y * d.x) / area;
			if (s < 0 || t < 0 || s > 1 || t > 1) {
				continue;
			}
			const std::uint8_t* from = image.pixel(bounds.x1 + place(s, bounds.width()), bounds.y1 + place(t, bounds.height()));
			std::uint8_t* to = &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
			for (std::size_t c = 0; from != nullptr && c < 4; ++c) {
				to[c] = from[image.desc.componentOf(order[c])];
			}
		}
	}
	const DRAWBOT_PixelLayout layout = isBgra != 0 ? kDRAWBOT_PixelLayout_32BGRA_Premul : kDRAWBOT_PixelLayout_32ARGB_Premul;
	const Drawn<DRAWBOT_ImageRef> made(*supplier_.operator->(), "NewImageFromBuffer", [&](DRAWBOT_ImageRef* out) {
		return supplier_->NewImageFromBuffer(supplierRef_, width, height, width * 4, layout, pixels.data(), out);
	});
	const DRAWBOT_PointF32 at{static_cast<float>(left), static_cast<float>(top)};
	drawn(surface_->DrawImage(surfaceRef_, made.get(), &at, 1.0f), "DrawImage");
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
