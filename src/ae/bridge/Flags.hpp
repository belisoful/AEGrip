// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Flags.hpp
	@brief An effect's declaration in Adobe's numbers, for the running effect and for its resource.
*/
#pragma once

#include <aegrip/ae/effect/Effect.hpp>
#include <aegrip/raw/Adobe.hpp>

#include <string>
#include <string_view>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! Adobe's two words of flags. */
struct OutFlags {
	PF_OutFlags first{PF_OutFlag_NONE};
	PF_OutFlags2 second{PF_OutFlag2_NONE};
	bool operator==(const OutFlags&) const = default;
};

/*! Whether this build holds a backend that renders on the GPU. */
#if defined(AEGRIP_HAS_METAL)
inline constexpr bool kHasGpuBackend = true;
#else
inline constexpr bool kHasGpuBackend = false;
#endif

/*! The flags the host gets. Without a backend no flag offers a render on the GPU, whatever the effect declares.
    The resource and the running effect both take their flags from here, so they agree. */
OutFlags outFlags(const EffectFlags& flags, bool hasGpuBackend = kHasGpuBackend) noexcept;
/*! A version in Adobe's 32 bits. */
A_u_long packedVersion(const EffectVersion& version) noexcept;

/*! The source of an effect's PiPL resource, in the language of Apple's `Rez` and Adobe's template. */
std::string piplSource(const EffectDeclaration& declaration, std::string_view entryName);

/*! The bytes of the same resource for Windows. The build puts them into the plug-in as a file. The resource
    compiler changes bytes from 0x80 on in a string literal (Q-ADOBE-ANY-003). One file serves x64 and ARM. */
std::string windowsPipl(const EffectDeclaration& declaration, std::string_view entryName);

/*! The reserved word of the resource and of the registration. Adobe's samples state it. */
inline constexpr A_long kReservedInfo = 8;

}  // namespace bridge

AEGRIP_NAMESPACE_END
