// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Lowering.hpp"

#include "Controls.hpp"

#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/ae/features/SceneReading.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <locale>
#include <memory>
#include <set>
#include <sstream>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using adapters::kMostInteger;
using adapters::kNoLimit;
using adapters::nativeName;
using adapters::ParameterText;
using adapters::pointFromNative;
using adapters::pointToNative;
using adapters::popupLabel;
using adapters::textOf;
using adapters::textValue;
using adapters::TextType;
using Native = aegrip::ParamType;

namespace {

[[noreturn]] void refuse(const std::string& why, const std::string& name)
{
	throw AEGripException(Error::make(ErrorCode::InvalidManifest, why).with("parameter", name));
}

std::string labelOf(const ParamDeclaration& d)
{
	return d.label.empty() ? d.name : d.label;
}

/*! The names of a parameter's numbers after the first. */
std::string partLabel(const ParamDeclaration& d, std::size_t part)
{
	static constexpr std::array<const char*, 3> letters{"X", "Y", "Z"};
	return part < d.dimensionLabels.size() && !d.dimensionLabels[part].empty() ? d.dimensionLabels[part] : letters[part];
}

bool isNumbers(ParamType type) noexcept
{
	return paramDimensions(type) >= 1 && type != ParamType::RGB && type != ParamType::RGBA && type != ParamType::Boolean && type != ParamType::Choice;
}

bool isFraction(const ParamDeclaration& d) noexcept
{
	return d.defaultCoordinates == CoordinateSystem::Normalised;
}

bool measuresPixels(DoubleType type) noexcept
{
	return type >= DoubleType::X;
}

std::vector<double> startNumbers(const ParamDeclaration& d)
{
	std::vector<double> numbers = detail::valueNumbers(d.defaultValue);
	numbers.resize(static_cast<std::size_t>(std::max(1, paramDimensions(d.type))), 0.0);
	return numbers;
}

double limitAt(const std::vector<double>& limits, std::size_t part, double none)
{
	return part < limits.size() && std::isfinite(limits[part]) ? limits[part] : none;
}

std::vector<PopupEntry> entriesOf(const ParamDeclaration& d)
{
	std::vector<PopupEntry> entries;
	std::set<std::string> keys;
	for (std::size_t i = 0; i < d.options.size(); ++i) {
		const ChoiceEntry& option = d.options[i];
		std::string key = option.value.empty() ? option.label : option.value;
		if (!keys.insert(key).second) {
			key += '#' + std::to_string(i);
			keys.insert(key);
		}
		entries.push_back({std::move(key), popupLabel(option.label.empty() ? option.value : option.label)});
	}
	return entries;
}

int optionIndex(const ParamDeclaration& d, const std::string& value)
{
	const auto found = std::find_if(d.options.begin(), d.options.end(), [&](const ChoiceEntry& each) { return each.value == value; });
	return found == d.options.end() ? -1 : static_cast<int>(found - d.options.begin());
}

/*! A menu's first row, from 0. */
int startIndex(const ParamDeclaration& d)
{
	const int index = d.type == ParamType::StrChoice ? (d.defaultValue.is<std::string>() ? optionIndex(d, d.defaultValue.as<std::string>()) : 0) : d.defaultValue.toInt(0);
	return std::clamp(index, 0, std::max(0, static_cast<int>(d.options.size()) - 1));
}

RGBA colorOf(const Value& value)
{
	if (const RGB* color = value.tryAs<RGB>()) {
		return {color->r, color->g, color->b, 1};
	}
	return value.is<RGBA>() ? value.as<RGBA>() : RGBA{0, 0, 0, 1};
}

std::string startText(const ParamDeclaration& d)
{
	if (d.type == ParamType::Parametric) {
		return curveText(LoweredEffect::initialCurves(d));
	}
	if (const Bytes* bytes = d.defaultValue.tryAs<Bytes>()) {
		return {bytes->begin(), bytes->end()};
	}
	return d.defaultValue.is<std::string>() ? d.defaultValue.as<std::string>() : std::string();
}

/*! Two keyframes of curves, blended point by point where they have the same points. */
std::string blendCurves(std::string_view left, std::string_view right, double amount)
{
	std::vector<std::vector<Point2D>> a;
	std::vector<std::vector<Point2D>> b;
	const auto matches = [](const std::vector<Point2D>& x, const std::vector<Point2D>& y) { return x.size() == y.size(); };
	if (!parseCurveText(left, a) || !parseCurveText(right, b) || !std::equal(a.begin(), a.end(), b.begin(), b.end(), matches)) {
		return std::string(amount < 1 ? left : right);
	}
	for (std::size_t c = 0; c < a.size(); ++c) {
		for (std::size_t i = 0; i < a[c].size(); ++i) {
			a[c][i] = {std::lerp(a[c][i].x, b[c][i].x, amount), std::lerp(a[c][i].y, b[c][i].y, amount)};
		}
	}
	return curveText(a);
}

/*! `limits` applies to one number of the parameter. */
template <typename Builder>
void declareRange(Builder& builder, const ParamDeclaration& d, std::size_t part, double shown)
{
	const double most = paramIsInteger(d.type) ? kMostInteger : kNoLimit;
	const auto held = [&](double value) { return std::clamp(value * shown, -most, most); };
	const double start = startNumbers(d)[part];
	// A transition runs from 0 to 1.
	const double min = held(d.hostControlled ? 0 : limitAt(d.minimum, part, -most));
	const double max = held(d.hostControlled ? 1 : limitAt(d.maximum, part, most));
	if (!(min < max)) {
		refuse("The range of a number is empty", d.name);
	}
	builder.range(min, max);
	const double low = held(limitAt(d.displayMinimum, part, limitAt(d.minimum, part, std::min(0.0, start))));
	const double high = held(limitAt(d.displayMaximum, part, limitAt(d.maximum, part, std::max(d.doubleType == DoubleType::Scale ? 4.0 : 100.0, start * 2))));
	const double sliderMin = std::clamp(low, min, max);
	const double sliderMax = std::clamp(high, min, max);
	if (sliderMin < sliderMax) {
		builder.slider(sliderMin, sliderMax);
	}
}

void putNumber(std::string& out, double value)
{
	std::array<char, 32> text{};
	const auto end = std::to_chars(text.data(), text.data() + text.size(), value);
	out.append(text.data(), end.ptr);
}

}  // namespace

