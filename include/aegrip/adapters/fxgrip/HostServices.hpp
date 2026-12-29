// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  HostServices.hpp
	@brief The host seam: the abstract services an effect, its parameters, and its extensions
	       reach the host through.

	Introduced in AEGrip 0.1.0. This is FxGrip's `FxGripEffectHost` plus `FxGripAPIAccessing`
	retyped as the neutral interface `Research/Comparison.md` §5.5 proposes. The adapter
	implements every service over the suites; the mini host and the tests implement them over
	fakes. Each service names the phases in which it is valid, and the adapter checks the phase in
	debug builds.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Namespace.hpp>
#include <aegrip/core/Error.hpp>
#include <aegrip/adapters/fxgrip/Flags.hpp>
#include <aegrip/ae/host/HostProfile.hpp>
#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/core/Services.hpp>
#include <aegrip/core/Types.hpp>
#include <aegrip/core/Value.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! What the host does with an effect while the author's code runs. Introduced in AEGrip 0.1.0. */
enum class Phase : std::uint8_t {
	None = 0,
	CreateInstance,   /*!< A new, opened, or duplicated effect. The host gives no parameters here. */
	InstanceChanged,  /*!< The user changed a value or clicked a button. The one phase that writes values. */
	UpdateInterface,  /*!< The host refreshes the Effect Controls panel. The phase that hides and renames. */
	Interact,         /*!< An event of a control the effect draws. */
	BuildSnapshot,    /*!< Before a render: every value is read. */
	Render,
	Destroy,
};
/*! The name of a phase. */
std::string_view toString(Phase phase) noexcept;

/*! The plug-in's and the instance's identity. The plug-in identity comes from the manifest,
    which ends FxGrip's dependency on a private host member. */
struct Identity {
	std::string pluginId;         /*!< `EffectIdentity::pluginId`. */
	std::string pluginUuid;       /*!< The manifest UUID. */
	Version pluginVersion;
	std::string instanceId;       /*!< Unique per instance in this process. */
	std::filesystem::path bundlePath;
};

/*! Typed parameter access at a time. Every call posts the matching API event, so observers can
    localize labels, mirror values, or veto writes. */
class ParameterService {
public:
	virtual ~ParameterService() = default;

	/*! The value at a time. */
	virtual Error get(ParameterId id, Time time, Value& out) = 0;
	/*! The value at the current time, where the host defines one. */
	virtual Error getCurrent(ParameterId id, Value& out) = 0;
	/*! Writes a keyframe at a time, or the value when the parameter does not animate. */
	virtual Error set(ParameterId id, Time time, const Value& value) = 0;
	/*! Writes the value at the current time. */
	virtual Error setCurrent(ParameterId id, const Value& value) = 0;
	virtual Error getFlags(ParameterId id, HostFlags& out) = 0;
	virtual Error setFlags(ParameterId id, HostFlags flags) = 0;
	virtual Error getLabel(ParameterId id, std::string& out) = 0;
	virtual Error setLabel(ParameterId id, std::string_view label) = 0;
	virtual Error setHint(ParameterId id, std::string_view hint) = 0;
	virtual Error setOptions(ParameterId id, const std::vector<ChoiceOption>& options) = 0;
	virtual Error setRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) = 0;
	virtual Error setDisplayRange(ParameterId id, const std::vector<double>& minimum, const std::vector<double>& maximum) = 0;
	virtual Error keyframeCount(ParameterId id, int& out) = 0;
	virtual Error keyframeTime(ParameterId id, int index, Time& out) = 0;
	virtual Error deleteAllKeyframes(ParameterId id) = 0;
	/*! Removes the keyframes of a parameter and writes new ones. After an error the parameter can be left
	    with a part of them. Introduced in AEGrip 0.1.0. */
	virtual Error replaceKeyframes(ParameterId id, const std::vector<std::pair<Time, Value>>& keys);
	/*! Whether a write is legal right now. */
	virtual bool canWrite() const = 0;
	/*! The manifest record for an ID, or null. */
	virtual const ParameterSpec* spec(ParameterId id) const = 0;
	/*! The value a record's default stands for. A host that knows the project places a fractional
	    default in it. Introduced in AEGrip 0.1.0. */
	virtual Value defaultValue(const ParameterSpec& spec) const { return spec.defaultValue; }
	/*! The ID for a key, or `kParameterIdNone`. */
	virtual ParameterId idForKey(std::string_view key) const = 0;
	/*! Every parameter the host holds for this instance, in declaration order. */
	virtual std::vector<ParameterId> ids() const = 0;
};

/*! The complete seam. */
class HostServices {
public:
	virtual ~HostServices() = default;
	virtual const Identity& identity() const = 0;
	virtual const HostProfile& profile() const = 0;
	virtual Phase phase() const = 0;
	virtual ParameterService& parameters() = 0;
	virtual PersistenceService& persistence() = 0;
	virtual FeedbackService& feedback() = 0;
	virtual ThreadingService& threading() = 0;
	virtual LogService& log() = 0;
	virtual TimeService& time() = 0;
	virtual PathService& paths() = 0;
};

/*! An RAII window for parameter writes outside a host callback: AEGrip's form of FxGrip's
    out-of-band access. Adobe's hosts take writes in a click or a change only, and make each one an
    undo step of its own. The destructor closes the window and posts `Flush` when `flush` was requested. */
class EditScope {
public:
	EditScope(HostServices& services, std::string_view name, bool flushOnClose = true);
	~EditScope();
	EditScope(const EditScope&) = delete;
	EditScope& operator=(const EditScope&) = delete;
	bool open() const noexcept { return open_; }
	void close();

	/*! The hook the adapter installs. */
	struct Hooks {
		std::function<Error(std::string_view)> begin;
		std::function<Error()> end;
		std::function<void()> flush;
	};
	static void setHooks(HostServices& services, Hooks hooks);

private:
	HostServices& services_;
	bool flush_;
	bool open_{false};
};

AEGRIP_FXGRIP_NAMESPACE_END
