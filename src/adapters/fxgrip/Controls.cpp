// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Controls.hpp"

#include "../shared/NativeValues.hpp"

#include <aegrip/ae/host/SystemServices.hpp>
#include <aegrip/ae/ui/RowContent.hpp>
#include <aegrip/ae/ui/ValueControls.hpp>
#include <aegrip/core/Path.hpp>

#include <algorithm>
#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

constexpr WindowSize kCaptionRow{240, 18};

/*! The text of a parameter in one event of its row. */
std::string readText(const UiParameters& params, ParameterId id)
{
	return textOf(params.reader().read(id));
}

/*! The access of an editor to a parameter that holds its value as text. */
template <typename T>
ValueAccess<T> textAccess(UiParameters& params, ParameterId id, const GestureEnd& ended)
{
	ValueAccess<T> access;
	access.read = [&params, id] {
		T value;
		const std::string text = readText(params, id);
		if constexpr (std::is_same_v<T, std::string>) {
			value = text;
		} else if (Error error = T::fromText(text, value)) {
			// The editor starts over from the default, and the text stays until an edit replaces it.
			value = T{};
			static_cast<void>(T::fromText({}, value));
		}
		return value;
	};
	access.write = [&params, id, ended](const T& value, bool isEnd) {
		std::string text;
		if constexpr (std::is_same_v<T, std::string>) {
			text = value;
		} else {
			text = value.toText();
		}
		if (Error error = params.writer().write(id, textValue(std::move(text)))) {
			return error;
		}
		return isEnd ? ended(params, {id}) : Error::none();
	};
	return access;
}

/*! The values a control over the layer reads and writes, on its canvas. */
class CanvasValues final : public OverlayParameters {
public:
	CanvasValues(UiParameters& native, const LoweredManifest& lowered) : native_(native), lowered_(lowered) {}
	bool getPoint(ParameterId id, Time time, Point2D& out) override { return native_.getPoint(id, time, out); }
	bool setPoint(ParameterId id, Time time, const Point2D& value) override { return note(id, native_.setPoint(id, time, value)); }
	bool getNumber(ParameterId id, Time time, double& out) override;
	bool setNumber(ParameterId id, Time time, double value) override;
	bool getPath(ParameterId id, Time time, PathData& out) override;
	bool setPath(ParameterId id, Time time, const PathData& value) override;
	bool hostDrawsHandle(ParameterId id) override { return native_.hostDrawsHandle(id); }

	std::set<ParameterId> takeChanged() { return std::exchange(changed_, {}); }

private:
	/*! Whether the manifest's number is Adobe's, with a factor or an offset between them. */
	const LoweredParameter* number(ParameterId id) const;
	bool note(ParameterId id, bool written)
	{
		if (written) {
			changed_.insert(id);
		}
		return written;
	}

	UiParameters& native_;
	const LoweredManifest& lowered_;
	std::set<ParameterId> changed_;
};

const LoweredParameter* CanvasValues::number(ParameterId id) const
{
	const LoweredParameter* parameter = lowered_.find(id);
	return parameter != nullptr && (parameter->type == ParamType::FloatSlider || parameter->type == ParamType::Popup) ? parameter : nullptr;
}

bool CanvasValues::getNumber(ParameterId id, Time time, double& out)
{
	const LoweredParameter* parameter = number(id);
	if (parameter == nullptr) {
		return native_.getNumber(id, time, out);
	}
	const Value value = lowered_.fromNative(*parameter, {native_.reader().read(id), std::nullopt}, {});
	out = value.toDouble(0);
	return !value.is<std::string>();
}

bool CanvasValues::setNumber(ParameterId id, Time time, double value)
{
	const LoweredParameter* parameter = number(id);
	if (parameter == nullptr) {
		return note(id, native_.setNumber(id, time, value));
	}
	const bool takesNumber = parameter->spec.type != ParameterType::FontMenu && native_.isWritable();
	const Result<NativeValue> native = lowered_.toNative(*parameter, parameter->type == ParamType::Popup ? Value(static_cast<int>(value)) : Value(value), {});
	return takesNumber && native && note(id, native_.writer().write(id, native.value().main).ok());
}

bool CanvasValues::getPath(ParameterId id, Time, PathData& out)
{
	const LoweredParameter* parameter = lowered_.find(id);
	return parameter != nullptr && parameter->type == ParamType::Arbitrary && PathData::fromText(readText(native_, id), out).ok();
}

bool CanvasValues::setPath(ParameterId id, Time, const PathData& value)
{
	const LoweredParameter* parameter = lowered_.find(id);
	return parameter != nullptr && parameter->type == ParamType::Arbitrary && native_.isWritable() && note(id, native_.writer().write(id, textValue(value.toText())).ok());
}

/*! Stands in for the author's control. */
class HostedOverlay final : public EffectControl {
public:
	HostedOverlay(UiParameters& params, const LoweredManifest& lowered, const OverlayMaker& maker, GestureEnd ended) : EffectControl(params), values_(params, lowered), control_(maker(values_)), ended_(std::move(ended)) {}
	bool isEmpty() const noexcept { return control_ == nullptr; }