// ---- curves -----------------------------------------------------------------------------------------------

std::string curveText(const std::vector<std::vector<Point2D>>& curves)
{
	std::string out;
	for (const std::vector<Point2D>& curve : curves) {
		for (const Point2D& point : curve) {
			putNumber(out, point.x);
			out += ' ';
			putNumber(out, point.y);
			out += ' ';
		}
		out += ';';
	}
	return out;
}

bool parseCurveText(std::string_view text, std::vector<std::vector<Point2D>>& curves)
{
	curves.clear();
	while (!text.empty()) {
		const std::size_t end = text.find(';');
		if (end == std::string_view::npos) {
			return false;
		}
		// The host can set another locale, whose decimal sign is a comma.
		std::istringstream numbers{std::string(text.substr(0, end))};
		numbers.imbue(std::locale::classic());
		std::vector<Point2D>& curve = curves.emplace_back();
		Point2D point;
		while (numbers >> point.x) {
			if (!(numbers >> point.y)) {
				return false;
			}
			curve.push_back(point);
		}
		if (!numbers.eof()) {
			return false;
		}
		text.remove_prefix(end + 1);
	}
	return true;
}

std::vector<std::vector<Point2D>> LoweredEffect::initialCurves(const ParamDeclaration& declared)
{
	std::vector<std::vector<Point2D>> curves = declared.curvePoints;
	curves.resize(static_cast<std::size_t>(std::max(1, declared.curves)));
	return curves;
}

