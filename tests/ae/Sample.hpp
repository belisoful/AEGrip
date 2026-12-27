// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// An effect with every parameter type, and hosts that answer from a table.
#pragma once

#include <aegrip/ae/effect/Effect.hpp>

#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace sample {

using namespace aegrip;

/*! An arbitrary value: a gradient of two stops. */
struct Gradient {
	static constexpr std::uint16_t kVersion = 1;
	double start{0};
	double end{1};
	bool operator==(const Gradient&) const = default;
	void encode(ByteWriter& writer) const
	{
		writer.f64(start);
		writer.f64(end);
	}
	static bool decode(ByteReader& reader, std::uint16_t, Gradient& out) { return reader.f64(out.start) && reader.f64(out.end); }
	static Gradient interpolate(const Gradient& a, const Gradient& b, double t) { return {a.start + (b.start - a.start) * t, a.end + (b.end - a.end) * t}; }
	bool operator<(const Gradient& other) const { return start < other.start; }
	std::string toText() const { return std::to_string(start) + " " + std::to_string(end); }
	static bool fromText(std::string_view text, Gradient& out) { return std::sscanf(std::string(text).c_str(), "%lf %lf", &out.start, &out.end) == 2; }
};

/*! A value without the optional operations, also used as sequence data. */
struct Note {
	static constexpr std::uint16_t kVersion = 1;
	std::string text{"new"};
	bool operator==(const Note&) const = default;
	void encode(ByteWriter& writer) const { writer.str(text); }
	static bool decode(ByteReader& reader, std::uint16_t, Note& out) { return reader.str(out.text); }
};

class Everything : public Effect {
public:
	static constexpr LayerRequest kSource{1};
	static constexpr LayerRequest kMatte{2};

	FloatSliderParam radius;
	IntegerSliderParam count;
	AngleParam angle;
	CheckboxParam invert;
	PopupParam mode;
	ColorParam tint;
	PointParam center;
	Point3DParam target;
	LayerParam matte;
	PathParam path;
	ArbitraryParam<Gradient> gradient;
	ButtonParam reset;

	/*! A test's own pre-render and descriptor changes. */
	std::function<Error(const Everything&, PreRender&)> pre;
	std::function<void(EffectDescriptor&)> describe;
	/*! Makes the overlay, for no parameter, and the controls of two parameters. */
	std::function<std::unique_ptr<EffectControl>(const Everything&, ParameterId, UiParameters&)> control;

	void setup(EffectDescriptor& descriptor) override
	{
		descriptor.name = "Everything";
		descriptor.matchName = "com.example.everything";
		descriptor.category = "Samples";
		descriptor.sequenceData<Note>();
		if (describe) {
			describe(descriptor);
		}
	}
	void declareParams(ParamDeclarations& params) override
	{
		radius = params.floatSlider(1, "Radius").range(0, 1000).slider(0, 100).defaultValue(10);
		count = params.integerSlider(2, "Count").range(1, 20).defaultValue(3);
		params.topic(20, 21, "Look", [&] {
			mode = params.popup(3, "Mode", {{"soft", "Soft"}, PopupEntry::separator(), {"hard", "Hard"}}).defaultEntry("hard").notifies();
			tint = params.color(4, "Tint").defaultValue(RGB{1, 0.5, 0});
			invert = params.checkbox(5, "Invert").label("On");
		});
		angle = params.angle(6, "Angle").defaultValue(45.0);
		center = params.point(7, "Center");
		target = params.point3D(8, "Target");
		matte = params.layer(9, "Matte");
		path = params.path(10, "Path");
		auto edited = params.arbitrary<Gradient>(11, "Gradient");
		if (control) {
			edited.control(200, 80);
		}
		gradient = edited;
		reset = params.button(12, "Reset");
		params.retired(13);
	}
	std::unique_ptr<EffectControl> createOverlay(UiParameters& params) const override { return control ? control(*this, kParameterIdNone, params) : nullptr; }
	std::unique_ptr<EffectControl> createControl(ParameterId id, UiParameters& params) const override { return control ? control(*this, id, params) : nullptr; }
	Error preRender(PreRender& render) const override { return pre ? pre(*this, render) : Effect::preRender(render); }
};

