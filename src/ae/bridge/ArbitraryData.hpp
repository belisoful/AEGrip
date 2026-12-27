// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ArbitraryData.hpp
	@brief Arbitrary parameter values in the host's handles, and Adobe's callbacks for them.

	A handle holds a pointer to a shared value that never changes. A copy of a handle shares the value.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/Parameters.hpp>

#include <memory>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! A new handle that shares a value. */
PF_ArbitraryH newArbitrary(const PF_InData& in, std::shared_ptr<const void> value);
/*! The value of a handle, or null for a null handle and for memory AEGrip did not write. */
std::shared_ptr<const void> arbitraryIn(const PF_InData& in, PF_ArbitraryH handle);
/*! Makes a handle share another value. */
void replaceArbitrary(const PF_InData& in, PF_ArbitraryH& handle, std::shared_ptr<const void> value);
/*! Answers a callback for the parameter it names. */
Error answerArbitrary(const PF_InData& in, const ParamTable& params, PF_ArbParamsExtra& extra);

}  // namespace bridge

AEGRIP_NAMESPACE_END