// ---- the description ----------------------------------------------------------------------------------------

LoweredEffect::LoweredEffect(EffectDescriptor effect, EffectKind context, std::deque<ParamDeclaration> params, std::deque<ClipDeclaration> clips, ParameterIds& ids)
: effect_(std::move(effect)), context_(context), declarations_(std::move(params)), clipDeclarations_(std::move(clips))
{
	noteOmissions();
	for (const ParamDeclaration& declared : declarations_) {
		if (declared.type == ParamType::Page) {
			omissions_.push_back("The page " + declared.name + " lays out nothing");
			continue;
		}
		params_.push_back(lower(declared, ids));
	}
	for (const ClipDeclaration& declared : clipDeclarations_) {
		LoweredClip clip{&declared, kParameterIdRoot};
		// The effect sits on one layer. A generator reads none.
		if (!clips_.empty() || context_ == EffectKind::Generator) {
			if (const Error error = ids.resolve("clip." + declared.name, clip.layer)) {
				throw AEGripException(error);
			}
		}
		clips_.push_back(clip);
	}
}

void LoweredEffect::noteOmissions()
{
	const auto note = [this](bool asked, const char* what) {
		if (asked) {
			omissions_.emplace_back(what);
		}
	};
	const auto offers = [this](EffectKind kind) { return std::find(effect_.contexts.begin(), effect_.contexts.end(), kind) != effect_.contexts.end(); };
	note(offers(EffectKind::Retimer), "Adobe's hosts have no retimer effects");
	note(offers(EffectKind::Paint), "Adobe's hosts have no paint effects of this kind");
	note(!effect_.cpuRender, "Adobe's hosts ask for CPU renders, which the effect does not declare");
	note(effect_.sequentialRender != SequentialRender::No, "Adobe's hosts render frames in any order");
	note(effect_.colourManagement, "Adobe's hosts convert the colors themselves and name no color space");
	note(effect_.openCLRender, "The OpenCL render is not used");
	for (const ClipDeclaration& clip : clipDeclarations_) {
		if (std::find(clip.components.begin(), clip.components.end(), Components::RGBA) == clip.components.end()) {
			omissions_.push_back("The clip " + clip.name + " gives RGBA images, which it does not declare");
		}
	}
}

LoweredParam LoweredEffect::lower(const ParamDeclaration& declared, ParameterIds& ids) const
{
	LoweredParam out;
	out.declared = &declared;
	out.ids = {declared.id};
	const auto part = [&](const char* suffix) {
		ParameterId id = kParameterIdNone;
		if (const Error error = ids.resolve(declared.name + suffix, id)) {
			throw AEGripException(error);
		}
		out.ids.push_back(id);
	};
	const bool isPoint = declared.doubleType == DoubleType::XYAbsolute;
	const std::vector<double> start = startNumbers(declared);
	const bool atOrigin = std::all_of(start.begin(), start.end(), [](double each) { return each == 0; });
	switch (declared.type) {
	case ParamType::Double:
		// Adobe's angle control has no range.
		out.type = declared.doubleType == DoubleType::Angle && declared.minimum.empty() && declared.maximum.empty() ? Native::Angle : Native::FloatSlider;
		out.shown = declared.hostControlled ? 100 : 1;
		break;
	case ParamType::Double2D:
	case ParamType::Double3D:
		if (isPoint) {
			out.type = declared.type == ParamType::Double2D ? Native::Point : Native::Point3D;
			if (!isFraction(declared) && !atOrigin) {
				refuse("Adobe states the default of a point as a fraction of the layer. Declare CoordinateSystem::Normalised", declared.name);
			}
			break;
		}
		[[fallthrough]];
	case ParamType::Integer:
	case ParamType::Integer2D:
	case ParamType::Integer3D:
		out.type = Native::FloatSlider;
		if (paramDimensions(declared.type) > 1) {
			part(".y");
		}
		if (paramDimensions(declared.type) > 2) {
			part(".z");
		}
		break;
	case ParamType::RGB:
		out.type = Native::Color;
		break;
	case ParamType::RGBA:
		out.type = Native::Color;
		part(".a");
		break;
	case ParamType::Boolean:
		out.type = Native::Checkbox;
		break;
	case ParamType::Choice:
	case ParamType::StrChoice:
		out.type = Native::Popup;
		if (declared.options.empty()) {
			refuse("A choice needs an option", declared.name);
		}
		break;
	case ParamType::PushButton:
		out.type = Native::Button;
		break;
	case ParamType::Group:
		out.type = Native::TopicStart;
		part(".end");
		break;
	default:
		out.type = Native::Arbitrary;
		break;
	}
	if (out.type == Native::FloatSlider && measuresPixels(declared.doubleType) && isFraction(declared) && !atOrigin) {
		refuse("Adobe has no slider whose default is a fraction of the layer. Declare the default in pixels", declared.name);
	}
	return out;
}

