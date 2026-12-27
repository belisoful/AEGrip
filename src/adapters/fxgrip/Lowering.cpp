// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Lowering.hpp"

#include <aegrip/adapters/fxgrip/Presets.hpp>
#include <aegrip/core/Divider.hpp>
#include <aegrip/core/FontCatalog.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

/*! The distance from a parameter's ID to its second half's, where the manifest states none. */
constexpr ParameterId kCompanionOffset = 5000;
constexpr ParameterId kLastAutomaticId = 4990;
/*! The range of a number without limits. Adobe's slider needs some. */
constexpr double kNoLimit = 1000000;

[[noreturn]] void refuse(std::string why, const ParameterSpec* spec = nullptr)
{
	Error error = Error::make(ErrorCode::InvalidManifest, "The effect's manifest does not fit Adobe's hosts.", std::move(why));
	throw AEGripException(spec == nullptr ? error : error.with("parameter", spec->key));
}

/*! Adobe's type, or nothing. A Text parameter is arbitrary data. */
std::optional<ParamType> typeOf(ParameterType type) noexcept
{
	switch (type) {
	case ParameterType::Float:
	case ParameterType::Percent:
	case ParameterType::Progress:
	case ParameterType::TrackingOpacity:
	case ParameterType::Int:
	case ParameterType::Random:
		return ParamType::FloatSlider;
	case ParameterType::Angle:
		return ParamType::Angle;
	case ParameterType::Toggle:
	case ParameterType::Switch:
		return ParamType::Checkbox;
	case ParameterType::Menu:
	case ParameterType::Presets:
	case ParameterType::FontMenu:
		return ParamType::Popup;
	case ParameterType::RGB:
	case ParameterType::RGBA:
		return ParamType::Color;
	case ParameterType::Point:
		return ParamType::Point;
	case ParameterType::Point3D:
		return ParamType::Point3D;
	case ParameterType::ImageRef:
		return ParamType::Layer;
	case ParameterType::PushButton:
	case ParameterType::Help:
	case ParameterType::Analyzer:
		return ParamType::Button;
	case ParameterType::Group:
	case ParameterType::Section:
		return ParamType::TopicStart;
	case ParameterType::String:
	case ParameterType::Custom:
	case ParameterType::Blob:
	case ParameterType::PathID:
	case ParameterType::Gradient:
	case ParameterType::Curves:
	case ParameterType::Histogram:
	case ParameterType::ObjectTracker:
	case ParameterType::Banner:
	case ParameterType::Status:
	case ParameterType::Capsule:
	case ParameterType::Divider:
		return ParamType::Arbitrary;
	default:
		return std::nullopt;
	}
}

bool hasCompanion(ParameterType type) noexcept
{
	return type == ParameterType::RGBA || type == ParameterType::FontMenu || parameterTypeIsGroup(type);
}

bool isInteger(ParameterType type) noexcept
{
	return type == ParameterType::Int || type == ParameterType::Random;
}

/*! What Adobe's slider shows for 1. A percent shows 100. */
double shownFor(ParameterType type) noexcept
{
	return type == ParameterType::Percent || type == ParameterType::Progress || type == ParameterType::TrackingOpacity ? 100.0 : 1.0;
}

/*! Whether text blends between two keyframes. */
bool blends(ParameterType type) noexcept
{
	return type == ParameterType::Custom || type == ParameterType::PathID || type == ParameterType::Gradient || type == ParameterType::Curves || type == ParameterType::Histogram;
}

std::string startText(const ParameterSpec& spec)
{
	if (const Bytes* bytes = spec.defaultValue.tryAs<Bytes>()) {
		return std::string(bytes->begin(), bytes->end());
	}
	if (const std::string* text = spec.defaultValue.tryAs<std::string>()) {
		return *text;
	}
	if (spec.type == ParameterType::Banner) {
		const auto title = spec.meta.find("title");
		return title == spec.meta.end() ? spec.label : title->second.is<std::string>() ? title->second.as<std::string>() : title->second.toString();
	}
	return spec.type == ParameterType::Divider ? DividerLayout::fromMeta(spec.meta).labelLine() : std::string();
}

