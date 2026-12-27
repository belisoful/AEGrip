// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/features/Versioning.hpp>

#include <aegrip/ae/host/SystemServices.hpp>
#include <aegrip/core/Codec.hpp>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace {

constexpr std::string_view kMagic = "AEVR";
constexpr std::uint16_t kForm = 1;

using Moves = std::vector<std::pair<ParameterId, ParameterId>>;

/*! Equal within what Adobe's own number forms lose: 32-bit floats, 16.16 points, and 8-bit colors. */
bool nearly(double a, double b, double tolerance) noexcept
{
	return std::abs(a - b) <= tolerance;
}

bool holdsItsDefault(const ParamSpec& spec, const ParamValue& value, Point2D layerSize)
{
	const ParamValue start = spec.initialValue(layerSize);
	if (spec.type == ParamType::Arbitrary) {
		return spec.arbitrary->equal(value.arbitrary.get(), start.arbitrary.get());
	}
	if (const RGB* a = value.value.tryAs<RGB>()) {
		const RGB b = start.value.as<RGB>();
		return nearly(a->r, b.r, 0.003) && nearly(a->g, b.g, 0.003) && nearly(a->b, b.b, 0.003);
	}
	if (const Point2D* a = value.value.tryAs<Point2D>()) {
		const Point2D b = start.value.as<Point2D>();
		return nearly(a->x, b.x, 0.01) && nearly(a->y, b.y, 0.01);
	}
	if (const Point3D* a = value.value.tryAs<Point3D>()) {
		const Point3D b = start.value.as<Point3D>();
		return nearly(a->x, b.x, 0.01) && nearly(a->y, b.y, 0.01) && nearly(a->z, b.z, 0.01);
	}
	const double b = start.value.toDouble();
	return nearly(value.value.toDouble(), b, 1e-6 * std::max(1.0, std::abs(b)));
}

Bytes encodeMoves(const Moves& moves)
{
	Bytes out;
	ByteWriter writer(out);
	writer.u32(static_cast<std::uint32_t>(moves.size()));
	for (const auto& [from, to] : moves) {
		writer.u32(from);
		writer.u32(to);
	}
	return out;
}

Moves decodeMoves(const Bytes* bytes)
{
	Moves moves;
	if (bytes == nullptr) {
		return moves;
	}
	ByteReader reader(*bytes);
	std::uint32_t count = 0;
	if (!reader.u32(count)) {
		return moves;
	}
	for (std::uint32_t i = 0; i < count; ++i) {
		std::uint32_t from = 0;
		std::uint32_t to = 0;
		if (!reader.u32(from) || !reader.u32(to)) {
			return moves;
		}
		moves.emplace_back(from, to);
	}
	return moves;
}

/*! The values of a render. */
class SnapshotValues final : public MigrationValues {
public:
	explicit SnapshotValues(PreRender& pre) : pre_(pre) {}
	ParamValue read(ParameterId id) const override { return pre_.valueOf(id); }
	Error write(ParameterId id, ParamValue value) override { return pre_.replaceValue(id, std::move(value)); }
	const HostProfile& profile() const override { return pre_.profile(); }
	Point2D layerSize() const override { return {static_cast<double>(pre_.info().layerWidth), static_cast<double>(pre_.info().layerHeight)}; }
	Point2D downsample() const override { return pre_.info().downsample; }

private:
	PreRender& pre_;
};

/*! The values of the project. The one the user just changed stays as the user set it. */
class ProjectValues final : public MigrationValues {
public:
	explicit ProjectValues(ParamChange& change) : change_(change) {}
	ParamValue read(ParameterId id) const override { return change_.read(id); }
	Error write(ParameterId id, ParamValue value) override { return id == change_.changed() ? Error::none() : change_.write(id, std::move(value)); }
	const HostProfile& profile() const override { return change_.profile(); }
	Point2D layerSize() const override { return change_.layerSize(); }

private:
	ParamChange& change_;
};

/*! Moves a value where the new parameter still has its default. */
Error move(MigrationValues& values, const ParamTable& params, ParameterId from, ParameterId to, Point2D layerSize)
{
	const ParamSpec* target = params.find(to);
	if (params.find(from) == nullptr || target == nullptr || !holdsItsDefault(*target, values.read(to), layerSize)) {
		return Error::none();
	}
	return values.write(to, values.read(from));
}

}  // namespace

Versioning::Versioning(StoredVersion current, std::vector<SchemaMoves> steps, Migrate migrate) : current_(current), steps_(std::move(steps)), migrate_(std::move(migrate))
{
	std::stable_sort(steps_.begin(), steps_.end(), [](const SchemaMoves& a, const SchemaMoves& b) { return a.fromSchema < b.fromSchema; });
}

