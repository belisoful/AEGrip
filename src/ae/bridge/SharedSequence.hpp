// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SharedSequence.hpp
	@brief The sequence data that the copies of one effect share in Premiere Pro.

	Premiere Pro renders an effect with copies whose own sequence data starts empty, and its GPU filter
	gets none. The host therefore keeps one pointer per effect for all of them and counts the copies that
	refer to it. AEGrip puts the same bytes behind that pointer that a handle holds.

	Each handle states whether it owns a part of the data, so its command to free the data gives that part
	back once. A render reads the data under a short reference of the host's that owns nothing. A host
	without this memory, or a build without the Premiere Pro SDK, shares nothing, and every function here
	then does nothing.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/host/HostProfile.hpp>
#include <aegrip/core/Types.hpp>

#include <cstdint>
#include <memory>
#include <optional>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! The host's number for an applied effect. Its copies have the same one. */
using EffectNumber = std::int32_t;
using SharedBytes = std::shared_ptr<const Bytes>;

/*! The shared data of one effect. */
class SharedSequence {
public:
	/*! The data of the effect that a command is for. */
	SharedSequence(const PF_InData& in, const HostProfile& profile);
	/*! The data of an effect by its number. */
	SharedSequence(SPBasicSuite* basic, std::optional<EffectNumber> number);

	/*! The effect's number, or nothing where nothing is shared. */
	std::optional<EffectNumber> number() const noexcept { return number_; }
	/*! The bytes as they are now, or null. */
	SharedBytes read() const;
	/*! Replaces the bytes for every copy. */
	void publish(SharedBytes bytes) const;

	/*! Adds an owner to the data that another copy registered. Null, without a new owner, when no copy
	    did. */
	SharedBytes join() const;
	/*! Registers the data and adds an owner. Null when these are the shared bytes now. Otherwise another
	    copy was first, and the answer is its bytes, which stay. */
	SharedBytes offer(SharedBytes bytes) const;
	/*! Takes an owner away. Returns whether it was the last one. */
	bool leave() const;

private:
#if defined(AEGRIP_HAS_PPRO_SDK)
	Suite<PrSDKOpaqueEffectDataSuite> suite_;
#endif
	std::optional<EffectNumber> number_;
};

}  // namespace bridge

AEGRIP_NAMESPACE_END