/*! Text as arbitrary data. The effect's own hook blends two keyframes. */
class TextType final : public FlatTypeOf<ParameterText, ArbitraryType> {
public:
	TextType(ParameterSpec spec, LoweredManifest::Interpolate interpolate) : spec_(std::move(spec)), interpolate_(std::move(interpolate)) {}
	std::shared_ptr<void> make() const override { return std::make_shared<ParameterText>(ParameterText{startText(spec_)}); }
	bool interpolates() const noexcept override { return blends(spec_.type) && interpolate_; }
	std::shared_ptr<void> interpolate(const void* a, const void* b, double t) const override
	{
		return interpolates() ? std::make_shared<ParameterText>(ParameterText{interpolate_(spec_, cast(a).text, cast(b).text, t)}) : copy(t < 1.0 ? a : b);
	}
	std::partial_ordering compare(const void* a, const void* b) const override { return equal(a, b) ? std::partial_ordering::equivalent : std::partial_ordering::unordered; }
	std::optional<std::string> toText(const void* value) const override { return cast(value).text; }
	std::shared_ptr<void> fromText(std::string_view text) const override { return std::make_shared<ParameterText>(ParameterText{std::string(text)}); }

private:
	ParameterSpec spec_;
	LoweredManifest::Interpolate interpolate_;
};

ParamValue textValue(std::string text)
{
	return {{}, std::make_shared<const ParameterText>(ParameterText{std::move(text)})};
}

const std::string& textOf(const ParamValue& value)
{
	static const std::string none;
	return value.arbitrary == nullptr ? none : static_cast<const ParameterText*>(value.arbitrary.get())->text;
}

std::vector<PopupEntry> popupEntries(const ParameterSpec& spec)
{
	const std::vector<PresetMenuEntry> rows = spec.type == ParameterType::Presets ? presetMenuEntriesOf(spec.options) : std::vector<PresetMenuEntry>{};
	std::vector<PopupEntry> entries;
	std::set<std::string> keys;
	for (std::size_t i = 0; i < spec.options.size(); ++i) {
		if (i < rows.size() && rows[i].kind == PresetMenuEntry::Kind::Separator) {
			entries.push_back(PopupEntry::separator());
			continue;
		}
		const ChoiceOption& option = spec.options[i];
		std::string key = option.key.empty() ? option.label : option.key;
		std::string label = option.label.empty() ? option.key : option.label;
		if (!keys.insert(key).second) {
			key += '#' + std::to_string(i);
			keys.insert(key);
		}
		// Adobe takes the labels as one text with this mark between them, and reads "(-" as a line.
		std::replace(label.begin(), label.end(), '|', '/');
		if (label.rfind("(-", 0) == 0) {
			label.insert(0, " ");
		}
		entries.push_back({std::move(key), std::move(label)});
	}
	return entries;
}

/*! Adobe states the start of a point as percentages of the layer, y down. */
template <typename P>
P percentages(const ParameterSpec& spec)
{
	const P start = spec.defaultValue.is<P>() ? spec.defaultValue.as<P>() : P{};
	if (!spec.fractionalDefault && !(start == P{})) {
		refuse("Adobe states the default of a point as a fraction of the layer. Set fractionalDefault", &spec);
	}
	P out = start;
	out.x = start.x * 100;
	out.y = (1 - start.y) * 100;
	if constexpr (requires { out.z; }) {
		out.z = -start.z * 100;
	}
	return out;
}

RGB colorOf(const Value& value)
{
	if (const RGBA* color = value.tryAs<RGBA>()) {
		return {color->r, color->g, color->b};
	}
	return value.is<RGB>() ? value.as<RGB>() : RGB{};
}

double alphaOf(const Value& value)
{
	const RGBA* color = value.tryAs<RGBA>();
	return color == nullptr ? 1.0 : color->a;
}