Bytes Versioning::encode(const StoredVersion& version)
{
	Bytes out;
	ByteWriter writer(out);
	writer.raw(kMagic);
	writer.u16(kForm);
	writer.u32(version.schema);
	writer.u32(version.plugin.major);
	writer.u32(version.plugin.minor);
	writer.u32(version.plugin.patch);
	return out;
}

std::optional<StoredVersion> Versioning::decode(std::span<const std::uint8_t> bytes)
{
	ByteReader reader(bytes);
	std::uint16_t form = 0;
	std::uint32_t schema = 0;
	std::uint32_t major = 0;
	std::uint32_t minor = 0;
	std::uint32_t patch = 0;
	if (!reader.magic(kMagic) || !reader.u16(form) || form != kForm || !reader.u32(schema) || !reader.u32(major) || !reader.u32(minor) || !reader.u32(patch)) {
		return std::nullopt;
	}
	return StoredVersion{schema, {major, minor, patch}};
}

StoredVersion Versioning::versionIn(const InstanceState& state)
{
	const Bytes* bytes = state.find(kStateKey);
	return bytes == nullptr ? StoredVersion{} : decode(*bytes).value_or(StoredVersion{});
}

void Versioning::setup(EffectDescriptor& descriptor)
{
	if (!descriptor.state) {
		descriptor.state.emplace();
	}
	// A new effect starts with this record, so only an old project holds another one.
	descriptor.state->entries.insert_or_assign(std::string(kStateKey), encode(current_));
}

void Versioning::paramsDeclared(ParamDeclarations& params)
{
	std::set<ParameterId> targets;
	for (const SchemaMoves& step : steps_) {
		for (const auto& [from, to] : step.moves) {
			targets.insert(to);
		}
	}
	for (ParamSpec& spec : params.specs()) {
		if (spec.hasValue() && spec.id != kInstanceState.id && (migrate_ || targets.count(spec.id) != 0)) {
			spec.notifies = true;
		}
	}
}

bool Versioning::isOld(const StoredVersion& stored) const noexcept
{
	return stored.schema < current_.schema || (stored.schema == current_.schema && stored.plugin < current_.plugin);
}

Moves Versioning::movesFrom(const StoredVersion& stored) const
{
	Moves moves;
	for (const SchemaMoves& step : steps_) {
		if (step.fromSchema >= stored.schema && step.fromSchema < current_.schema) {
			moves.insert(moves.end(), step.moves.begin(), step.moves.end());
		}
	}
	return moves;
}

Error Versioning::prepare(PreRender& pre) const
{
	const InstanceState state = pre.value(kInstanceState);
	const StoredVersion stored = versionIn(state);
	const bool old = isOld(stored);
	const Moves moves = old ? movesFrom(stored) : decodeMoves(state.find(kPendingKey));
	SnapshotValues values(pre);
	for (const auto& [from, to] : moves) {
		if (Error error = move(values, pre.snapshot().table(), from, to, values.layerSize())) {
			return error;
		}
	}
	return old && migrate_ ? migrate_(stored, current_, values) : Error::none();
}

Error Versioning::paramChanged(ParamChange& change) const
{
	InstanceState state = change.value(kInstanceState);
	const StoredVersion stored = versionIn(state);
	Moves pending = decodeMoves(state.find(kPendingKey));
	const bool old = isOld(stored);
	const std::size_t settled = std::erase_if(pending, [&](const auto& move) { return move.second == change.changed(); });
	// Without a written record a written value would migrate twice.
	if ((!old && settled == 0) || !change.profile().supports(Capability::ParameterWrites)) {
		return Error::none();
	}
	if (old) {
		ProjectValues values(change);
		for (const auto& [from, to] : movesFrom(stored)) {
			const Result<std::vector<HostTime>> keys = change.table().find(from) == nullptr ? std::vector<HostTime>{} : change.keyTimes(from);
			if (!keys.ok() || !keys.value().empty()) {
				if (to != change.changed()) {
					pending.emplace_back(from, to);
				}
				continue;
			}
			if (Error error = move(values, change.table(), from, to, values.layerSize())) {
				return error;
			}
		}
		if (migrate_) {
			if (Error error = migrate_(stored, current_, values)) {
				return error;
			}
		}
		state.entries.insert_or_assign(std::string(kStateKey), encode(current_));
		systemLog().info("The effect was brought forward from schema " + std::to_string(stored.schema) + " to " + std::to_string(current_.schema));
	}
	if (pending.empty()) {
		state.entries.erase(std::string(kPendingKey));
	} else {
		state.entries.insert_or_assign(std::string(kPendingKey), encodeMoves(pending));
	}
	return change.set(kInstanceState, std::move(state));
}

AEGRIP_NAMESPACE_END
