// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderSnapshot.hpp
	@brief What a render of a manifest-based effect reads: values by ID, and what extensions add.

	Introduced in AEGrip 0.1.0. The adapter builds one before each render from the native snapshot.
	Values are in the manifest's terms: a point counts full-size layer pixels with y up, a menu counts
	from 0, and a percent runs from 0 to 1.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Namespace.hpp>
#include <aegrip/core/Codec.hpp>
#include <aegrip/core/LicensingSeam.hpp>
#include <aegrip/core/Types.hpp>
#include <aegrip/core/Value.hpp>

#include <map>
#include <string>
#include <string_view>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! What the host asks for, in the manifest model's terms. */
struct RenderInfo {
	Time time{0};                  /*!< In frames from the layer's start. */
	double frameRate{24.0};
	/*! The size of the render against full resolution: 0.5 at half. */
	Point2D renderScale{1, 1};
	Field field{Field::None};
	bool draft{false};
	bool gpu{false};
	/*! The part of the output the host wants, in the pixels of this render, y up. */
	RectI renderWindow;
	/*! The layer's size in full-size pixels. An effect's space is its layer. */
	Point2D projectSize{0, 0};
	double pixelAspect{1.0};
	/*! The layer's duration in frames. 0 where the host does not tell. */
	Time effectDuration{0};
	bool operator==(const RenderInfo&) const = default;
};

/*! The snapshot. Constant once built. */
class RenderSnapshot {
public:
	/*! A value by its ID, or null. */
	const Value* value(ParameterId id) const noexcept;
	bool has(ParameterId id) const noexcept { return value(id) != nullptr; }
	double number(ParameterId id, double fallback = 0.0) const noexcept;
	int integer(ParameterId id, int fallback = 0) const noexcept;
	bool boolean(ParameterId id, bool fallback = false) const noexcept;
	Point2D point(ParameterId id, Point2D fallback = {}) const noexcept;
	Point3D point3D(ParameterId id, Point3D fallback = {}) const noexcept;
	RGB rgb(ParameterId id, RGB fallback = {}) const noexcept;
	RGBA rgba(ParameterId id, RGBA fallback = {}) const noexcept;
	std::string string(ParameterId id, std::string fallback = {}) const;
	const std::map<ParameterId, Value>& values() const noexcept { return values_; }

	const RenderInfo& info() const noexcept { return info_; }
	/*! The status of the license. `Unknown` before the render, and for an effect without licensing. */
	LicenseStatus license() const noexcept { return license_; }
	/*! An extension's bytes by key, or null. */
	const Bytes* extra(std::string_view key) const noexcept;
	const std::map<std::string, Bytes, std::less<>>& extras() const noexcept { return extras_; }
	bool operator==(const RenderSnapshot&) const = default;

private:
	friend class RenderSnapshotBuilder;
	std::map<ParameterId, Value> values_;
	std::map<std::string, Bytes, std::less<>> extras_;
	RenderInfo info_;
	LicenseStatus license_{LicenseStatus::Unknown};
};

/*! Builds a snapshot. The adapter fills in the values, and `onBuildSnapshot` and the `BuildSnapshot`
    event add to them. */
class RenderSnapshotBuilder {
public:
	RenderSnapshotBuilder() = default;
	/*! Starts with what a snapshot holds. */
	explicit RenderSnapshotBuilder(RenderSnapshot snapshot) : snapshot_(std::move(snapshot)) {}

	RenderSnapshotBuilder& set(ParameterId id, Value value);
	/*! Adds bytes for the render. They are part of the host's cache key, so a change of them renders the
	    frame again. */
	RenderSnapshotBuilder& setExtra(std::string key, Bytes data);
	RenderSnapshotBuilder& setInfo(const RenderInfo& info);
	RenderSnapshotBuilder& setLicense(LicenseStatus status);
	const RenderInfo& info() const noexcept { return snapshot_.info_; }
	/*! What the snapshot holds so far. */
	const RenderSnapshot& snapshot() const noexcept { return snapshot_; }
	RenderSnapshot build() const { return snapshot_; }

private:
	RenderSnapshot snapshot_;
};

AEGRIP_FXGRIP_NAMESPACE_END
