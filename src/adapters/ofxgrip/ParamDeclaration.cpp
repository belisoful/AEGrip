// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/ParamDeclaration.hpp>

#include <aegrip/core/Codec.hpp>

#include <algorithm>
#include <cmath>
#include <span>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

int paramDimensions(ParamType type) noexcept
{
	switch (type) {
	case ParamType::Double:
	case ParamType::Integer:
	case ParamType::Boolean:
	case ParamType::Choice:
		return 1;
	case ParamType::Double2D:
	case ParamType::Integer2D:
		return 2;
	case ParamType::Double3D:
	case ParamType::Integer3D:
	case ParamType::RGB:
		return 3;
	case ParamType::RGBA:
		return 4;
	default:
		return 0;
	}
}

bool paramIsInteger(ParamType type) noexcept
{
	switch (type) {
	case ParamType::Integer:
	case ParamType::Integer2D:
	case ParamType::Integer3D:
	case ParamType::Boolean:
	case ParamType::Choice:
		return true;
	default:
		return false;
	}
}

bool paramHasValue(ParamType type) noexcept
{
	switch (type) {
	case ParamType::Parametric:
	case ParamType::PushButton:
	case ParamType::Group:
	case ParamType::Page:
		return false;
	default:
		return true;
	}
}

// ---- identifiers --------------------------------------------------------------------------------

Error ParameterIds::declare(const std::string& name, ParameterId id)
{
	if (id < 1 || id >= kParameterIdDerivedFirst) {
		return Error::make(ErrorCode::InvalidParameter, "A declared identifier lies between 1 and 4999, because an Adobe project saves it").with("parameter", name).with("id", std::to_string(id));
	}
	return record(name, id);
}

Error ParameterIds::record(const std::string& name, ParameterId id)
{
	const auto invalid = [&](const char* message) { return Error::make(ErrorCode::InvalidParameter, message).with("parameter", name).with("id", std::to_string(id)); };
	std::lock_guard<std::mutex> lock(mutex_);
	if (const auto it = byId_.find(id); it != byId_.end() && it->second != name) {
		return Error::make(ErrorCode::InvalidParameter, name + " and " + it->second + " have the same identifier. Give one its own in EffectRegistration::parameterIds").with("id", std::to_string(id));
	}
	if (const auto it = byName_.find(name); it != byName_.end() && it->second != id) {
		return invalid("A parameter has one identifier in every context");
	}
	byName_[name] = id;
	byId_[id] = name;
	return Error::none();
}

ParameterId ParameterIds::derived(std::string_view name) noexcept
{
	// FNV-1a. Projects hold the result, so the function never changes.
	std::uint32_t hash = 2166136261u;
	for (const char c : name) {
		hash = (hash ^ static_cast<std::uint8_t>(c)) * 16777619u;
	}
	return kParameterIdDerivedFirst + hash % (kParameterIdDerivedLast - kParameterIdDerivedFirst + 1);
}

Error ParameterIds::resolve(const std::string& name, ParameterId& out)
{
	{
		std::lock_guard<std::mutex> lock(mutex_);
		if (const auto known = byName_.find(name); known != byName_.end()) {
			out = known->second;
			return Error::none();
		}
	}
	const auto chosen = overrides_.find(name);
	const ParameterId id = chosen == overrides_.end() ? derived(name) : chosen->second;
	if (id < 1 || id > kParameterIdDerivedLast) {
		return Error::make(ErrorCode::InvalidParameter, "An override lies between 1 and 9990").with("parameter", name).with("id", std::to_string(id));
	}
	if (Error e = record(name, id)) {
		return e.with("fix", "declare an identifier, or give the registration an override");
	}
	out = id;
	return Error::none();
}

// ---- values -------------------------------------------------------------------------------------

