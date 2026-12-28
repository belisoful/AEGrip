// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Events.hpp
	@brief Adobe's user interface events as calls of an effect's overlay and controls.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/Effect.hpp>
#include <aegrip/ae/ui/ControlSession.hpp>

#include <functional>
#include <map>
#include <memory>
#include <string>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! What an event needs besides its own data. */
struct EventCall {
	const EffectDeclaration& effect;
	const PF_InData& in;
	ParamHost& params;
	/*! The sequence data, decoded at the first use. */
	std::function<Instance&()> instance;
	std::function<void(const std::string& former)> renamed;
};

/*! The controls of the open panels. The main thread uses it. */
class PanelControls {
public:
	/*! Answers one event. `edited` receives whether the effect changed its sequence data. */
	Error answer(const EventCall& call, PF_EventExtra& extra, bool& edited);
	void clear() { panels_.clear(); }
	/*! The number of open panels. */
	std::size_t size() const noexcept { return panels_.size(); }

private:
	struct Panel {
		/*! By the host's index of a parameter. The overlay has index 0. */
		std::map<int, std::unique_ptr<ControlSession>> controls;
		/*! The row the pointer pressed, for a drag that names none. */
		PF_EffectWindowInfo row{};
		bool reported{false};
	};
	Panel& panelOf(PF_ContextH context);
	void open(PF_ContextH context);
	Error answerIn(Panel& panel, const EventCall& call, PF_EventExtra& extra, bool& edited);

	std::map<A_intptr_t, Panel> panels_;
	A_intptr_t last_{0};
};

/*! Asks the host for the events of the panels the effect draws in. */
void registerPanels(const PF_InData& in, const EffectDeclaration& effect, const HostProfile& profile);

}  // namespace bridge

AEGRIP_NAMESPACE_END
