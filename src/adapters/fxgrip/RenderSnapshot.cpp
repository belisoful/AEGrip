// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/RenderSnapshot.hpp>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

template <typename T>
T valueOr(const Value* value, T fallback) noexcept
{
	const T* found = value == nullptr ? nullptr : value->tryAs<T>();
	return found == nullptr ? fallback : *found;
}

}  // namespace

const Value* RenderSnapshot::value(ParameterId id) const noexcept
{
	const auto found = values_.find(id);
	return found == values_.end() ? nullptr : &found->second;
}

double RenderSnapshot::number(ParameterId id, double fallback) const noexcept
{
	const Value* found = value(id);
	return found == nullptr ? fallback : found->toDouble(fallback);
}

int RenderSnapshot::integer(ParameterId id, int fallback) const noexcept
{
	const Value* found = value(id);
	return found == nullptr ? fallback : found->toInt(fallback);
}

bool RenderSnapshot::boolean(ParameterId id, bool fallback) const noexcept
{
	const Value* found = value(id);
	return found == nullptr ? fallback : found->toBool(fallback);
}

Point2D RenderSnapshot::point(ParameterId id, Point2D fallback) const noexcept
{
	return valueOr(value(id), fallback);
}

Point3D RenderSnapshot::point3D(ParameterId id, Point3D fallback) const noexcept
{
	return valueOr(value(id), fallback);
}

RGB RenderSnapshot::rgb(ParameterId id, RGB fallback) const noexcept
{
	const Value* found = value(id);
	if (const RGBA* color = found == nullptr ? nullptr : found->tryAs<RGBA>()) {
		return {color->r, color->g, color->b};
	}
	return valueOr(found, fallback);
}

RGBA RenderSnapshot::rgba(ParameterId id, RGBA fallback) const noexcept
{
	const Value* found = value(id);
	if (const RGB* color = found == nullptr ? nullptr : found->tryAs<RGB>()) {
		return {color->r, color->g, color->b, 1.0};
	}
	return valueOr(found, fallback);
}

std::string RenderSnapshot::string(ParameterId id, std::string fallback) const
{
	const Value* found = value(id);
	const std::string* text = found == nullptr ? nullptr : found->tryAs<std::string>();
	return text == nullptr ? std::move(fallback) : *text;
}

const Bytes* RenderSnapshot::extra(std::string_view key) const noexcept
{
	const auto found = extras_.find(key);
	return found == extras_.end() ? nullptr : &found->second;
}

RenderSnapshotBuilder& RenderSnapshotBuilder::set(ParameterId id, Value value)
{
	snapshot_.values_.insert_or_assign(id, std::move(value));
	return *this;
}

RenderSnapshotBuilder& RenderSnapshotBuilder::setExtra(std::string key, Bytes data)
{
	snapshot_.extras_.insert_or_assign(std::move(key), std::move(data));
	return *this;
}

RenderSnapshotBuilder& RenderSnapshotBuilder::setInfo(const RenderInfo& info)
{
	snapshot_.info_ = info;
	return *this;
}

RenderSnapshotBuilder& RenderSnapshotBuilder::setLicense(LicenseStatus status)
{
	snapshot_.license_ = status;
	return *this;
}

AEGRIP_FXGRIP_NAMESPACE_END
