// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "SequenceData.hpp"

#include <aegrip/core/Codec.hpp>

#include <algorithm>
#include <string_view>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

// In the handle, little-endian: "AEGS", u16 form version, u16 flags, u32 length, the instance's flat
// form, and i32 the effect's number with the flag for a reference. The length is stated because a host
// can round up the size of a handle. A later form version only adds bytes at the end, so an older AEGrip
// still reads the instance.
constexpr std::string_view kMagic = "AEGS";
constexpr std::uint16_t kFormVersion = 1;
/*! The identifier belongs to this effect alone. A copy that leaves the session starts without it. */
constexpr std::uint16_t kOwnsId = 1;
/*! The handle counts as a reference to shared data. */
constexpr std::uint16_t kRefers = 2;

/*! The parts of the bytes. */
struct Stored {
	std::uint16_t flags{0};
	Bytes flat;
	std::optional<EffectNumber> reference;
};

std::optional<Stored> parse(std::span<const std::uint8_t> memory)
{
	ByteReader reader(memory);
	std::uint16_t form = 0;
	Stored out;
	if (!reader.magic(kMagic) || !reader.u16(form) || form < kFormVersion || !reader.u16(out.flags) || !reader.bytes(out.flat)) {
		return std::nullopt;
	}
	EffectNumber number = 0;
	if ((out.flags & kRefers) != 0 && reader.i32(number)) {
		out.reference = number;
	}
	return out;
}

std::span<const std::uint8_t> memoryOf(const LockedHandle& handle) noexcept
{
	return {static_cast<const std::uint8_t*>(handle.data()), handle.size()};
}

}  // namespace

Instance decodeSequence(std::span<const std::uint8_t> memory, const std::shared_ptr<const FlatType>& type)
{
	const std::optional<Stored> stored = parse(memory);
	if (!stored) {
		systemLog().error("The sequence data is damaged. The effect starts with its defaults.");
		return Instance::create(type);
	}
	Error problem;
	Instance instance = Instance::restore(stored->flat, type, &problem);
	if (problem) {
		systemLog().error(problem.describe());
	}
	if ((stored->flags & kOwnsId) != 0) {
		instance.confirmId();
	}
	return instance;
}

Instance decodeSequence(const PF_InData& in, const SharedSequence& shared, const std::shared_ptr<const FlatType>& type)
{
	if (const SharedBytes bytes = shared.read()) {
		return decodeSequence(*bytes, type);
	}
	if (in.sequence_data == nullptr) {
		return Instance::create(type);
	}
	const LockedHandle locked(in, in.sequence_data);
	return decodeSequence(memoryOf(locked), type);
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

Bytes encodeSequence(const Instance& instance, Identity identity, std::optional<EffectNumber> reference)
{
	Bytes out;
	ByteWriter writer(out);
	writer.raw(kMagic);
	writer.u16(kFormVersion);
	writer.u16(static_cast<std::uint16_t>((identity == Identity::Kept && instance.ownsId() ? kOwnsId : 0) | (reference ? kRefers : 0)));
	writer.bytes(instance.flatten());
	if (reference) {
		writer.i32(*reference);
	}
	return out;
}

std::optional<EffectNumber> referenceIn(const PF_InData& in)
{
	const LockedHandle locked(in, in.sequence_data);
	const std::optional<Stored> stored = parse(memoryOf(locked));
	return stored ? stored->reference : std::nullopt;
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

}  // namespace bridge

AEGRIP_NAMESPACE_END