void LoweredEffect::describe(aegrip::EffectDescriptor& native, bool gpu) const
{
	native.name = nativeName(effect_.label);
	native.category = nativeName(effect_.grouping.empty() ? "AEGrip" : effect_.grouping);
	native.about = effect_.description;
	const auto supports = [this](BitDepth depth) { return std::find(effect_.depths.begin(), effect_.depths.end(), depth) != effect_.depths.end(); };
	native.depth = supports(BitDepth::Float) || supports(BitDepth::Half) ? DeepestDepth::Float : supports(BitDepth::UInt16) ? DeepestDepth::Sixteen : DeepestDepth::Eight;
	native.multiFrameRendering = effect_.threadSafety == ThreadSafety::FullySafe;
	// An effect in this model reads a parameter at any time without saying so. The host tracks each read.
	native.readsOtherTimes = true;
	native.variesOverTime = effect_.frameVarying;
	native.expandsOutput = true;
	native.mixesDependencies = true;
	native.updatesParameterUI = true;
	native.drawsOverlay = effect_.overlay;
	native.rendersOnGpu = gpu && native.depth == DeepestDepth::Float;
	native.state = InstanceState{};
	native.readsCamera = native.readsLights = std::any_of(params_.begin(), params_.end(), [](const LoweredParam& each) { return each.declared->name == kSceneCompositionKey; });
}

void LoweredEffect::declare(ParamDeclarations& native, const Interpolate& interpolate) const
{
	for (const LoweredClip& clip : clips_) {
		if (clip.layer != kParameterIdRoot) {
			const std::string& label = clip.declared->label.empty() ? clip.declared->name : clip.declared->label;
			native.layer(clip.layer, nativeName(label)).key("clip." + clip.declared->name).notifies();
		}
	}
	declareChildren(native, {}, interpolate);
}

void LoweredEffect::declareChildren(ParamDeclarations& native, const std::string& parent, const Interpolate& interpolate) const
{
	for (const LoweredParam& param : params_) {
		if (param.declared->parent == parent) {
			declareOne(native, param, interpolate);
		}
	}
}

