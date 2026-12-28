// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ContentView.hpp
	@brief The parts of the Windows view that the tool window and the tests use.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include "WindowThread.hpp"

#include <aegrip/core/ViewContent.hpp>

#include <vector>

AEGRIP_NAMESPACE_BEGIN

namespace win {

/*! Tells a view that its parent changed. Windows sends a child no message for it. */
void viewParentChanged(HWND view) noexcept;

/*! A popup menu with the rows. The command of a row is its index plus one. */
HMENU makeViewMenu(const std::vector<ViewMenuItem>& rows);

}  // namespace win

AEGRIP_NAMESPACE_END
