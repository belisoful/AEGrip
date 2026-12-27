// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Params.hpp
	@brief Parameters between AEGrip's specifications and Adobe's definitions.
*/
#pragma once

#include "Host.hpp"

#include <aegrip/ae/effect/HostTime.hpp>
#include <aegrip/ae/effect/ParamEdit.hpp>
#include <aegrip/ae/effect/Parameters.hpp>
#include <aegrip/ae/host/HostProfile.hpp>

#include <map>
#include <string>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

/*! Declares every parameter to the host. */
void addParams(const PF_InData& in, PF_OutData& out, const ParamTable& params, const HostProfile& profile);

/*! The value of a definition the host filled in. */
ParamValue valueOf(const PF_InData& in, const ParamSpec& spec, const PF_ParamDef& def);
/*! Puts a value into a definition. */
void setValue(const PF_InData& in, const ParamSpec& spec, const ParamValue& value, PF_ParamDef& def);

/*! A time as the host's functions take it. */
struct TimeArguments {
	A_long time{0};
	A_long step{1};
	A_u_long scale{1};
};
/*! A time in the host's own scale where that is exact, and in the time's scale elsewhere. */
TimeArguments timeArguments(const PF_InData& in, HostTime time) noexcept;

/*! Reads a parameter at a time through a checkout. */
ParamValue checkedOutValue(const PF_InData& in, const ParamSpec& spec, int index, HostTime time);

/*! The parameters of a command on the main thread. Values come from the array the host passes, or
    from checkouts for a command without one. */
class CommandParams final : public ParamHost {
public:
	/*! `plugin` is the identifier for the AEGP suites, or 0 where the host has none. */
	CommandParams(const PF_InData& in, PF_ParamDef** params, const HostProfile& profile, AEGP_PluginID plugin)
	: in_(in), params_(params), profile_(profile), plugin_(plugin)
	{
	}
	const HostProfile& profile() const noexcept override { return profile_; }
	Point2D layerSize() const override { return {static_cast<double>(in_.width), static_cast<double>(in_.height)}; }
	Error readCurrent(const ParamSpec& spec, int index, ParamValue& out) override;
	Error write(const ParamSpec& spec, int index, const ParamValue& value) override;
	Error setHidden(const ParamSpec& spec, int index, bool hidden) override;
	Error setEnabled(const ParamSpec& spec, int index, bool enabled) override;
	Error setName(const ParamSpec& spec, int index, const std::string& name) override;

private:
	/*! The definition as this command shows it so far. The host wants a copy, not its own one. */
	PF_ParamDef& shown(int index);
	void show(int index);
	void hideStream(int index, bool hidden);

	const PF_InData& in_;
	PF_ParamDef** params_;
	const HostProfile& profile_;
	AEGP_PluginID plugin_;
	std::map<int, PF_ParamDef> shown_;
};

}  // namespace bridge

AEGRIP_NAMESPACE_END
