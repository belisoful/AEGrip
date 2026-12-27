// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Drawbot.hpp
	@brief The overlay model's drawing kit over Adobe's Drawbot suites.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/ui/ControlSession.hpp>
#include <aegrip/raw/Adobe.hpp>

#include <functional>
#include <optional>
#include <string>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! An object of the host's supplier, released with this one. */
template <typename Ref>
class Drawn {
public:
	Drawn() = default;
	/*! `make` puts a new object in the place it gets. */
	template <typename Make>
	Drawn(const DRAWBOT_SupplierSuite1& supplier, const char* function, const Make& make) : supplier_(&supplier)
	{
		require(static_cast<PF_Err>(make(&ref_)), function);
	}
	~Drawn() { reset(); }
	Drawn(Drawn&& other) noexcept : supplier_(other.supplier_), ref_(std::exchange(other.ref_, nullptr)) {}
	Drawn& operator=(Drawn&& other) noexcept
	{
		if (this != &other) {
			reset();
			supplier_ = other.supplier_;
			ref_ = std::exchange(other.ref_, nullptr);
		}
		return *this;
	}
	Ref get() const noexcept { return ref_; }

private:
	void reset() noexcept
	{
		if (ref_ != nullptr) {
			supplier_->ReleaseObject(reinterpret_cast<DRAWBOT_ObjectRef>(ref_));
			ref_ = nullptr;
		}
	}
	const DRAWBOT_SupplierSuite1* supplier_{nullptr};
	Ref ref_{nullptr};
};

/*! Draws in a panel during its draw event. It takes canvas coordinates and turns each point into the
    panel's pixels, so a shape follows a layer that is moved, turned, or in perspective. */
class DrawbotKit final : public DrawKit {
public:
	/*! `isOverlay` turns on the shadow that After Effects draws under its own overlays. Other drawings are
	    cut at the edge of the canvas. */
	DrawbotKit(const PF_InData& in, DRAWBOT_DrawRef reference, const CanvasMap& map, bool isOverlay);
	~DrawbotKit() override;
	DrawbotKit(const DrawbotKit&) = delete;
	DrawbotKit& operator=(const DrawbotKit&) = delete;

	/*! The number of device pixels in a panel pixel, at least 1. */
	double screenPixelRatio() const;

	OverlayColor standardColor(OverlayColorRole role) override;
	void setColor(const OverlayColor& color) override { color_ = color; }
	void setLineWidth(float width) override { width_ = width > 0 ? width : 1.0f; }
	void setStipple(OverlayStipple pattern) override { stipple_ = pattern; }
	void lines(const std::vector<Point2D>& points) override;
	void lineStrip(const std::vector<Point2D>& points) override { stroke(points, false); }
	void lineLoop(const std::vector<Point2D>& points) override { stroke(points, true); }
	void rectangle(const Point2D& a, const Point2D& b) override { polygon({a, {b.x, a.y}, b, {a.x, b.y}}); }
	void polygon(const std::vector<Point2D>& points) override;
	void ellipse(const Point2D& a, const Point2D& b) override;
	/*! Drawbot gives no measure of a text, so the vertical places use a font's usual proportions. */
	void text(const std::string& utf8, const Point2D& position, OverlayTextAlign align) override;
	Point2D textSize(const std::string& utf8) override;
	/*! The image is sampled at the panel's pixels. In perspective its inside is only near the right place. */
	void image(const ImageView& image, const Point2D& a, const Point2D& b) override;

private:
	using Path = Drawn<DRAWBOT_PathRef>;

	Path newPath() const;
	/*! Adds a run of canvas points to a path, moved by some panel pixels. */
	void add(const Path& path, const Point2D* points, std::size_t count, bool closed, const Point2D& offset) const;
	void stroke(const std::vector<Point2D>& points, bool closed);
	/*! Strokes what `fill` puts into a path, over its shadow. */
	void strokePath(const std::function<void(const Path& path, const Point2D& offset)>& fill);
	void strokeOnce(const Path& path, const DRAWBOT_ColorRGBA& color);
	float fontSize();

	Suite<DRAWBOT_DrawbotSuite1> drawbot_;
	Suite<DRAWBOT_SupplierSuite1> supplier_;
	Suite<DRAWBOT_SurfaceSuite2> surface_;
	Suite<DRAWBOT_PathSuite1> paths_;
	Suite<DRAWBOT_PenSuite1> pens_;
	Suite<PF_EffectCustomUIOverlayThemeSuite1> theme_;
	const CanvasMap& map_;
	bool isOverlay_;
	DRAWBOT_SupplierRef supplierRef_{nullptr};
	DRAWBOT_SurfaceRef surfaceRef_{nullptr};
	std::optional<DRAWBOT_ColorRGBA> shadow_;
	Point2D shadowOffset_;
	Drawn<DRAWBOT_FontRef> font_;
	float fontSize_{0};
	OverlayColor color_;
	float width_{1};
	OverlayStipple stipple_{OverlayStipple::Solid};
};

/*! The drawing reference of a panel, or null where the host lets nothing be drawn. */
DRAWBOT_DrawRef drawingReference(const PF_InData& in, PF_ContextH context);

}  // namespace bridge

AEGRIP_NAMESPACE_END
