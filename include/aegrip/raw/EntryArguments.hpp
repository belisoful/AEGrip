// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EntryArguments.hpp
	@brief Adobe's own arguments of a command, for what AEGrip does not cover.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/ae/effect/Command.hpp>
#include <aegrip/raw/Adobe.hpp>

AEGRIP_NAMESPACE_BEGIN

namespace raw {

/*! What the host passed to the entry point. */
struct EntryArguments {
	PF_Cmd command;
	PF_InData* in;
	PF_OutData* out;
	PF_ParamDef** params;
	PF_LayerDef* output;
	void* extra;
};

/*! The arguments of the call that `Effect::command` sees. */
inline const EntryArguments& entryArguments(const CommandCall& call) noexcept
{
	return *static_cast<const EntryArguments*>(call.arguments);
}

}  // namespace raw

AEGRIP_NAMESPACE_END