void LoweredEffect::declareOne(ParamDeclarations& native, const LoweredParam& param, const Interpolate& interpolate) const
{
	const ParamDeclaration& d = *param.declared;
	const std::string name = nativeName(labelOf(d));
	const std::vector<double> start = startNumbers(d);
	switch (param.type) {
	case Native::FloatSlider:
		for (std::size_t part = 0; part < param.ids.size(); ++part) {
			const std::string label = param.ids.size() == 1 ? name : nativeName(labelOf(d) + ' ' + partLabel(d, part));
			if (paramIsInteger(d.type)) {
				auto slider = native.integerSlider(param.ids[part], label);
				declareRange(slider, d, part, param.shown);
				slider.defaultValue(static_cast<int>(start[part]));
				continue;
			}
			auto slider = native.floatSlider(param.ids[part], label);
			declareRange(slider, d, part, param.shown);
			slider.precision(std::clamp(d.digits.value_or(2), 0, 4)).defaultValue(start[part] * param.shown);
			if (param.shown != 1) {
				slider.display(SliderDisplay::Percent);
			}
		}
		break;
	case Native::Angle:
		// OpenFX's angles turn counterclockwise, and Adobe's clockwise.
		native.angle(param.ids[0], name).defaultValue(start[0] == 0 ? 0.0 : -start[0]);
		break;
	case Native::Checkbox:
	{
		auto box = native.checkbox(param.ids[0], name).defaultValue(d.defaultValue.toBool(false));
		if (d.name == kSceneCompositionKey) {
			box.needs(Capability::CompositionScene);
		}
		break;
	}
	case Native::Popup: {
		const std::vector<PopupEntry> entries = entriesOf(d);
		native.popup(param.ids[0], name, entries).defaultEntry(entries[static_cast<std::size_t>(startIndex(d))].key);
		break;
	}
	case Native::Color: {
		const RGBA color = colorOf(d.defaultValue);
		native.color(param.ids[0], name).defaultValue(RGB{color.r, color.g, color.b});
		if (param.ids.size() > 1) {
			native.floatSlider(param.ids[1], nativeName(labelOf(d) + " Alpha")).range(0, 100).display(SliderDisplay::Percent).precision(1).defaultValue(color.a * 100);
		}
		break;
	}
	case Native::Point:
		native.point(param.ids[0], name).defaultValue(Point2D{start[0] * 100, (1 - start[1]) * 100});
		break;
	case Native::Point3D:
		native.point3D(param.ids[0], name).defaultValue(Point3D{start[0] * 100, (1 - start[1]) * 100, start[2] == 0 ? 0.0 : -start[2] * 100});
		break;
	case Native::Button:
		native.button(param.ids[0], name).label(name);
		break;
	case Native::TopicStart:
		native.topic(param.ids[0], param.ids[1], name, [&] { declareChildren(native, d.name, interpolate); }, !d.open);
		break;
	default:
	{
		const WindowSize row = rowSize(d);
		native.arbitrary<ParameterText>(param.ids[0], name).control(static_cast<int>(row.width), static_cast<int>(row.height));
		break;
	}
	}
	const bool animates = d.animates.value_or(d.type != ParamType::String && d.type != ParamType::Blob);
	// The builders of the types share no base.
	for (ParamSpec& spec : native.specs()) {
		const auto part = std::find(param.ids.begin(), param.ids.end(), spec.id);
		if (part == param.ids.end()) {
			continue;
		}
		if (part == param.ids.begin()) {
			spec.key = d.name;
		}
		spec.animates = spec.animates && animates;
		if (param.type == Native::TopicStart) {
			spec.hidden = d.secret && part == param.ids.begin();
			continue;
		}
		spec.hidden = d.secret;
		spec.notifies = true;
		if (param.type != Native::Arbitrary) {
			continue;
		}
		TextType::Blend blend;
		if (d.type == ParamType::Parametric) {
			blend = blendCurves;
		} else if (d.type == ParamType::Custom && interpolate) {
			blend = [declared = &d, interpolate](std::string_view left, std::string_view right, double amount) { return interpolate(*declared, std::string(left), std::string(right), amount); };
		}
		spec.arbitrary = std::make_shared<TextType>(startText(d), std::move(blend));
	}
}

// ---- finding -------------------------------------------------------------------------------------------------

const LoweredParam* LoweredEffect::find(ParameterId id) const noexcept
{
	const auto found = std::find_if(params_.begin(), params_.end(), [id](const LoweredParam& each) { return each.id() == id; });
	return found == params_.end() ? nullptr : &*found;
}

const LoweredParam* LoweredEffect::find(std::string_view name) const noexcept
{
	const auto found = std::find_if(params_.begin(), params_.end(), [name](const LoweredParam& each) { return each.declared->name == name; });
	return found == params_.end() ? nullptr : &*found;
}