template <typename Builder>
void declareRange(Builder builder, const ParameterSpec& spec)
{
	const double shown = shownFor(spec.type);
	const double most = isInteger(spec.type) ? kMostInteger : kNoLimit * shown;
	const double start = std::clamp(spec.defaultValue.toDouble(0.0) * shown, -most, most);
	const bool open = spec.hostFlags.has(HostFlag::IgnoreMinMax);
	const bool percent = shown != 1.0;
	const auto limit = [&](const std::vector<double>& values, double none) { return values.empty() ? none : std::clamp(values.front() * shown, -most, most); };
	const double shownMin = limit(spec.displayMinimum, limit(spec.minimum, percent ? 0.0 : std::min(0.0, start)));
	const double shownMax = limit(spec.displayMaximum, limit(spec.maximum, std::max(100.0, start * 2)));
	const double min = open ? -most : limit(spec.minimum, percent ? 0.0 : -most);
	const double max = open ? most : limit(spec.maximum, percent ? 100.0 : most);
	if (!(min < max)) {
		refuse("the range is empty", &spec);
	}
	builder.range(min, max);
	const double sliderMin = std::clamp(shownMin, min, max);
	const double sliderMax = std::clamp(shownMax, min, max);
	if (sliderMin < sliderMax) {
		builder.slider(sliderMin, sliderMax);
	}
	if (percent) {
		builder.display(SliderDisplay::Percent);
	}
}

bool animates(const ParameterSpec& spec) noexcept
{
	const bool still = spec.type == ParameterType::Presets || spec.type == ParameterType::FontMenu || spec.type == ParameterType::ObjectTracker || isDisplayOnly(spec.type);
	return !still && !spec.hostFlags.has(HostFlag::NotAnimatable);
}

/*! The families a font menu lists. A saved effect keeps the name, so another machine's list may differ. */
std::vector<ChoiceOption> fontOptions(const ParameterSpec& spec)
{
	std::vector<ChoiceOption> options = spec.options;
	if (options.empty()) {
		for (const std::string& family : systemFontFamilies()) {
			options.push_back({family, family});
		}
	}
	const std::string* wanted = spec.defaultValue.tryAs<std::string>();
	const bool listed = wanted == nullptr || wanted->empty() || std::any_of(options.begin(), options.end(), [&](const ChoiceOption& each) { return each.key == *wanted; });
	if (!listed) {
		options.insert(options.begin(), {*wanted, *wanted});
	}
	return options;
}

}  // namespace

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

bool isDisplayOnly(ParameterType type) noexcept
{
	switch (type) {
	case ParameterType::Status:
	case ParameterType::Capsule:
	case ParameterType::Progress:
	case ParameterType::Banner:
	case ParameterType::Divider:
	case ParameterType::TrackingOpacity:
		return true;
	default:
		return false;
	}
}

bool isExcludedBy(const ParameterSpec& spec, std::string_view host)
{
	const auto found = spec.hosts.find(std::string(host));
	return found != spec.hosts.end() && found->second.exclude;
}

std::string_view hostNameOf(const HostProfile& profile) noexcept
{
	switch (profile.app()) {
	case HostApp::AfterEffects:
		return "aftereffects";
	case HostApp::PremierePro:
		return "premiere";
	default:
		return "adobe";
	}
}

std::string labelIn(const ParameterSpec& spec, std::string_view host)
{
	for (const std::string_view name : {host, std::string_view("adobe")}) {
		const auto found = spec.hosts.find(std::string(name));
		if (found != spec.hosts.end() && found->second.label) {
			return *found->second.label;
		}
	}
	return spec.label.empty() ? spec.key : spec.label;
}

Point2D pointFromNative(Point2D point, const PointSpace& space) noexcept
{
	return {point.x / space.downsample.x, (space.layerSize.y - point.y) / space.downsample.y};
}

Point2D pointToNative(Point2D point, const PointSpace& space) noexcept
{
	return {point.x * space.downsample.x, space.layerSize.y - point.y * space.downsample.y};
}

LoweredManifest::LoweredManifest(EffectManifest manifest, const std::filesystem::path& bundle, const std::filesystem::path& userSupport) : manifest_(std::move(manifest))
{
	if (Error error = manifest_.validate()) {
		throw AEGripException(std::move(error));
	}
	const EffectKind kind = manifest_.identity.kind;
	if (kind != EffectKind::Filter && kind != EffectKind::Generator && kind != EffectKind::General) {
		refuse("Adobe's effects are filters. The kind " + std::string(toString(kind)) + " has no form there yet");
	}
	for (ParameterSpec& spec : manifest_.flattenedParameters()) {
		place(std::move(spec), bundle, userSupport);
	}
	placeClips();
}