inline HostProfile afterEffects()
{
	return HostProfile::forHost(HostProfile::kAfterEffectsId, kOldestAfterEffectsApi);
}

inline HostProfile premiere()
{
	return HostProfile::forHost(HostProfile::kPremiereProId, {13, 4});
}

/*! Answers from a table, and with the default where the table holds nothing. */
class TableHost : public PreRenderHost, public ParamHost {
public:
	explicit TableHost(HostProfile profile) : profile_(std::move(profile)) {}

	const HostProfile& profile() const noexcept override { return profile_; }
	Point2D layerSize() const override { return {200, 100}; }
	Error read(const ParamSpec& spec, int index, HostTime time, ParamValue& out) override
	{
		times.push_back(time);
		return readCurrent(spec, index, out);
	}
	Error readCurrent(const ParamSpec& spec, int index, ParamValue& out) override
	{
		reads.push_back(index);
		const auto found = values.find(spec.id);
		out = found == values.end() ? spec.initialValue(layerSize()) : found->second;
		return readError;
	}
	Result<LayerExtent> checkOut(const LayerCheckout& request, int index) override
	{
		checkouts.push_back(index);
		if (index != 0 && !matteConnected) {
			return LayerExtent{};
		}
		return LayerExtent{request.area.intersect({0, 0, 200, 100}), {0, 0, 200, 100}, true};
	}
	Error mixDependency(std::span<const std::uint8_t> bytes) override
	{
		mixed.assign(bytes.begin(), bytes.end());
		return Error::none();
	}
	Error write(const ParamSpec& spec, int index, const ParamValue& value) override
	{
		changed = index;
		values[spec.id] = value;
		return Error::none();
	}
	Error setHidden(const ParamSpec&, int index, bool) override { return touch(index); }
	Error setEnabled(const ParamSpec&, int index, bool) override { return touch(index); }
	Error setName(const ParamSpec&, int index, const std::string&) override { return touch(index); }
	Error readAt(const ParamSpec& spec, int index, HostTime, ParamValue& out) override { return readCurrent(spec, index, out); }
	Result<std::vector<HostTime>> keyTimes(const ParamSpec& spec, int) override
	{
		const auto found = keys.find(spec.id);
		return found == keys.end() ? std::vector<HostTime>{} : found->second;
	}
	HostTime currentTime() const override { return HostTime(0, 24); }
	Rational frameRate() const override { return {24, 1}; }
	HostTime duration() const override { return HostTime(240, 24); }
	void showMessage(std::string text) override { message = std::move(text); }
	Result<PathData> readPath(const ParamSpec&, int, HostTime) override { return mask; }

	std::map<ParameterId, ParamValue> values;
	std::map<ParameterId, std::vector<HostTime>> keys;
	std::string message;
	PathData mask;
	std::vector<int> reads;
	std::vector<HostTime> times;
	std::vector<int> checkouts;
	Bytes mixed;
	int changed{-1};
	bool matteConnected{true};
	Error readError;

private:
	Error touch(int index)
	{
		changed = index;
		return Error::none();
	}
	HostProfile profile_;
};

/*! The checked declaration of an effect, with the effect itself to reach its handles. */
struct Declared {
	std::shared_ptr<const EffectDeclaration> declaration;
	const Everything* effect{nullptr};
};

inline Declared declare(std::function<Error(const Everything&, PreRender&)> pre = {}, std::function<void(EffectDescriptor&)> describe = {})
{
	auto effect = std::make_unique<Everything>();
	effect->pre = std::move(pre);
	effect->describe = std::move(describe);
	Declared out;
	out.effect = effect.get();
	std::vector<Error> problems;
	out.declaration = EffectDeclaration::make(std::move(effect), problems);
	return out;
}

}  // namespace sample
