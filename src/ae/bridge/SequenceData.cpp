// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "SequenceData.hpp"

#include <aegrip/core/Codec.hpp>

#include <algorithm>
#include <random>
#include <string_view>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

// In the handle, little-endian: "AEGS", u16 form version, u16 flags, u32 length, the instance's flat
// form, u64 the session for a handle that holds something in one, and i32 the effect's number for a
// reference. The length is stated because a host can round up the size of a handle. A later form version
// only adds bytes at the end, so an older AEGrip still reads the instance.
constexpr std::string_view kMagic = "AEGS";
constexpr std::uint16_t kFormVersion = 1;
/*! The identifier belongs to this effect alone. A copy that leaves the session starts without it. */
constexpr std::uint16_t kOwnsId = 1;
constexpr std::uint16_t kRefers = 2;
constexpr std::uint16_t kLive = 4;
constexpr std::uint16_t kCopy = 8;

/*! Tells the handles of this process from bytes that a project brings back. */
std::uint64_t session()
{
	static const std::uint64_t number = [] {
		std::random_device random;
		return std::uint64_t{random()} << 32 | random();
	}();
	return number;
}

std::span<const std::uint8_t> memoryOf(const LockedHandle& handle) noexcept
{
	return {static_cast<const std::uint8_t*>(handle.data()), handle.size()};
}

}  // namespace

StoredSequence storedSequence(std::span<const std::uint8_t> memory)
{
	ByteReader reader(memory);
	std::uint16_t form = 0;
	StoredSequence out;
	if (!reader.magic(kMagic) || !reader.u16(form) || form < kFormVersion || !reader.u16(out.flags) || !reader.bytes(out.flat)) {
		out.flags = 0;
		out.flat.assign(memory.begin(), memory.end());
		return out;
	}
	out.isReadable = true;
	std::uint32_t low = 0;
	std::uint32_t high = 0;
	if ((out.flags & (kRefers | kLive | kCopy)) == 0 || !reader.u32(low) || !reader.u32(high) || (std::uint64_t{high} << 32 | low) != session()) {
		return out;
	}
	out.holding.isLive = (out.flags & kLive) != 0;
	out.holding.isCopy = (out.flags & kCopy) != 0;
	EffectNumber number = 0;
	if ((out.flags & kRefers) != 0 && reader.i32(number)) {
		out.holding.reference = number;
	}
	return out;
}

StoredSequence storedSequence(const PF_InData& in)
{
	const LockedHandle locked(in, in.sequence_data);
	return storedSequence(memoryOf(locked));
}

Instance decodeSequence(std::span<const std::uint8_t> memory, const std::shared_ptr<const FlatType>& type)
{
	const StoredSequence stored = storedSequence(memory);
	Error problem;
	Instance instance = Instance::restore(stored.flat, type, &problem);
	if (problem) {
		systemLog().error(problem.describe());
	}
	if ((stored.flags & kOwnsId) != 0) {
		instance.confirmId();
	}
	return instance;
}

Instance decodeSequence(const PF_InData& in, const std::shared_ptr<const FlatType>& type)
{
	if (in.sequence_data == nullptr) {
		return Instance::create(type);
	}
	const LockedHandle locked(in, in.sequence_data);
	return decodeSequence(memoryOf(locked), type);
}

Instance decodeSequence(const PF_InData& in, const SharedSequence& shared, const std::shared_ptr<const FlatType>& type)
{
	if (const SharedBytes bytes = shared.read()) {
		return decodeSequence(*bytes, type);
	}
	return decodeSequence(in, type);
}

Instance decodeSequenceForRender(const PF_InData& in, const SharedSequence& shared, const std::shared_ptr<const FlatType>& type)
{
	const Suite<PF_EffectSequenceDataSuite1> suite(in);
	PF_ConstHandle handle = nullptr;
	if (suite) {
		require(suite->PF_GetConstSequenceData(in.effect_ref, &handle), "PF_GetConstSequenceData");
	}
	if (handle == nullptr) {
		return decodeSequence(in, shared, type);
	}
	// The host's handle functions take a handle they may change, and this one is never written.
	const PF_Handle readable = reinterpret_cast<PF_Handle>(const_cast<void**>(handle));
	const auto size = static_cast<std::size_t>(in.utils->host_get_handle_size(readable));
	return decodeSequence({static_cast<const std::uint8_t*>(*handle), *handle == nullptr ? 0 : size}, type);
}

Bytes encodeSequence(const Instance& instance, Identity identity, const Holding& holding)
{
	const Bytes flat = instance.flatten();
	const bool isHeld = holding.reference || holding.isLive || holding.isCopy;
	if (!isHeld && !Instance::isFlatForm(flat)) {
		// Bytes AEGrip never understood leave the session as they came.
		return flat;
	}
	Bytes out;
	ByteWriter writer(out);
	writer.raw(kMagic);
	writer.u16(kFormVersion);
	writer.u16(static_cast<std::uint16_t>((identity == Identity::Kept && instance.ownsId() ? kOwnsId : 0) | (holding.reference ? kRefers : 0) | (holding.isLive ? kLive : 0) | (holding.isCopy ? kCopy : 0)));
	writer.bytes(flat);
	if (isHeld) {
		writer.u32(static_cast<std::uint32_t>(session()));
		writer.u32(static_cast<std::uint32_t>(session() >> 32));
	}
	if (holding.reference) {
		writer.i32(*holding.reference);
	}
	return out;
}

bool storeSequence(const PF_InData& in, PF_OutData& out, const Bytes& bytes)
{
	{
		const LockedHandle current(in, in.sequence_data);
		const std::span<const std::uint8_t> memory = memoryOf(current);
		if (memory.size() >= bytes.size() && std::equal(bytes.begin(), bytes.end(), memory.begin())) {
			out.sequence_data = in.sequence_data;
			return false;
		}
	}
	out.sequence_data = newHandle(in, bytes.data(), bytes.size());
	disposeHandle(in, in.sequence_data);
	return true;
}

void FlattenedSequences::keepLife(Bytes flat)
{
	const std::lock_guard lock(mutex_);
	++lives_[std::move(flat)];
}

bool FlattenedSequences::takeLife(const Bytes& flat)
{
	const std::lock_guard lock(mutex_);
	const auto found = lives_.find(flat);
	if (found == lives_.end()) {
		return false;
	}
	if (--found->second == 0) {
		lives_.erase(found);
	}
	return true;
}

void FlattenedSequences::keepReference(EffectNumber number)
{
	const std::lock_guard lock(mutex_);
	++references_[number];
}

bool FlattenedSequences::takeReference(std::optional<EffectNumber> number)
{
	const std::lock_guard lock(mutex_);
	const auto found = number ? references_.find(*number) : references_.end();
	if (found == references_.end()) {
		return false;
	}
	if (--found->second == 0) {
		references_.erase(found);
	}
	return true;
}

void FlattenedSequences::clear()
{
	const std::lock_guard lock(mutex_);
	lives_.clear();
	references_.clear();
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