void LoweredManifest::place(ParameterSpec spec, const std::filesystem::path& bundle, const std::filesystem::path& userSupport)
{
	const std::optional<ParamType> type = typeOf(spec.type);
	if (isExcludedBy(spec, "adobe") || !type) {
		omitted_.push_back(spec.key + (type ? " (excluded)" : " (" + std::string(toString(spec.type)) + " has no form in Adobe's hosts)"));
		return;
	}
	if (spec.id > kMaxDiskId) {
		refuse("Adobe takes identifiers up to " + std::to_string(kMaxDiskId), &spec);
	}
	LoweredParameter lowered{std::move(spec), *type};
	ParameterSpec& s = lowered.spec;
	if (s.type == ParameterType::Presets) {
		s.options = presetMenuOptions(presetMenuEntriesForTag(manifest_, bundle, userSupport, s.tags.empty() ? std::string() : s.tags.front()));
	} else if (s.type == ParameterType::FontMenu) {
		s.options = fontOptions(s);
	}
	if (*type == ParamType::Popup && s.options.empty()) {
		omitted_.push_back(s.key + " (the menu has no entry)");
		return;
	}
	if (hasCompanion(s.type)) {
		const auto stated = s.meta.find(std::string(kMetaCompanionId));
		if (stated == s.meta.end() && s.id > kLastAutomaticId) {
			refuse("the parameter takes two identifiers. State the second one as the meta value " + std::string(kMetaCompanionId), &s);
		}
		lowered.companion = stated == s.meta.end() ? s.id + kCompanionOffset : static_cast<ParameterId>(std::max(0, stated->second.toInt(0)));
		if (lowered.companion < 1 || lowered.companion > kMaxDiskId || isReservedParameterId(lowered.companion)) {
			refuse("the second identifier is not usable", &s);
		}
	}
	for (const LoweredParameter& other : parameters_) {
		for (const ParameterId id : {s.id, lowered.companion}) {
			if (id != kParameterIdNone && (id == other.spec.id || id == other.companion)) {
				refuse("the identifier " + std::to_string(id) + " is taken by " + other.spec.key + ". State another one as the meta value " + std::string(kMetaCompanionId), &s);
			}
		}
	}
	lowered.renames = std::any_of(s.hosts.begin(), s.hosts.end(), [](const auto& host) { return host.second.label.has_value(); });
	for (const ParameterSpec& each : manifest_.flattenedParameters()) {
		for (const auto& [option, preset] : each.targetPresets) {
			lowered.renames = lowered.renames || preset.labels.count(s.key) != 0;
		}
	}
	places_[s.id] = parameters_.size();
	keys_[s.key] = parameters_.size();
	if (lowered.companion != kParameterIdNone) {
		companions_[lowered.companion] = parameters_.size();
	}
	parameters_.push_back(std::move(lowered));
}

void LoweredManifest::placeClips()
{
	bool hasSource = false;
	for (const ClipSpec& clip : manifest_.effectiveClips()) {
		LoweredClip lowered{clip};
		if (const LoweredParameter* image = find(clip.name); image != nullptr && image->type == ParamType::Layer) {
			lowered.layer = image->spec.id;
		} else if (hasSource) {
			const auto stated = manifest_.properties.find(std::string(kPropertyLayerId) + clip.name);
			if (stated == manifest_.properties.end()) {
				refuse("the clip " + clip.name + " needs a layer parameter. State its identifier as the property " + std::string(kPropertyLayerId) + clip.name);
			}
			lowered.layer = static_cast<ParameterId>(std::max(0, stated->second.toInt(0)));
			if (lowered.layer < 1 || lowered.layer > kMaxDiskId || isReservedParameterId(lowered.layer) || ownerOf(lowered.layer) != nullptr) {
				refuse("the identifier of the clip " + clip.name + " is not usable");
			}
		} else {
			hasSource = true;
		}
		clips_.push_back(std::move(lowered));
	}
}

const LoweredParameter* LoweredManifest::find(ParameterId id) const noexcept
{
	const auto found = places_.find(id);
	return found == places_.end() ? nullptr : &parameters_[found->second];
}

const LoweredParameter* LoweredManifest::find(std::string_view key) const noexcept
{
	const auto found = keys_.find(key);
	return found == keys_.end() ? nullptr : &parameters_[found->second];
}