namespace detail {

namespace {

int rounded(double value) noexcept
{
	return static_cast<int>(std::lround(value));
}

}  // namespace

std::vector<double> valueNumbers(const Value& value)
{
	if (const Point2D* p = value.tryAs<Point2D>()) {
		return {p->x, p->y};
	}
	if (const Point3D* p = value.tryAs<Point3D>()) {
		return {p->x, p->y, p->z};
	}
	if (const RGB* c = value.tryAs<RGB>()) {
		return {c->r, c->g, c->b};
	}
	if (const RGBA* c = value.tryAs<RGBA>()) {
		return {c->r, c->g, c->b, c->a};
	}
	return value.empty() ? std::vector<double>{} : std::vector<double>{value.toDouble(0.0)};
}

template <>
Value paramValue<Integer2D>(const Integer2D& value)
{
	return Value(Point2D{static_cast<double>(value.x), static_cast<double>(value.y)});
}
template <>
Value paramValue<Integer3D>(const Integer3D& value)
{
	return Value(Point3D{static_cast<double>(value.x), static_cast<double>(value.y), static_cast<double>(value.z)});
}
template <>
double paramValueAs<double>(const Value& value, const double& fallback)
{
	return value.toDouble(fallback);
}
template <>
int paramValueAs<int>(const Value& value, const int& fallback)
{
	return value.toInt(fallback);
}
template <>
bool paramValueAs<bool>(const Value& value, const bool& fallback)
{
	return value.toBool(fallback);
}
template <>
Integer2D paramValueAs<Integer2D>(const Value& value, const Integer2D& fallback)
{
	const Point2D* p = value.tryAs<Point2D>();
	return p != nullptr ? Integer2D{rounded(p->x), rounded(p->y)} : fallback;
}
template <>
Integer3D paramValueAs<Integer3D>(const Value& value, const Integer3D& fallback)
{
	const Point3D* p = value.tryAs<Point3D>();
	return p != nullptr ? Integer3D{rounded(p->x), rounded(p->y), rounded(p->z)} : fallback;
}

}  // namespace detail

// ---- curve samples ------------------------------------------------------------------------------

std::string curveSamplesKey(std::string_view name)
{
	return "aegrip.curve." + std::string(name);
}

Bytes encodeCurveSamples(Point2D range, const std::vector<std::vector<double>>& curves)
{
	Bytes out;
	ByteWriter w(out);
	w.f64(range.x);
	w.f64(range.y);
	w.u32(static_cast<std::uint32_t>(curves.size()));
	w.u32(curves.empty() ? 0 : static_cast<std::uint32_t>(curves.front().size()));
	for (const std::vector<double>& curve : curves) {
		for (double v : curve) {
			w.f64(v);
		}
	}
	return out;
}

std::optional<double> curveSampleAt(const Bytes& samples, int curve, double position)
{
	constexpr std::size_t kHeader = 24;
	ByteReader r(samples);
	Point2D range;
	std::uint32_t curves = 0;
	std::uint32_t count = 0;
	if (!r.f64(range.x) || !r.f64(range.y) || !r.u32(curves) || !r.u32(count)) {
		return std::nullopt;
	}
	if (curve < 0 || static_cast<std::uint32_t>(curve) >= curves || count == 0 || samples.size() != kHeader + std::size_t{curves} * count * 8) {
		return std::nullopt;
	}
	const double span = range.y - range.x;
	const double at = span > 0.0 && std::isfinite(position) ? std::clamp((position - range.x) / span, 0.0, 1.0) * (count - 1) : 0.0;
	const auto low = static_cast<std::size_t>(at);
	const std::size_t high = std::min<std::size_t>(low + 1, count - 1);
	const auto value = [&](std::size_t index) {
		double v = 0;
		const std::size_t offset = kHeader + (static_cast<std::size_t>(curve) * count + index) * 8;
		ByteReader entry(std::span<const std::uint8_t>(samples).subspan(offset));
		entry.f64(v);
		return v;
	};
	const double t = at - static_cast<double>(low);
	return value(low) * (1.0 - t) + value(high) * t;
}

double ParametricParam::in(const RenderSnapshot& snapshot, int curve, double position) const
{
	const Bytes* samples = snapshot.extra(curveSamplesKey(name));
	return samples != nullptr ? curveSampleAt(*samples, curve, position).value_or(position) : position;
}

AEGRIP_OFXGRIP_NAMESPACE_END
