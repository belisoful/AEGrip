// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  NativeValues.hpp
	@brief One face for what the kinds of native commands let an adapter read, write, and show.

	Introduced in AEGrip 0.1.0. An object lives for one command, on that command's thread.
*/
#pragma once

#include "NativeForm.hpp"

#include <aegrip/ae/effect/InstanceState.hpp>
#include <aegrip/ae/effect/ParamEdit.hpp>
#include <aegrip/ae/effect/PreRender.hpp>
#include <aegrip/ae/features/Analysis.hpp>
#include <aegrip/ae/features/Versioning.hpp>
#include <aegrip/ae/ui/EffectControl.hpp>

#include <memory>
#include <optional>
#include <string>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

namespace adapters {

/*! When a command runs, in the host's terms. */
struct Moment {
	HostTime now;
	Rational rate{24, 1};
	HostTime duration;
	PointSpace space;
	double pixelAspect{1.0};
};

/*! The native parameters of a command. The defaults refuse, so a kind of command states only what it can. */
class NativeValues {
public:
	virtual ~NativeValues() = default;
	virtual const HostProfile& profile() const = 0;
	virtual Moment moment() const = 0;
	virtual ParamValue read(ParameterId id) = 0;
	virtual ParamValue readAt(ParameterId id, HostTime time) = 0;
	virtual Result<std::vector<HostTime>> keyTimes(ParameterId id);
	virtual Error editKeys(ParameterId id, ParamKeyEdit edit);
	virtual bool writes() const { return false; }
	virtual Error write(ParameterId id, ParamValue value);
	virtual bool changesAppearance() const { return false; }
	virtual Error hide(ParameterId id, bool hidden);
	virtual Error enable(ParameterId id, bool enabled);
	virtual Error rename(ParameterId id, const std::string& name);
	virtual void showMessage(std::string text);
	/*! Lends a frame of the effect's input, in a user's click alone. */
	virtual Error readInput(HostTime time, const InputUse& use);
	/*! Never null. */
	virtual std::unique_ptr<ProgressDialog> startProgress(const std::string& title);
	virtual Error movePlayhead(HostTime time);
	virtual Result<std::vector<HostTime>> effectStarts();
	/*! The effect's keyed data, or nothing where the command cannot read it. */
	virtual std::optional<InstanceState> state() { return std::nullopt; }
};

std::unique_ptr<NativeValues> valuesOf(ParamChange& change);
std::unique_ptr<NativeValues> valuesOf(ParamAppearance& params);
/*! For one event of a control. */
std::unique_ptr<NativeValues> valuesOf(UiParameters& params);
std::unique_ptr<NativeValues> valuesOf(PreRender& pre);
std::unique_ptr<NativeValues> valuesOf(MigrationValues& values);

/*! The input of an analysis: its frames in the form a render sees, premultiplied 32-bit float RGBA. */
AnalysisInput analysisInput(NativeValues& values);

/*! A time in frames as the host counts it. The moment's own time comes back exactly. */
HostTime hostTime(Time frames, const Moment& at);

}  // namespace adapters

AEGRIP_NAMESPACE_END