const LoweredParameter* LoweredManifest::ownerOf(ParameterId native) const noexcept
{
	const auto found = companions_.find(native);
	return found == companions_.end() ? find(native) : &parameters_[found->second];
}

std::string LoweredManifest::storedForm(ParameterType type)
{
	const std::optional<ParamType> stored = typeOf(type);
	if (!stored) {
		return "none";
	}
	std::string form = std::to_string(static_cast<int>(*stored));
	form += shownFor(type) != 1.0 ? " percent" : isInteger(type) ? " whole" : "";
	return hasCompanion(type) ? form + " with " + std::string(toString(type)) : form;
}

void LoweredManifest::describe(EffectDescriptor& descriptor) const
{
	const EffectIdentity& identity = manifest_.identity;
	const Capabilities& can = manifest_.capabilities;
	descriptor.name = nativeName(identity.name);
	descriptor.matchName = identity.effectiveMatchName();
	descriptor.category = nativeName(identity.grouping.empty() ? "AEGrip" : identity.grouping);
	descriptor.version = {manifest_.version.major, manifest_.version.minor, manifest_.version.patch};
	descriptor.about = identity.description;
	const auto supports = [&can](std::initializer_list<BitDepth> depths) {
		return std::any_of(depths.begin(), depths.end(), [&](BitDepth depth) { return std::find(can.depths.begin(), can.depths.end(), depth) != can.depths.end(); });
	};
	descriptor.depth = supports({BitDepth::Float, BitDepth::Half}) ? DeepestDepth::Float : supports({BitDepth::UInt16, BitDepth::UInt15}) ? DeepestDepth::Sixteen : DeepestDepth::Eight;
	descriptor.multiFrameRendering = can.threadSafety == ThreadSafety::FullySafe;
	descriptor.readsOtherTimes = can.temporalClipAccess || std::any_of(clips_.begin(), clips_.end(), [](const LoweredClip& clip) { return clip.spec.temporalAccess; });
	descriptor.variesOverTime = manifest_.property("variesOverTime", false);
	descriptor.everyPixelIndependent = can.noSpatialAwareness;
	descriptor.expandsOutput = !can.noSpatialAwareness;
	descriptor.mixesDependencies = true;
	descriptor.updatesParameterUI = true;
	descriptor.rendersOnGpu = descriptor.depth == DeepestDepth::Float && (can.metalRender || can.cudaRender || can.openCLRender);
	descriptor.state = InstanceState{};
}

void LoweredManifest::declare(ParamDeclarations& params, const Interpolate& interpolate) const
{
	declareChildren(params, kParameterIdRoot, interpolate);
	for (const LoweredClip& clip : clips_) {
		if (clip.layer != kParameterIdRoot && find(clip.layer) == nullptr) {
			params.layer(clip.layer, nativeName(clip.spec.label.empty() ? clip.spec.name : clip.spec.label)).key(clip.spec.name).notifies();
		}
	}
}

void LoweredManifest::declareChildren(ParamDeclarations& params, ParameterId parent, const Interpolate& interpolate) const
{
	for (const LoweredParameter& parameter : parameters_) {
		// The children of a parameter that was left out move to the top.
		const ParameterId place = find(parameter.spec.parent) == nullptr ? kParameterIdRoot : parameter.spec.parent;
		if (place == parent) {
			declareOne(params, parameter, interpolate);
		}
	}
}