const LoweredParam* LoweredEffect::ownerOf(ParameterId native) const noexcept
{
	const auto found = std::find_if(params_.begin(), params_.end(), [native](const LoweredParam& each) { return std::find(each.ids.begin(), each.ids.end(), native) != each.ids.end(); });
	return found == params_.end() ? nullptr : &*found;
}

const LoweredClip* LoweredEffect::clip(std::string_view name) const noexcept
{
	const auto named = [this](std::string_view wanted) {
		const auto found = std::find_if(clips_.begin(), clips_.end(), [wanted](const LoweredClip& each) { return each.declared->name == wanted; });
		return found == clips_.end() ? nullptr : &*found;
	};
	if (!name.empty()) {
		return named(name);
	}
	const LoweredClip* source = named(kClipSource);
	return source != nullptr || clips_.empty() ? source : &clips_.front();
}

const LoweredClip* LoweredEffect::clipOf(ParameterId layer) const noexcept
{
	const auto found = std::find_if(clips_.begin(), clips_.end(), [layer](const LoweredClip& each) { return each.layer != kParameterIdRoot && each.layer == layer; });
	return found == clips_.end() ? nullptr : &*found;
}

// ---- values --------------------------------------------------------------------------------------------------

namespace {

/*! Numbers in the kind of value the parameter's type holds. */
Value numbersValue(ParamType type, const std::vector<double>& n)
{
	switch (paramDimensions(type)) {
	case 1:
		return paramIsInteger(type) ? Value(static_cast<int>(std::lround(n[0]))) : Value(n[0]);
	case 2:
		return Value(Point2D{n[0], n[1]});
	default:
		return Value(Point3D{n[0], n[1], n[2]});
	}
}

Error wrongKind(const ParamDeclaration& d)
{
	return Error::make(ErrorCode::Value, "The parameter takes another kind of value").with("parameter", d.name);
}

}  // namespace

Value LoweredEffect::fromNative(const LoweredParam& param, const std::vector<ParamValue>& values, const PointSpace& space) const
{
	const ParamDeclaration& d = *param.declared;
	const Value& main = values.front().value;
	switch (param.type) {
	case Native::FloatSlider: {
		std::vector<double> numbers;
		for (const ParamValue& each : values) {
			numbers.push_back(each.value.toDouble(0.0) / param.shown);
		}
		return numbersValue(d.type, numbers);
	}
	case Native::Angle: {
		const double angle = main.toDouble(0.0);
		return Value(angle == 0 ? 0.0 : -angle);
	}
	case Native::Popup: {
		const int index = std::clamp(main.toInt(1) - 1, 0, static_cast<int>(d.options.size()) - 1);
		return d.type == ParamType::StrChoice ? Value(d.options[static_cast<std::size_t>(index)].value) : Value(index);
	}
	case Native::Color: {
		const RGBA color = colorOf(main);
		return d.type == ParamType::RGB ? Value(RGB{color.r, color.g, color.b}) : Value(RGBA{color.r, color.g, color.b, values.size() > 1 ? values[1].value.toDouble(100.0) / 100 : 1.0});
	}
	case Native::Point:
		return Value(pointFromNative(main.is<Point2D>() ? main.as<Point2D>() : Point2D{}, space));
	case Native::Point3D: {
		const Point3D point = main.is<Point3D>() ? main.as<Point3D>() : Point3D{};
		const Point2D flat = pointFromNative({point.x, point.y}, space);
		return Value(Point3D{flat.x, flat.y, -point.z / space.downsample.y});
	}
	case Native::Arbitrary: {
		const std::string& text = textOf(values.front());
		return d.type == ParamType::Blob ? Value(Bytes(text.begin(), text.end())) : Value(text);
	}
	default:
		return main;
	}
}

