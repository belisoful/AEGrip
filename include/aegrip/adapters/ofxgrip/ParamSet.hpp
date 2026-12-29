// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ParamSet.hpp
	@brief The parameters of an effect object: values, keyframes, curves, and controls.

	Introduced in AEGrip 0.1.0. Every read and write works on the command that the calling thread is in
	(`HostInstance`).

	@discussion Adobe lets an effect do less than OpenFX does:
	- A value is written only in a change of a parameter, and at the current time. A parameter with
	  keyframes gets a keyframe there.
	- The entries of a menu and ranges cannot be changed. Those calls give `Unsupported`.
	- Keyframes can be changed in After Effects. In Premiere Pro such a call gives `Unsupported`.
	- A label, a visibility, and an enabled state show at the next refresh of the panel. The object keeps
	  them, as an OpenFX plug-in does, so `created` states them again.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/HostInstance.hpp>
#include <aegrip/adapters/ofxgrip/ParamDeclaration.hpp>
#include <aegrip/adapters/ofxgrip/RenderSnapshot.hpp>
#include <aegrip/core/Error.hpp>

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class LoweredEffect;
struct LoweredParam;

/*! A change of a parameter's control. The members the call changes are set. */
struct ParamControlChange {
	std::optional<std::string> label;
	std::optional<bool> secret;
	std::optional<bool> enabled;
};

/*! Sees the parameter traffic of an effect. A render thread reads parameters, so `afterRead` may run on
    any thread. */
class ParamObserver {
public:
	virtual ~ParamObserver() = default;
	/*! Runs before a write. It may change the value, and an error rejects the write. Setting `answered`
	    ends the write there, and the caller sees success. */
	virtual Error beforeWrite(const ParamDeclaration& param, std::optional<Time> time, Value& value, bool& answered) { (void)param; (void)time; (void)value; (void)answered; return Error::none(); }
	virtual void afterWrite(const ParamDeclaration& param, std::optional<Time> time, const Value& value) { (void)param; (void)time; (void)value; }
	/*! Runs after a read. It may replace the value the caller gets. */
	virtual void afterRead(const ParamDeclaration& param, std::optional<Time> time, Value& value) { (void)param; (void)time; (void)value; }
	/*! `beforeWrite` for a label, a visibility, or an enabled state. */
	virtual Error beforeControlChange(const ParamDeclaration& param, ParamControlChange& change, bool& answered) { (void)param; (void)change; (void)answered; return Error::none(); }
	virtual void afterControlChange(const ParamDeclaration& param, const ParamControlChange& change) { (void)param; (void)change; }
	/*! Runs after a label or the flags were read, with those members set. It may replace them. */
	virtual void afterControlRead(const ParamDeclaration& param, ParamControlChange& read) { (void)param; (void)read; }
};

class ParamSet {
public:
	/*! The adapter makes it. `lowered` outlives it. */
	ParamSet(HostInstance& host, const LoweredEffect& lowered) : host_(host), lowered_(lowered) {}
	ParamSet(const ParamSet&) = delete;
	ParamSet& operator=(const ParamSet&) = delete;

	const ParamDeclaration* declaration(ParameterId id) const noexcept;
	const ParamDeclaration* declaration(std::string_view name) const noexcept;
	/*! Every parameter, in the order it was declared. */
	std::vector<const ParamDeclaration*> declarations() const;
	/*! Names a parameter the effect did not declare itself, such as a kernel's. The handle is empty when
	    no parameter has the name. */
	ParamHandle handle(std::string_view name) const;
	/*! Whether the parameter has a form in Adobe's hosts. */
	bool exists(const ParamHandle& param) const noexcept;

	/*! The value at a time, or at the host's current time without one. A failed read gives the declared
	    default. A render reads the snapshot's value. */
	template <typename T>
	T get(const ParamOf<T>& param, std::optional<Time> time = std::nullopt) const
	{
		Value value;
		read(param.id, time, value);
		return detail::paramValueAs<T>(value, T{});
	}
	/*! Sets the value. `WrongPhase` outside a change of a parameter. */
	template <typename T>
	Error set(const ParamOf<T>& param, const std::type_identity_t<T>& value, std::optional<Time> time = std::nullopt)
	{
		return write(param.id, time, detail::paramValue(value));
	}
	Error read(ParameterId id, std::optional<Time> time, Value& out) const;
	Error write(ParameterId id, std::optional<Time> time, Value value);

	Error keyCount(const ParamHandle& param, unsigned& out) const;
	Error keyTimes(const ParamHandle& param, std::vector<Time>& out) const;
	Error deleteKey(const ParamHandle& param, Time time);
	Error deleteAllKeys(const ParamHandle& param);
	/*! Copies the value. A parameter with keyframes gives `Unsupported`. */
	Error copy(const ParamHandle& to, const ParamHandle& from, Time offset = 0);