void LoweredManifest::declareOne(ParamDeclarations& params, const LoweredParameter& parameter, const Interpolate& interpolate) const
{
	const ParameterSpec& spec = parameter.spec;
	const std::string name = nativeName(labelIn(spec, "adobe"));
	const Value& start = spec.defaultValue;
	const bool hidden = spec.hostFlags.has(HostFlag::Hidden) || spec.appFlags.has(AppFlag::InDebugMode);
	switch (parameter.type) {
	case ParamType::FloatSlider:
		if (isInteger(spec.type)) {
			auto slider = params.integerSlider(spec.id, name);
			declareRange(slider, spec);
			slider.defaultValue(start.toInt(0));
		} else {
			auto slider = params.floatSlider(spec.id, name);
			declareRange(slider, spec);
			slider.precision(std::clamp(spec.digits, 0, 4)).defaultValue(start.toDouble(0.0) * shownFor(spec.type));
		}
		break;
	case ParamType::Angle:
		params.angle(spec.id, name).defaultValue(start.toDouble(0.0));
		break;
	case ParamType::Checkbox:
		params.checkbox(spec.id, name).defaultValue(start.toBool(false));
		break;
	case ParamType::Popup: {
		const int index = start.is<std::string>() ? std::max(0, spec.optionIndex(start.as<std::string>())) : start.toInt(0);
		const std::vector<PopupEntry> entries = popupEntries(spec);
		const std::size_t row = static_cast<std::size_t>(std::clamp(index, 0, static_cast<int>(entries.size()) - 1));
		params.popup(spec.id, name, entries).defaultEntry(entries[row].key);
		if (spec.type == ParameterType::FontMenu) {
			const std::string family = start.is<std::string>() && !start.as<std::string>().empty() ? start.as<std::string>() : spec.options.front().key;
			params.arbitrary<ParameterText>(parameter.companion, nativeName(name + " Family")).defaultValue(ParameterText{family}).notAnimated().hidden();
		}
		break;
	}
	case ParamType::Color:
		params.color(spec.id, name).defaultValue(colorOf(start));
		if (spec.type == ParameterType::RGBA) {
			auto alpha = params.floatSlider(parameter.companion, nativeName(name + " Alpha")).range(0, 100).display(SliderDisplay::Percent).precision(1).defaultValue(alphaOf(start) * 100).notifies();
			if (!animates(spec)) {
				alpha.notAnimated();
			}
			if (hidden) {
				alpha.hidden();
			}
		}
		break;
	case ParamType::Point:
		params.point(spec.id, name).defaultValue(percentages<Point2D>(spec));
		break;
	case ParamType::Point3D:
		params.point3D(spec.id, name).defaultValue(percentages<Point3D>(spec));
		break;
	case ParamType::Layer:
		params.layer(spec.id, name);
		break;
	case ParamType::Button:
		params.button(spec.id, name).label(name);
		break;
	case ParamType::TopicStart:
		params.topic(spec.id, parameter.companion, name, [&] { declareChildren(params, spec.id, interpolate); }, spec.hostFlags.has(HostFlag::Collapsed));
		break;
	default:
		params.arbitrary<ParameterText>(spec.id, name);
		break;
	}
	// The builders of the types share no base, and a topic has none.
	for (ParamSpec& declared : params.specs()) {
		if (declared.id != spec.id) {
			continue;
		}
		declared.key = spec.key;
		declared.hidden = hidden;
		declared.animates = declared.animates && animates(spec);
		declared.notifies = parameter.type != ParamType::TopicStart;
		if (parameter.type == ParamType::Arbitrary) {
			declared.arbitrary = std::make_shared<TextType>(spec, interpolate);
		}
	}
}

Value LoweredManifest::fromNative(const LoweredParameter& parameter, const NativeValue& value, const PointSpace& space) const
{
	const ParameterSpec& spec = parameter.spec;
	const Value& main = value.main.value;
	switch (parameter.type) {
	case ParamType::FloatSlider:
		return isInteger(spec.type) ? Value(main.toInt(0)) : Value(main.toDouble(0.0) / shownFor(spec.type));
	case ParamType::Popup: {
		const int index = main.toInt(1) - 1;
		if (spec.type != ParameterType::FontMenu) {
			return Value(index);
		}
		const std::string* family = value.companion ? &textOf(*value.companion) : nullptr;
		return Value(family != nullptr && !family->empty() ? *family : std::string(spec.optionKey(index)));
	}
	case ParamType::Color: {
		const RGB color = colorOf(main);
		if (spec.type == ParameterType::RGBA) {
			return Value(RGBA{color.r, color.g, color.b, value.companion ? value.companion->value.toDouble(100.0) / 100 : 1.0});
		}
		return Value(color);
	}
	case ParamType::Point:
		return Value(pointFromNative(main.is<Point2D>() ? main.as<Point2D>() : Point2D{}, space));
	case ParamType::Point3D: {
		const Point3D point = main.is<Point3D>() ? main.as<Point3D>() : Point3D{};
		const Point2D flat = pointFromNative({point.x, point.y}, space);
		return Value(Point3D{flat.x, flat.y, -point.z / space.downsample.y});
	}
	case ParamType::Arbitrary: {
		const std::string& text = textOf(value.main);
		return spec.type == ParameterType::Blob ? Value(Bytes(text.begin(), text.end())) : Value(text);
	}
	default:
		return main;
	}
}