Result<std::vector<ParamValue>> LoweredEffect::toNative(const LoweredParam& param, const Value& value, const PointSpace& space) const
{
	using Values = std::vector<ParamValue>;
	const ParamDeclaration& d = *param.declared;
	const std::vector<double> numbers = detail::valueNumbers(value);
	switch (param.type) {
	case Native::FloatSlider: {
		if (numbers.size() != param.ids.size()) {
			return wrongKind(d);
		}
		Values out;
		for (const double each : numbers) {
			out.push_back({Value(each * param.shown), nullptr});
		}
		return out;
	}
	case Native::Angle:
		return numbers.size() == 1 ? Result<Values>(Values{{Value(-numbers[0]), nullptr}}) : wrongKind(d);
	case Native::Checkbox:
		return numbers.size() == 1 ? Result<Values>(Values{{Value(numbers[0] != 0), nullptr}}) : wrongKind(d);
	case Native::Popup: {
		const int index = value.is<std::string>() ? optionIndex(d, value.as<std::string>()) : numbers.size() == 1 ? value.toInt(-1) : -1;
		if (index < 0 || static_cast<std::size_t>(index) >= d.options.size()) {
			return Error::make(ErrorCode::Value, "The choice has no such option").with("parameter", d.name);
		}
		return Values{{Value(index + 1), nullptr}};
	}
	case Native::Color: {
		if (!value.is<RGB>() && !value.is<RGBA>()) {
			return wrongKind(d);
		}
		const RGBA color = colorOf(value);
		Values out{{Value(RGB{color.r, color.g, color.b}), nullptr}};
		if (param.ids.size() > 1) {
			out.push_back({Value(color.a * 100), nullptr});
		}
		return out;
	}
	case Native::Point:
		return value.is<Point2D>() ? Result<Values>(Values{{Value(pointToNative(value.as<Point2D>(), space)), nullptr}}) : wrongKind(d);
	case Native::Point3D: {
		const Point3D* point = value.tryAs<Point3D>();
		if (point == nullptr) {
			return wrongKind(d);
		}
		const Point2D flat = pointToNative({point->x, point->y}, space);
		return Values{{Value(Point3D{flat.x, flat.y, -point->z * space.downsample.y}), nullptr}};
	}
	case Native::Arbitrary:
		if (const Bytes* bytes = value.tryAs<Bytes>()) {
			return Values{textValue(std::string(bytes->begin(), bytes->end()))};
		}
		return value.is<std::string>() ? Result<Values>(Values{textValue(value.as<std::string>())}) : wrongKind(d);
	default:
		return Error::make(ErrorCode::Unsupported, "The parameter has no value").with("parameter", d.name);
	}
}

Value LoweredEffect::initialValue(const ParamDeclaration& d, Point2D layerSize) const
{
	if (isNumbers(d.type)) {
		std::vector<double> numbers = startNumbers(d);
		if (numbers.size() > 1 && measuresPixels(d.doubleType) && isFraction(d)) {
			numbers[0] *= layerSize.x;
			numbers[1] *= layerSize.y;
		}
		return numbersValue(d.type, numbers);
	}
	switch (d.type) {
	case ParamType::RGBA:
		return Value(colorOf(d.defaultValue));
	case ParamType::RGB: {
		const RGBA color = colorOf(d.defaultValue);
		return Value(RGB{color.r, color.g, color.b});
	}
	case ParamType::Boolean:
		return Value(d.defaultValue.toBool(false));
	case ParamType::Choice:
		return Value(startIndex(d));
	case ParamType::StrChoice:
		return Value(d.options[static_cast<std::size_t>(startIndex(d))].value);
	case ParamType::Blob: {
		const std::string text = startText(d);
		return Value(Bytes(text.begin(), text.end()));
	}
	case ParamType::String:
	case ParamType::Custom:
		return Value(startText(d));
	default:
		return {};
	}
}

AEGRIP_OFXGRIP_NAMESPACE_END