	/*! A curve at a time and a position, read as straight lines between its points. */
	Error curveValue(const ParametricParam& param, int curve, Time time, double position, double& out) const;
	Error curvePoints(const ParametricParam& param, int curve, Time time, std::vector<Point2D>& out) const;
	Error addCurvePoint(const ParametricParam& param, int curve, Time time, Point2D point, bool addKey = false);
	Error setCurvePoint(const ParametricParam& param, int curve, Time time, int index, Point2D point, bool addKey = false);
	Error deleteCurvePoint(const ParametricParam& param, int curve, int index);
	Error deleteCurvePoints(const ParametricParam& param, int curve);

	Error setLabel(const ParamHandle& param, const std::string& label) { return changeControl(param.id, {label, std::nullopt, std::nullopt}); }
	Error setSecret(const ParamHandle& param, bool secret) { return changeControl(param.id, {std::nullopt, secret, std::nullopt}); }
	Error setEnabled(const ParamHandle& param, bool enabled) { return changeControl(param.id, {std::nullopt, std::nullopt, enabled}); }
	/*! Both flags in one change. */
	Error setFlags(const ParamHandle& param, bool secret, bool enabled) { return changeControl(param.id, {std::nullopt, secret, enabled}); }
	Error label(const ParamHandle& param, std::string& out) const;
	Error flags(const ParamHandle& param, bool& secret, bool& enabled) const;
	Error setOptions(const ParamHandle& param, const std::vector<ChoiceEntry>& options);
	template <typename T>
	Error setRange(const ParamOf<T>& param, const std::type_identity_t<T>& low, const std::type_identity_t<T>& high) { return writeRange(param.id, false, detail::valueNumbers(detail::paramValue(low)), detail::valueNumbers(detail::paramValue(high))); }
	template <typename T>
	Error setDisplayRange(const ParamOf<T>& param, const std::type_identity_t<T>& low, const std::type_identity_t<T>& high) { return writeRange(param.id, true, detail::valueNumbers(detail::paramValue(low)), detail::valueNumbers(detail::paramValue(high))); }
	Error writeRange(ParameterId id, bool display, std::vector<double> low, std::vector<double> high);

	/*! The writes of one change are one undo step in Adobe's hosts, so the scope does nothing. */
	class Edit {
	public:
		Edit(ParamSet& set, std::string_view name) { (void)set; (void)name; }
		~Edit() {}
		Edit(const Edit&) = delete;
		Edit& operator=(const Edit&) = delete;
	};

	/*! Adds an observer. It outlives the set. Call it in `created`. */
	void addObserver(ParamObserver& observer) { observers_.push_back(&observer); }
	/*! Puts every value at a time, and the samples of every curve, into a snapshot. */
	void readInto(RenderSnapshotBuilder& builder, Time time) const;

private:
	friend class InstanceActions;
	Error known(ParameterId id, const LoweredParam*& out) const;
	Error fetch(const LoweredParam& param, std::optional<Time> time, Value& out) const;
	Error store(const LoweredParam& param, const Value& value);
	Error writableNow(const LoweredParam& param) const;
	/*! Whether a write at a time writes a keyframe: the parameter has some, and the time is not the host's. */
	Result<bool> isKeyAt(const LoweredParam& param, std::optional<Time> time) const;
	/*! Removes the keyframe at a time and writes others. Without either, every keyframe goes. */
	Error editKeys(const LoweredParam& param, std::optional<Time> removed, const std::vector<std::pair<Time, Value>>& written);
	Error removeKeys(const ParamHandle& param, std::optional<Time> time);
	Error changeControl(ParameterId id, ParamControlChange change);
	ParamControlChange controlOf(const LoweredParam& param) const;
	/*! The points of each curve at a time. */
	Error curves(const ParametricParam& param, std::optional<Time> time, std::vector<std::vector<Point2D>>& out) const;
	template <typename Change>
	Error editCurve(const ParametricParam& param, int curve, std::optional<Time> time, const Change& change);
	/*! Gives the panel every label and flag that was changed. */
	void showControls() const;
	/*! Forgets the values the next `changedSince` compares with. */
	void noteValues();
	/*! The parameters whose value differs from the last one noted, and notes them. */
	std::vector<const ParamDeclaration*> changedSince();

	HostInstance& host_;
	const LoweredEffect& lowered_;
	std::vector<ParamObserver*> observers_;
	mutable std::mutex controlMutex_;
	std::map<ParameterId, ParamControlChange> controls_;
	/*! What the panel showed last. The main thread alone uses it. */
	std::map<ParameterId, Value> seen_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
