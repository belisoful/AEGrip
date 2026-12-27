// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SequenceData.hpp
	@brief An `Instance` in the host's sequence data handle.

	The handle always holds flat bytes, so the host may move, copy, and save it at any time
	(Q-ADOBE-ANY-011). Each command decodes what it needs.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/Instance.hpp>

#include <memory>
#include <span>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The memory of a handle of `size` bytes as an instance. Memory AEGrip cannot read gives a new instance
    and a line in the log. */
Instance decodeSequence(std::span<const std::uint8_t> memory, const std::shared_ptr<const FlatType>& type);
/*! The same from a handle. A null one gives a new instance. */
Instance decodeSequence(const PF_InData& in, PF_Handle handle, const std::shared_ptr<const FlatType>& type);
/*! The instance a render reads. After Effects gives it through a suite and leaves the handle of the
    arguments null (Q-AE-002). */
Instance decodeSequenceForRender(const PF_InData& in, const std::shared_ptr<const FlatType>& type);

/*! Whether the identifier stays this effect's own. A copy the host saves or duplicates starts without
    it, because two effects can come from one copy. */
enum class Identity : std::uint8_t {
	Kept = 0,
	Shared,
};

/*! The bytes of an instance as a handle holds them. */
Bytes encodeSequence(const Instance& instance, Identity identity = Identity::Kept);
/*! Puts an instance into the host's sequence data. Returns whether the bytes differ from the ones
    there. */
bool storeSequence(const PF_InData& in, PF_OutData& out, const Instance& instance, Identity identity = Identity::Kept);

}  // namespace bridge

AEGRIP_NAMESPACE_END
