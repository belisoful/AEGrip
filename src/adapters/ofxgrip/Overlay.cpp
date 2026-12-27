// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Overlay.hpp"

#include "Call.hpp"
#include "InstanceActions.hpp"

#include <aegrip/ae/host/SystemServices.hpp>
#include <aegrip/core/Plist.hpp>

#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

/*! The declared values, for the parts of a control. */
class DeclaredValues final : public OverlayParameters {
public:
	DeclaredValues(ImageEffect& effect, UiParameters& native) : effect_(effect), native_(native) {}
	bool getPoint(ParameterId id, Time time, Point2D& out) override;
	bool setPoint(ParameterId id, Time time, const Point2D& value) override;
	bool getNumber(ParameterId id, Time time, double& out) override;
	bool setNumber(ParameterId id, Time, double value) override { return write(id, Value(value)); }
	bool getPath(ParameterId id, Time time, PathData& out) override;
	bool setPath(ParameterId id, Time time, const PathData& value) override;
	bool hostDrawsHandle(ParameterId id) override { return native_.hostDrawsHandle(id); }

private:
	/*! An event works at the current time, which `OverlayGeometry` states in seconds. */
	bool read(ParameterId id, Value& out) const { return effect_.params().read(id, std::nullopt, out).ok(); }
	bool write(ParameterId id, Value value) { return effect_.params().write(id, std::nullopt, std::move(value)).ok(); }

	ImageEffect& effect_;
	UiParameters& native_;
};

bool DeclaredValues::getPoint(ParameterId id, Time, Point2D& out)
{
	Value value;
	if (!read(id, value)) {
		return false;
	}
	if (const Point3D* point = value.tryAs<Point3D>()) {
		out = {point->x, point->y};
		return true;
	}
	if (!value.is<Point2D>()) {
		return false;
	}
	out = value.as<Point2D>();
	return true;
}

bool DeclaredValues::setPoint(ParameterId id, Time, const Point2D& value)
{
	Value current;
	if (!read(id, current)) {
		return false;
	}
	const Point3D* point = current.tryAs<Point3D>();
	return write(id, point != nullptr ? Value(Point3D{value.x, value.y, point->z}) : Value(value));
}

bool DeclaredValues::getNumber(ParameterId id, Time, double& out)
{
	const ParamDeclaration* declared = effect_.params().declaration(id);
	Value value;
	if (declared == nullptr || paramDimensions(declared->type) != 1 || !read(id, value)) {
		return false;
	}
	out = value.toDouble();
	return true;
}

bool DeclaredValues::getPath(ParameterId id, Time, PathData& out)
{
	Value value;
	Bytes bytes;
	if (!read(id, value)) {
		return false;
	}
	if (const Bytes* held = value.tryAs<Bytes>()) {
		bytes = *held;
	} else if (!value.is<std::string>() || !base64Decode(value.as<std::string>(), bytes)) {
		return false;
	}
	if (bytes.empty()) {
		out = PathData();
		return true;
	}
	return PathData::decode(bytes, out).ok();
}

bool DeclaredValues::setPath(ParameterId id, Time, const PathData& value)
{
	const ParamDeclaration* declared = effect_.params().declaration(id);
	return declared != nullptr && write(id, declared->type == ParamType::Blob ? Value(value.encode()) : Value(base64Encode(value.encode())));
}

/*! Stands in for the effect's own control, and gives each event a call. */
class HostedOverlay final : public EffectControl {
public:
	HostedOverlay(UiParameters& params, ObjectSource objects) : EffectControl(params), objects_(std::move(objects)) {}
	/*! Whether the effect has an overlay. */
	bool prepare()
	{
		return run([](OverlayControl&) { return true; });
	}

	bool penDown(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return run([&](OverlayControl& control) { return control.penDown(point, modifiers, geometry); });
	}
	bool penMotion(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return run([&](OverlayControl& control) { return control.penMotion(point, modifiers, geometry); });
	}
	bool penUp(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return run([&](OverlayControl& control) { return control.penUp(point, modifiers, geometry); });
	}
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override
	{
		return run([&](OverlayControl& control) { return control.keyDown(keySymbol, modifiers, geometry); });
	}
	void draw(DrawKit& kit, const OverlayGeometry& geometry) override
	{
		run([&](OverlayControl& control) {
			control.draw(kit, geometry);
			return true;
		});
	}
	int hoveredPart() const noexcept override { return control_ == nullptr ? 0 : control_->hoveredPart(); }
	bool dragging() const noexcept override { return control_ != nullptr && control_->dragging(); }

private:
	/*! Takes the applied effect's object. Its identifier changes with the first change of a duplicate. */
	void follow();
	template <typename Work>
	bool run(const Work& work);

	ObjectSource objects_;
	std::string id_;
	std::shared_ptr<ImageEffect> object_;
	std::unique_ptr<DeclaredValues> values_;
	std::unique_ptr<OverlayControl> control_;
};

void HostedOverlay::follow()
{
	const std::string& id = params().instance().id();
	if ((object_ != nullptr && id == id_) || dragging()) {
		return;
	}
	std::shared_ptr<ImageEffect> object = objects_(id);
	auto values = std::make_unique<DeclaredValues>(*object, params());
	control_ = InstanceActions::createOverlay(*object, *values);
	values_ = std::move(values);
	object_ = std::move(object);
	id_ = id;
}

template <typename Work>
bool HostedOverlay::run(const Work& work)
{
	const std::unique_ptr<NativeValues> values = adapters::valuesOf(params());
	Call call(params().profile());
	call.values = values.get();
	const CallScope scope(call);
	follow();
	if (control_ == nullptr) {
		return false;
	}
	control_->clock = clock;
	control_->doubleClickInterval = doubleClickInterval;
	control_->doubleClickPixels = doubleClickPixels;
	control_->macConvention = macConvention;
	const bool changed = work(*control_);
	if (changed && values->writes()) {
		if (Error error = InstanceActions::flush(*object_)) {
			systemLog().warning("The effect did not save what a gesture changed: " + error.describe());
		}
	}
	return changed;
}

}  // namespace

std::unique_ptr<EffectControl> makeOverlay(UiParameters& params, ObjectSource objects)
{
	auto overlay = std::make_unique<HostedOverlay>(params, std::move(objects));
	return overlay->prepare() ? std::move(overlay) : nullptr;
}

AEGRIP_OFXGRIP_NAMESPACE_END
