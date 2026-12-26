// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamEdit.hpp
	@brief Reading, writing, and showing parameters outside a render.

	Introduced in AEGrip 0.1.0. Adobe accepts a new value only while it reports a user's change or a
	click, drag, or key event. A hook that runs then receives a `ParamWriter`. No other hook does.
*/
#pragma once

#include <aegrip/ae/effect/Instance.hpp>
#include <aegrip/ae/effect/Parameters.hpp>
#include <aegrip/ae/host/HostProfile.hpp>

#include <memory>
#include <string>
#include <string_view>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

/*! What a parameter edit needs from the host. The bridge implements it. */
class ParamHost {
public:
	virtual ~ParamHost() = default;
	virtual const HostProfile& profile() const noexcept = 0;
	/*! The size in pixels of the layer the effect is on. */
	virtual Point2D layerSize() const = 0;
	/*! Reads the value at the host's current time. */
	virtual Error readCurrent(const ParamSpec& spec, int index, ParamValue& out) = 0;
	virtual Error write(const ParamSpec& spec, int index, const ParamValue& value) = 0;
	virtual Error setHidden(const ParamSpec& spec, int index, bool hidden) = 0;
	virtual Error setEnabled(const ParamSpec& spec, int index, bool enabled) = 0;
	virtual Error setName(const ParamSpec& spec, int index, const std::string& name) = 0;
};

/*! Reads the parameters' current values. */
class ParamReader {
public:
	ParamReader(const ParamTable& params, ParamHost& host) : params_(params), host_(host) {}

	/*! The current value. A parameter the host does not offer gives its default. A failure of the host
	    throws. */
	template <typename Handle>
	typename Handle::ValueType value(Handle handle) const
	{
		using V = typename Handle::ValueType;
		const ParamValue found = read(handle.id);
		if constexpr (Handle::kType == ParamType::Arbitrary) {
			return *static_cast<const V*>(found.arbitrary.get());
		} else {
			return found.value.template as<V>();
		}
	}
	/*! The key of the chosen popup entry. */
	std::string entry(PopupParam popup) const;
	const HostProfile& profile() const noexcept { return host_.profile(); }

protected:
	const ParamSpec& spec(ParameterId id) const;
	ParamValue read(ParameterId id) const;
	const ParamTable& params_;
	ParamHost& host_;
};

/*! Reads and writes the parameters' current values. */
class ParamWriter : public ParamReader {
public:
	using ParamReader::ParamReader;

	/*! Writes a value, brought into the parameter's range. The user can undo it.

		@return An error where the host does not keep a written value (Q-PPRO-001). */
	template <typename Handle>
	Error set(Handle handle, typename Handle::ValueType value)
	{
		if constexpr (Handle::kType == ParamType::Arbitrary) {
			return write(handle.id, {{}, std::make_shared<const typename Handle::ValueType>(std::move(value))});
		} else {
			return write(handle.id, {Value(std::move(value)), nullptr});
		}
	}
	/*! Chooses a popup entry by its key. */
	Error setEntry(PopupParam popup, std::string_view key);

private:
	Error write(ParameterId id, ParamValue value);
};

/*! A user's change of a parameter, or a click on a button. */
class ParamChange : public ParamWriter {
public:
	ParamChange(ParameterId changed, Instance& instance, const ParamTable& params, ParamHost& host)
	: ParamWriter(params, host), changed_(changed), instance_(instance)
	{
	}
	/*! The parameter that changed. */
	ParameterId changed() const noexcept { return changed_; }
	/*! Whether a parameter is the one that changed. */
	template <typename Handle>
	bool is(Handle handle) const noexcept
	{
		return handle.id == changed_;
	}
	Instance& instance() noexcept { return instance_; }

private:
	ParameterId changed_;
	Instance& instance_;
};

/*! Changes how parameters look. Adobe forbids a change of a value here. */
class ParamAppearance : public ParamReader {
public:
	using ParamReader::ParamReader;

	template <typename Handle>
	Error setHidden(Handle handle, bool hidden)
	{
		return hide(handle.id, hidden);
	}
	/*! @return An error where the host shows no disabled state (Q-PPRO-003). */
	template <typename Handle>
	Error setEnabled(Handle handle, bool enabled)
	{
		return enable(handle.id, enabled);
	}
	/*! @return An error where the host ignores a new name (Q-PPRO-003), or for a name above 31 bytes. */
	template <typename Handle>
	Error setName(Handle handle, const std::string& name)
	{
		return rename(handle.id, name);
	}

private:
	Error hide(ParameterId id, bool hidden);
	Error enable(ParameterId id, bool enabled);
	Error rename(ParameterId id, const std::string& name);
};

AEGRIP_NAMESPACE_END
