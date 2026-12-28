// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostCall.hpp
	@brief What the mini host's two applications share inside: a command in progress, its arguments, and
	       the suites.
*/
#pragma once

#include "AfterEffects.hpp"
#include "Memory.hpp"

#include <functional>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <utility>

namespace minihost {

struct SmartJob;

/*! What `effect_ref` points at during a command. */
struct Call {
	const Plugin* plugin{nullptr};
	Plugin* setup{nullptr};
	const Scene* scene{nullptr};
	AppliedEffect* effect{nullptr};
	SmartJob* job{nullptr};  /*!< After Effects' render. */
	PF_Cmd command{PF_Cmd_ABOUT};
	std::thread::id thread{std::this_thread::get_id()};
	/*! The definitions the plug-in holds, with their parameters. */
	std::map<const PF_ParamDef*, int> definitions;
	std::set<const PF_ParamDef*> checkedOut;
	int references{0};
	std::vector<double> parameterTimes;

	/*! Set in a render that can be cancelled. */
	std::function<bool()> cancelled;
	/*! Premiere Pro's checkout of a layer, and the end of it. */
	std::function<PF_Err(int index, double seconds, PF_ParamDef& out)> checkOutLayer;
	std::function<void(PF_ParamDef& def)> checkInLayer;
};

/*! The effect whose command runs on the user interface's thread, for functions that name none. */
extern AppliedEffect* runningEffect;

Call& callOf(PF_ProgPtr reference, const char* function);

/*! The arguments of a command, as the host fills them in. */
struct Arguments {
	PF_InData in{};
	PF_OutData out{};
	_PF_UtilCallbacks utils{handleFunctions()};

	explicit Arguments(Call& call);
	Arguments(const Arguments&) = delete;
	Arguments& operator=(const Arguments&) = delete;
};

/*! The access to the suites of the application a plug-in was loaded for. */
SPBasicSuite* basicSuite();
/*! A suite that stays for the life of the process, filled in by a function. */
template <typename Suite, typename Fill>
const void* makeSuite(const Fill& fill)
{
	auto* suite = new Suite{};
	fill(*suite);
	return suite;
}

/*! Checks what every command has to leave behind. */
void checkAfter(const Call& call);
std::string messageOf(const PF_OutData& out);

PF_Err updateParamUI(PF_ProgPtr reference, PF_ParamIndex index, const PF_ParamDef* def);

}  // namespace minihost