Result<NativeValue> LoweredManifest::toNative(const LoweredParameter& parameter, const Value& value, const PointSpace& space) const
{
	const ParameterSpec& spec = parameter.spec;
	const auto wrongKind = [&spec] { return Error::make(ErrorCode::Value, "The parameter takes another kind of value").with("parameter", spec.key); };
	const bool isNumber = !std::isnan(value.toDouble(std::nan("")));
	switch (parameter.type) {
	case ParamType::FloatSlider:
	case ParamType::Angle:
		return isNumber ? Result<NativeValue>(NativeValue{{Value(value.toDouble(0.0) * shownFor(spec.type)), nullptr}, std::nullopt}) : wrongKind();
	case ParamType::Checkbox:
		return isNumber || value.is<bool>() ? Result<NativeValue>(NativeValue{{Value(value.toBool(false)), nullptr}, std::nullopt}) : wrongKind();
	case ParamType::Popup: {
		if (const std::string* key = value.tryAs<std::string>()) {
			const int index = spec.optionIndex(*key);
			if (spec.type == ParameterType::FontMenu) {
				// A family that this machine lacks keeps its name.
				return NativeValue{{Value(std::max(0, index) + 1), nullptr}, textValue(*key)};
			}
			return index < 0 ? wrongKind() : Result<NativeValue>(NativeValue{{Value(index + 1), nullptr}, std::nullopt});
		}
		if (!isNumber) {
			return wrongKind();
		}
		const int index = value.toInt(0);
		return NativeValue{{Value(index + 1), nullptr}, spec.type == ParameterType::FontMenu ? std::optional<ParamValue>(textValue(std::string(spec.optionKey(index)))) : std::nullopt};
	}
	case ParamType::Color:
		if (!value.is<RGB>() && !value.is<RGBA>()) {
			return wrongKind();
		}
		// An opaque color says nothing about the alpha a user set.
		return NativeValue{{Value(colorOf(value)), nullptr}, spec.type == ParameterType::RGBA && value.is<RGBA>() ? std::optional<ParamValue>(ParamValue{Value(alphaOf(value) * 100), nullptr}) : std::nullopt};
	case ParamType::Point:
		return value.is<Point2D>() ? Result<NativeValue>(NativeValue{{Value(pointToNative(value.as<Point2D>(), space)), nullptr}, std::nullopt}) : wrongKind();
	case ParamType::Point3D: {
		const Point3D* point = value.tryAs<Point3D>();
		if (point == nullptr) {
			return wrongKind();
		}
		const Point2D flat = pointToNative({point->x, point->y}, space);
		return NativeValue{{Value(Point3D{flat.x, flat.y, -point->z * space.downsample.y}), nullptr}, std::nullopt};
	}
	case ParamType::Arbitrary:
		if (const Bytes* bytes = value.tryAs<Bytes>()) {
			return NativeValue{textValue(std::string(bytes->begin(), bytes->end())), std::nullopt};
		}
		return value.is<std::string>() ? Result<NativeValue>(NativeValue{textValue(value.as<std::string>()), std::nullopt}) : wrongKind();
	default:
		return Error::make(ErrorCode::Unsupported, "The parameter has no value").with("parameter", spec.key);
	}
}

Value LoweredManifest::initialValue(const ParameterSpec& spec, Point2D layerSize) const
{
	if (!spec.fractionalDefault) {
		return spec.defaultValue;
	}
	if (const Point2D* point = spec.defaultValue.tryAs<Point2D>()) {
		return Value(Point2D{point->x * layerSize.x, point->y * layerSize.y});
	}
	if (const Point3D* point = spec.defaultValue.tryAs<Point3D>()) {
		return Value(Point3D{point->x * layerSize.x, point->y * layerSize.y, point->z * layerSize.y});
	}
	return spec.defaultValue;
}

AEGRIP_FXGRIP_NAMESPACE_END
