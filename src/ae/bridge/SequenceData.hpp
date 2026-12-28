// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SequenceData.hpp
	@brief An `Instance` in the host's sequence data handle.

	The handle always holds flat bytes, so the host may move, copy, and save it at any time
	(Q-ADOBE-ANY-011). Each command decodes what it needs. In a host whose copies of an effect share
	data, the shared bytes are the newest, and the handle stands in where there are none.

	A handle in use also states what it holds in this session: the start of an effect's life, or a part of
	the shared data. Flat bytes for a project state none of it. `FlattenedSequences` remembers it from the
	command that flattens the data to the one that sets it up again.
*/
#pragma once

#include "Host.hpp"
#include "SharedSequence.hpp"

#include <aegrip/ae/effect/Instance.hpp>

#include <map>
#include <memory>
#include <mutex>
#include <span>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The memory of a handle of `size` bytes as an instance. Memory AEGrip cannot read gives a new instance
    and a line in the log. */
Instance decodeSequence(std::span<const std::uint8_t> memory, const std::shared_ptr<const FlatType>& type);
/*! The instance in the arguments' own handle, whatever the copies share. */
Instance decodeSequence(const PF_InData& in, const std::shared_ptr<const FlatType>& type);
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

/*! What a handle holds in this session. */
struct Holding {
	/*! The effect whose shared data the handle owns a part of. The start of that effect's life belongs to
	    the shared data. */
	std::optional<EffectNumber> reference;
	/*! The handle owns the start of a life by itself. */
	bool isLive{false};
	/*! A render's copy, which follows the shared data and never changes it. */
	bool isCopy{false};
};

/*! The bytes of an instance as a handle holds them. */
Bytes encodeSequence(const Instance& instance, Identity identity = Identity::Kept, const Holding& holding = {});

/*! What a handle's memory says without the author's type. */
struct StoredSequence {
	std::uint16_t flags{0};
	Bytes flat;  /*!< The instance's flat form, or all of the memory when AEGrip cannot read it. */
	Holding holding;
	bool isReadable{false};
};
StoredSequence storedSequence(std::span<const std::uint8_t> memory);
/*! The one in the arguments. */
StoredSequence storedSequence(const PF_InData& in);

/*! Puts bytes into the host's sequence data. Returns whether they differ from the ones there. */
bool storeSequence(const PF_InData& in, PF_OutData& out, const Bytes& bytes);

/*! What flattened data held before. A host flattens the data of an effect that lives on, for a save or a
    duplicate, and sets the data up again afterwards. Safe on several threads at once. */
class FlattenedSequences {
public:
	void keepLife(Bytes flat);
	/*! Whether these bytes came from a handle that owned the start of a life. Each one counts once. The
	    bytes decide, because a duplicate has the same identifier and the host does not say which is which. */
	bool takeLife(const Bytes& flat);
	void keepReference(EffectNumber number);
	bool takeReference(std::optional<EffectNumber> number);
	void clear();

private:
	std::mutex mutex_;
	std::map<Bytes, int> lives_;
	std::map<EffectNumber, int> references_;
};

}  // namespace bridge

AEGRIP_NAMESPACE_END
