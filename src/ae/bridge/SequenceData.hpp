// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SequenceData.hpp
	@brief An `Instance` in the host's sequence data handle.

	The handle always holds flat bytes, so the host may move, copy, and save it at any time
	(Q-ADOBE-ANY-011). Each command decodes what it needs. In a host whose copies of an effect share
	data, the shared bytes are the newest, and the handle stands in where there are none.
*/
#pragma once

#include "Host.hpp"
#include "SharedSequence.hpp"

#include <aegrip/ae/effect/Instance.hpp>

#include <memory>
#include <span>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The memory of a handle of `size` bytes as an instance. Memory AEGrip cannot read gives a new instance
    and a line in the log. */
Instance decodeSequence(std::span<const std::uint8_t> memory, const std::shared_ptr<const FlatType>& type);
/*! The instance a command reads: the shared one, the one in the arguments, or a new one for a null
    handle. */
Instance decodeSequence(const PF_InData& in, const SharedSequence& shared, const std::shared_ptr<const FlatType>& type);
/*! The instance a smart render reads. After Effects gives it through a suite and leaves the handle of
    the arguments null (Q-AE-002). */
Instance decodeSequenceForRender(const PF_InData& in, const SharedSequence& shared, const std::shared_ptr<const FlatType>& type);

/*! Whether the identifier stays this effect's own. A copy the host saves or duplicates starts without
    it, because two effects can come from one copy. */
enum class Identity : std::uint8_t {
	Kept = 0,
	Shared,
};

/*! The bytes of an instance as a handle holds them. `reference` states that the handle counts as a
    reference to the shared data of that effect. Only a handle in use states it. */
Bytes encodeSequence(const Instance& instance, Identity identity = Identity::Kept, std::optional<EffectNumber> reference = std::nullopt);
/*! The effect whose shared data the handle of the arguments refers to, or nothing. */
std::optional<EffectNumber> referenceIn(const PF_InData& in);
/*! Puts bytes into the host's sequence data. Returns whether they differ from the ones there. */
bool storeSequence(const PF_InData& in, PF_OutData& out, const Bytes& bytes);

}  // namespace bridge

AEGRIP_NAMESPACE_END
