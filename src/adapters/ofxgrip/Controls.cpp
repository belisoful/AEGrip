// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Controls.hpp"

#include <aegrip/ae/ui/RowContent.hpp>
#include <aegrip/ae/ui/ValueControls.hpp>

#include <string>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

constexpr WindowSize kLabelRow{240, 18};

std::string readText(const UiParameters& params, ParameterId id)
{
	return adapters::textOf(params.reader().read(id));
}

Error writeText(UiParameters& params, const LoweredParam& param, std::string text, bool isEnd, const RowEdited& edited)
{
	if (Error error = params.writer().write(param.ids.front(), adapters::textValue(std::move(text)))) {
		return error;
	}
	return isEnd ? edited(params, param) : Error::none();
}

std::vector<CurveChannel> channelsOf(const ParamDeclaration& declared)
{
	std::vector<CurveChannel> channels;
	for (std::size_t i = 0; i < static_cast<std::size_t>(std::max(1, declared.curves)); ++i) {
		const std::string number = std::to_string(i + 1);
		const bool isNamed = i < declared.dimensionLabels.size() && !declared.dimensionLabels[i].empty();
		channels.push_back({number, isNamed ? declared.dimensionLabels[i] : declared.curves > 1 ? "Curve " + number : std::string()});
	}
	return channels;
}

std::unique_ptr<EffectControl> makeCurves(UiParameters& params, const LoweredParam& param, RowEdited edited)
{
	const ParamDeclaration& declared = *param.declared;
	const std::vector<CurveChannel> channels = channelsOf(declared);
	const double low = declared.curveRange.x;
	const double span = declared.curveRange.y - low;
	ValueAccess<CurveSet> access;
	access.read = [&params, &param, channels, low, span] {
		std::vector<std::vector<Point2D>> curves;
		if (!parseCurveText(readText(params, param.ids.front()), curves)) {
			curves = LoweredEffect::initialCurves(*param.declared);
		}
		CurveSet set;
		for (std::size_t i = 0; i < std::min(curves.size(), channels.size()); ++i) {
			for (Point2D& point : curves[i]) {
				point.x = (point.x - low) / span;
			}
			// A curve without points runs from the lowest value to the highest, as the neutral one does.
			if (!curves[i].empty()) {
				set.setCurve(channels[i].key, CurveData(curves[i], CurveRole::Remap, CurveDomain::Linear));
			}
		}
		return set;
	};
	access.write = [&params, &param, channels, low, span, edited = std::move(edited)](const CurveSet& set, bool isEnd) {
		std::vector<std::vector<Point2D>> curves(channels.size());
		for (std::size_t i = 0; i < channels.size(); ++i) {
			const CurveData* curve = set.curve(channels[i].key);
			curves[i] = (curve == nullptr ? CurveData() : *curve).points();
			for (Point2D& point : curves[i]) {
				point.x = low + point.x * span;
			}
		}
		return writeText(params, param, curveText(curves), isEnd, edited);
	};
	return makeCurvesControl(params, channels, std::move(access));
}

}  // namespace

WindowSize rowSize(const ParamDeclaration& declared) noexcept
{
	if (declared.type == ParamType::Parametric) {
		return curvesRow(static_cast<std::size_t>(std::max(1, declared.curves)));
	}
	if (declared.type != ParamType::String) {
		return {};
	}
	return declared.stringMode == StringMode::Label ? kLabelRow : kTextRow;
}

std::unique_ptr<EffectControl> makeRow(UiParameters& params, const LoweredParam& param, RowEdited edited)
{
	const ParamDeclaration& declared = *param.declared;
	if (declared.type == ParamType::Parametric) {
		return makeCurves(params, param, std::move(edited));
	}
	if (declared.type != ParamType::String) {
		return nullptr;
	}
	if (declared.stringMode == StringMode::Label) {
		auto row = std::make_shared<CaptionRow>();
		return std::make_unique<ContentControl>(params, row, [shown = row.get(), &params, id = param.ids.front()] { shown->setText(readText(params, id)); });
	}
	ValueAccess<std::string> access;
	access.read = [&params, id = param.ids.front()] { return readText(params, id); };
	access.write = [&params, &param, edited = std::move(edited)](const std::string& text, bool isEnd) { return writeText(params, param, text, isEnd, edited); };
	const bool multiline = declared.stringMode == StringMode::MultiLine || declared.stringMode == StringMode::RichText;
	return makeTextControl(params, declared.label.empty() ? declared.name : declared.label, multiline, std::move(access));
}

AEGRIP_OFXGRIP_NAMESPACE_END