	bool penDown(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return after(author().penDown(point, modifiers, geometry)); }
	bool penMotion(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return after(author().penMotion(point, modifiers, geometry)); }
	bool penUp(const Point2D& point, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return after(author().penUp(point, modifiers, geometry)); }
	bool keyDown(int keySymbol, OverlayModifiers modifiers, const OverlayGeometry& geometry) override { return after(author().keyDown(keySymbol, modifiers, geometry)); }
	void draw(DrawKit& kit, const OverlayGeometry& geometry) override { author().draw(kit, geometry); }
	int hoveredPart() const noexcept override { return control_->hoveredPart(); }
	bool dragging() const noexcept override { return control_->dragging(); }

private:
	OverlayControl& author()
	{
		control_->clock = clock;
		control_->doubleClickInterval = doubleClickInterval;
		control_->doubleClickPixels = doubleClickPixels;
		control_->macConvention = macConvention;
		return *control_;
	}
	/*! Reports a gesture that ended. */
	bool after(bool result)
	{
		if (control_->dragging() || !params().isWritable()) {
			return result;
		}
		const std::set<ParameterId> changed = values_.takeChanged();
		if (changed.empty()) {
			return result;
		}
		if (Error error = ended_(params(), changed)) {
			systemLog().warning("The effect did not follow a gesture over the layer: " + error.describe());
		}
		return true;
	}

	CanvasValues values_;
	std::unique_ptr<OverlayControl> control_;
	GestureEnd ended_;
};

std::unique_ptr<EffectControl> makeCaption(UiParameters& params, const ParameterSpec& spec)
{
	auto row = std::make_shared<CaptionRow>(spec.type == ParameterType::Banner ? CaptionStyle::Banner : CaptionStyle::Plain);
	return std::make_unique<ContentControl>(params, row, [shown = row.get(), &params, id = spec.id] { shown->setText(readText(params, id)); });
}

std::unique_ptr<EffectControl> makeCustomRow(UiParameters& params, ParameterId id, const CustomViewMaker& custom, const GestureEnd& ended)
{
	const ValueAccess<std::string> access = textAccess<std::string>(params, id, ended);
	const auto closed = [] { return Error::make(ErrorCode::WrongPhase, "The panel of the view is closed"); };
	// The author can keep both functions for longer than the panel lives.
	const CustomValue value{[lifetime = params.lifetime(), read = access.read, closed] {
		if (lifetime.expired()) {
			throw AEGripException(closed());
		}
		return read();
	}, [&params, lifetime = params.lifetime(), write = access.write, closed](const std::string& text, bool isEnd) {
		if (lifetime.expired()) {
			return closed();
		}
		return params.isWritable() ? write(text, isEnd) : Error::make(ErrorCode::WrongPhase, "A view writes its parameter in an event alone");
	}};
	const CustomView view = custom(id, value);
	if (view.content == nullptr) {
		return nullptr;
	}
	return std::make_unique<ContentControl>(params, view.content, [show = view.show, read = value.read] {
		if (show) {
			show(read());
		}
	});
}

}  // namespace

WindowSize rowSize(const ParameterSpec& spec) noexcept
{
	switch (spec.type) {
	case ParameterType::Gradient:
		return kGradientRow;
	case ParameterType::Curves:
		return curvesRow(spec.curves.size());
	case ParameterType::Histogram:
		return kHistogramRow;
	case ParameterType::ObjectTracker:
		return kTrackerRow;
	case ParameterType::String:
		return kTextRow;
	case ParameterType::Banner:
	case ParameterType::Status:
	case ParameterType::Capsule:
		return kCaptionRow;
	case ParameterType::Divider:
		return {kCaptionRow.width, static_cast<double>(std::max(4, DividerLayout::fromMeta(spec.meta).height()))};
	case ParameterType::Custom: {
		const auto side = [&spec](const char* key) {
			const auto found = spec.meta.find(key);
			return found == spec.meta.end() ? 0.0 : std::clamp(found->second.toDouble(0), 0.0, 4096.0);
		};
		const WindowSize view{side("viewWidth"), side("viewHeight")};
		return view.width >= 1 && view.height >= 1 ? view : WindowSize{};
	}
	default:
		return {};
	}
}

std::unique_ptr<EffectControl> makeRow(UiParameters& params, const ParameterSpec& spec, const CustomViewMaker& custom, GestureEnd ended)
{
	switch (spec.type) {
	case ParameterType::Gradient:
		return makeGradientControl(params, textAccess<GradientData>(params, spec.id, ended));
	case ParameterType::Curves:
		return makeCurvesControl(params, spec.curves, textAccess<CurveSet>(params, spec.id, ended));
	case ParameterType::Histogram:
		return makeHistogramControl(params, textAccess<HistogramLevels>(params, spec.id, ended));
	case ParameterType::ObjectTracker:
		return makeTrackerControl(params, textAccess<ObjectTrackerData>(params, spec.id, ended));
	case ParameterType::String: {
		const auto lines = spec.meta.find("multiline");
		return makeTextControl(params, labelIn(spec, hostNameOf(params.profile())), lines != spec.meta.end() && lines->second.toBool(false), textAccess<std::string>(params, spec.id, ended));
	}
	case ParameterType::Custom:
		return rowSize(spec).width > 0 ? makeCustomRow(params, spec.id, custom, ended) : nullptr;
	case ParameterType::Banner:
	case ParameterType::Status:
	case ParameterType::Capsule:
		return makeCaption(params, spec);
	case ParameterType::Divider:
		return std::make_unique<ContentControl>(params, std::make_shared<DividerRow>(DividerLayout::fromMeta(spec.meta)));
	default:
		return nullptr;
	}
}

std::unique_ptr<EffectControl> makeOverlay(UiParameters& params, const LoweredManifest& lowered, const OverlayMaker& maker, GestureEnd ended)
{
	auto overlay = std::make_unique<HostedOverlay>(params, lowered, maker, std::move(ended));
	return overlay->isEmpty() ? nullptr : std::move(overlay);
}

AEGRIP_FXGRIP_NAMESPACE_END
