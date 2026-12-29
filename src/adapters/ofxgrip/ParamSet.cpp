// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/ParamSet.hpp>

#include "Call.hpp"
#include "Lowering.hpp"

#include <aegrip/core/Curve.hpp>

#include <algorithm>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

Error unsupported(const char* what)
{
	return Error::make(ErrorCode::Unsupported, std::string("Adobe's hosts do not let an effect change ") + what);
}

/*! The values of a curve at even steps from `low` to `high`, on the spline the curve's editor draws. One
    without points gives the positions back. */
std::vector<double> curveSteps(const std::vector<Point2D>& points, double low, double high, int count)
{
	const auto positionAt = [&](int i) { return count < 2 ? low : low + (high - low) * i / (count - 1); };
	std::vector<double> out(static_cast<std::size_t>(count));
	if (points.size() < 2) {
		for (int i = 0; i < count; ++i) {
			out[static_cast<std::size_t>(i)] = points.empty() ? positionAt(i) : points.front().y;
		}
		return out;
	}
	const double span = high > low ? high - low : 1;
	std::vector<CurvePoint> placed;
	for (const Point2D& point : points) {
		placed.push_back({static_cast<float>((point.x - low) / span), static_cast<float>(point.y)});
	}
	std::vector<float> values(out.size());
	buildCurveLut(placed, values);
	std::copy(values.begin(), values.end(), out.begin());
	return out;
}

Error noCurve(const ParametricParam& param, int curve)
{
	return Error::make(ErrorCode::BadIndex, "The parameter has no such curve").with("parameter", param.name).with("curve", std::to_string(curve));
}

}  // namespace

// ---- declarations -------------------------------------------------------------------------------------------

const ParamDeclaration* ParamSet::declaration(ParameterId id) const noexcept
{
	const LoweredParam* param = lowered_.find(id);
	return param == nullptr ? nullptr : param->declared;
}

const ParamDeclaration* ParamSet::declaration(std::string_view name) const noexcept
{
	const LoweredParam* param = lowered_.find(name);
	return param == nullptr ? nullptr : param->declared;
}

std::vector<const ParamDeclaration*> ParamSet::declarations() const
{
	std::vector<const ParamDeclaration*> out;
	for (const ParamDeclaration& declared : lowered_.declarations()) {
		out.push_back(&declared);
	}
	return out;
}

ParamHandle ParamSet::handle(std::string_view name) const
{
	const ParamDeclaration* declared = declaration(name);
	return declared == nullptr ? ParamHandle{} : ParamHandle{declared->name, declared->id};
}

bool ParamSet::exists(const ParamHandle& param) const noexcept
{
	return lowered_.find(param.id) != nullptr;
}

Error ParamSet::known(ParameterId id, const LoweredParam*& out) const
{
	out = lowered_.find(id);
	return out != nullptr ? Error::none() : Error::make(ErrorCode::NotFound, "The effect has no such parameter").with("parameter", std::to_string(id));
}

// ---- values --------------------------------------------------------------------------------------------------

Error ParamSet::fetch(const LoweredParam& param, std::optional<Time> time, Value& out) const
{
	const Call* call = Call::current();
	if (call != nullptr && call->snapshot != nullptr) {
		const Value* value = call->snapshot->value(param.id());
		if (value == nullptr || (time && *time != call->snapshot->info().time)) {
			return Error::make(ErrorCode::WrongPhase, "A render reads the snapshot, and the snapshot does not hold this value").with("parameter", param.declared->name);
		}
		out = *value;
		return Error::none();
	}
	if (call == nullptr || call->values == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The host gives no parameters here").with("parameter", param.declared->name);
	}
	NativeValues& native = *call->values;
	const Moment at = native.moment();
	const bool now = !time || *time == at.now.frames(at.rate);
	try {
		std::vector<ParamValue> values;
		for (const ParameterId id : param.ids) {
			values.push_back(now ? native.read(id) : native.readAt(id, adapters::hostTime(*time, at)));
		}
		out = lowered_.fromNative(param, values, Call::space(at));
	} catch (const AEGripException& failure) {
		return failure.error();
	}
	return Error::none();
}

Error ParamSet::read(ParameterId id, std::optional<Time> time, Value& out) const
{
	const LoweredParam* param = nullptr;
	if (Error error = known(id, param)) {
		return error;
	}
	if (!paramHasValue(param->declared->type)) {
		return Error::make(ErrorCode::Unsupported, "The parameter has no value").with("parameter", param->declared->name);
	}
	Error error = fetch(*param, time, out);
	if (error) {
		const Call* call = Call::current();
		out = lowered_.initialValue(*param->declared, call == nullptr ? Point2D{} : Call::layerSize(call->moment()));
	}
	for (ParamObserver* observer : observers_) {
		observer->afterRead(*param->declared, time, out);
	}
	return error;
}

Result<bool> ParamSet::isKeyAt(const LoweredParam& param, std::optional<Time> time) const
{
	if (!time || *time == host_.time().currentTime()) {
		return false;
	}
	for (const ParameterId id : param.ids) {
		const Result<std::vector<HostTime>> keys = Call::current()->values->keyTimes(id);
		if (!keys) {
			return keys.error();
		}
		if (!keys.value().empty()) {
			return true;
		}
	}
	return false;
}

Error ParamSet::writableNow(const LoweredParam& param) const
{
	if (!host_.canWrite()) {
		return Error::make(ErrorCode::WrongPhase, "A parameter takes a value only in a change of a parameter or an overlay gesture").with("parameter", param.declared->name);
	}
	return Error::none();
}

Error ParamSet::editKeys(const LoweredParam& param, std::optional<Time> removed, const std::vector<std::pair<Time, Value>>& written)
{
	NativeValues& native = *Call::current()->values;
	const Moment at = native.moment();
	std::vector<ParamKeyEdit> edits(param.ids.size());
	for (ParamKeyEdit& edit : edits) {
		if (removed) {
			edit.removed.push_back(adapters::hostTime(*removed, at));
		} else {
			edit.removesAll = written.empty();
		}
	}
	for (const auto& [time, value] : written) {
		Result<std::vector<ParamValue>> values = lowered_.toNative(param, value, Call::space(at));
		if (!values) {
			return values.error();
		}
		// A refusal of the second part would leave the first one changed.
		for (const ParamValue& part : values.value()) {
			if (const double* number = part.value.tryAs<double>(); number != nullptr && !std::isfinite(*number)) {
				return Error::make(ErrorCode::Value, "A keyframe takes a finite number").with("parameter", param.declared->name);
			}
		}
		for (std::size_t i = 0; i < values.value().size(); ++i) {
			edits[i].written.push_back({adapters::hostTime(time, at), std::move(values.value()[i])});
		}
	}
	try {
		for (std::size_t i = 0; i < edits.size(); ++i) {
			if (Error error = native.editKeys(param.ids[i], std::move(edits[i]))) {
				return error;
			}
		}
	} catch (const AEGripException& failure) {
		return failure.error();
	}
	return Error::none();
}

Error ParamSet::store(const LoweredParam& param, const Value& value)
{
	NativeValues& native = *Call::current()->values;
	Result<std::vector<ParamValue>> values = lowered_.toNative(param, value, Call::space(native.moment()));
	if (!values) {
		return values.error();
	}
	try {
		for (std::size_t i = 0; i < values.value().size(); ++i) {
			if (Error error = native.write(param.ids[i], std::move(values.value()[i]))) {
				return error;
			}
		}
	} catch (const AEGripException& failure) {
		return failure.error();
	}
	return Error::none();
}

Error ParamSet::write(ParameterId id, std::optional<Time> time, Value value)
{
	const LoweredParam* param = nullptr;
	if (Error error = known(id, param)) {
		return error;
	}
	if (Error error = writableNow(*param)) {
		return error;
	}
	for (ParamObserver* observer : observers_) {
		bool answered = false;
		if (Error error = observer->beforeWrite(*param->declared, time, value, answered)) {
			return error;
		}
		if (answered) {
			return Error::none();
		}
	}
	const Result<bool> isKey = isKeyAt(*param, time);
	if (!isKey) {
		return isKey.error();
	}
	if (Error error = isKey.value() ? editKeys(*param, std::nullopt, {{*time, value}}) : store(*param, value)) {
		return error;
	}
	for (ParamObserver* observer : observers_) {
		observer->afterWrite(*param->declared, time, value);
	}
	return Error::none();
}

// ---- keyframes -----------------------------------------------------------------------------------------------

Error ParamSet::keyTimes(const ParamHandle& handle, std::vector<Time>& out) const
{
	out.clear();
	const LoweredParam* param = nullptr;
	if (Error error = known(handle.id, param)) {
		return error;
	}
	const Call* call = Call::current();
	if (call == nullptr || call->values == nullptr) {
		return Error::make(ErrorCode::WrongPhase, "The host gives no parameters here").with("parameter", param->declared->name);
	}
	const Rational rate = call->values->moment().rate;
	for (const ParameterId id : param->ids) {
		const Result<std::vector<HostTime>> keys = call->values->keyTimes(id);
		if (!keys) {
			return keys.error();
		}
		for (const HostTime& key : keys.value()) {
			out.push_back(key.frames(rate));
		}
	}
	std::sort(out.begin(), out.end());
	out.erase(std::unique(out.begin(), out.end()), out.end());
	return Error::none();
}

Error ParamSet::keyCount(const ParamHandle& param, unsigned& out) const
{
	std::vector<Time> times;
	Error error = keyTimes(param, times);
	out = static_cast<unsigned>(times.size());
	return error;
}

Error ParamSet::deleteKey(const ParamHandle& handle, Time time)
{
	return removeKeys(handle, time);
}

Error ParamSet::deleteAllKeys(const ParamHandle& handle)
{
	return removeKeys(handle, std::nullopt);
}

Error ParamSet::removeKeys(const ParamHandle& handle, std::optional<Time> time)
{
	const LoweredParam* param = nullptr;
	if (Error error = known(handle.id, param)) {
		return error;
	}
	if (Error error = writableNow(*param)) {
		return error;
	}
	return editKeys(*param, time, {});
}

Error ParamSet::copy(const ParamHandle& to, const ParamHandle& from, Time offset)
{
	unsigned keys = 0;
	if (Error error = keyCount(from, keys)) {
		return error;
	}
	if (keys > 0 || offset != 0) {
		return unsupported("the keyframes of a parameter");
	}
	Value value;
	if (Error error = read(from.id, std::nullopt, value)) {
		return error;
	}
	return write(to.id, std::nullopt, std::move(value));
}

// ---- curves --------------------------------------------------------------------------------------------------

Error ParamSet::curves(const ParametricParam& handle, std::optional<Time> time, std::vector<std::vector<Point2D>>& out) const
{
	const LoweredParam* param = nullptr;
	if (Error error = known(handle.id, param)) {
		return error;
	}
	if (param->declared->type != ParamType::Parametric) {
		return Error::make(ErrorCode::Value, "The parameter holds no curves").with("parameter", handle.name);
	}
	out = LoweredEffect::initialCurves(*param->declared);
	Value text;
	if (Error error = fetch(*param, time, text)) {
		return error;
	}
	std::vector<std::vector<Point2D>> stored;
	if (!text.is<std::string>() || !parseCurveText(text.as<std::string>(), stored)) {
		return Error::make(ErrorCode::Format, "The stored curves do not read").with("parameter", handle.name);
	}
	// A project from before the parameter had this many curves keeps the ones it has.
	for (std::size_t i = 0; i < std::min(out.size(), stored.size()); ++i) {
		out[i] = std::move(stored[i]);
	}
	return Error::none();
}

Error ParamSet::curvePoints(const ParametricParam& param, int curve, Time time, std::vector<Point2D>& out) const
{
	std::vector<std::vector<Point2D>> all;
	Error error = curves(param, time, all);
	if (curve < 0 || static_cast<std::size_t>(curve) >= all.size()) {
		return error ? error : noCurve(param, curve);
	}
	out = std::move(all[static_cast<std::size_t>(curve)]);
	return error;
}

Error ParamSet::curveValue(const ParametricParam& param, int curve, Time time, double position, double& out) const
{
	std::vector<Point2D> points;
	Error error = curvePoints(param, curve, time, points);
	out = curveSteps(points, position, position, 1).front();
	return error;
}

template <typename Change>
Error ParamSet::editCurve(const ParametricParam& param, int curve, std::optional<Time> time, const Change& change)
{
	const LoweredParam* found = nullptr;
	if (Error error = known(param.id, found)) {
		return error;
	}
	if (Error error = writableNow(*found)) {
		return error;
	}
	const Result<bool> isKey = isKeyAt(*found, time);
	if (!isKey) {
		return isKey.error();
	}
	if (isKey.value()) {
		return unsupported("a keyframed curve at another time than the current one");
	}
	std::vector<std::vector<Point2D>> all;
	if (Error error = curves(param, std::nullopt, all)) {
		return error;
	}
	if (curve < 0 || static_cast<std::size_t>(curve) >= all.size()) {
		return noCurve(param, curve);
	}
	if (Error error = change(all[static_cast<std::size_t>(curve)])) {
		return error;
	}
	return store(*found, Value(curveText(all)));
}

Error ParamSet::addCurvePoint(const ParametricParam& param, int curve, Time time, Point2D point, bool)
{
	return editCurve(param, curve, time, [&](std::vector<Point2D>& points) {
		points.push_back(point);
		return Error::none();
	});
}

Error ParamSet::setCurvePoint(const ParametricParam& param, int curve, Time time, int index, Point2D point, bool)
{
	return editCurve(param, curve, time, [&](std::vector<Point2D>& points) {
		if (index < 0 || static_cast<std::size_t>(index) >= points.size()) {
			return Error::make(ErrorCode::BadIndex, "The curve has no such point").with("parameter", param.name);
		}
		points[static_cast<std::size_t>(index)] = point;
		return Error::none();
	});
}

Error ParamSet::deleteCurvePoint(const ParametricParam& param, int curve, int index)
{
	return editCurve(param, curve, std::nullopt, [&](std::vector<Point2D>& points) {
		if (index < 0 || static_cast<std::size_t>(index) >= points.size()) {
			return Error::make(ErrorCode::BadIndex, "The curve has no such point").with("parameter", param.name);
		}
		points.erase(points.begin() + index);
		return Error::none();
	});
}

Error ParamSet::deleteCurvePoints(const ParametricParam& param, int curve)
{
	return editCurve(param, curve, std::nullopt, [](std::vector<Point2D>& points) {
		points.clear();
		return Error::none();
	});
}

// ---- controls ------------------------------------------------------------------------------------------------

ParamControlChange ParamSet::controlOf(const LoweredParam& param) const
{
	const ParamDeclaration& d = *param.declared;
	ParamControlChange out{d.label.empty() ? d.name : d.label, d.secret, d.enabled};
	const std::lock_guard<std::mutex> lock(controlMutex_);
	if (const auto found = controls_.find(param.id()); found != controls_.end()) {
		out.label = found->second.label ? found->second.label : out.label;
		out.secret = found->second.secret ? found->second.secret : out.secret;
		out.enabled = found->second.enabled ? found->second.enabled : out.enabled;
	}
	return out;
}

Error ParamSet::changeControl(ParameterId id, ParamControlChange change)
{
	const LoweredParam* param = nullptr;
	if (Error error = known(id, param)) {
		return error;
	}
	for (ParamObserver* observer : observers_) {
		bool answered = false;
		if (Error error = observer->beforeControlChange(*param->declared, change, answered)) {
			return error;
		}
		if (answered) {
			return Error::none();
		}
	}
	{
		const std::lock_guard<std::mutex> lock(controlMutex_);
		ParamControlChange& held = controls_[id];
		held.label = change.label ? change.label : held.label;
		held.secret = change.secret ? change.secret : held.secret;
		held.enabled = change.enabled ? change.enabled : held.enabled;
	}
	for (ParamObserver* observer : observers_) {
		observer->afterControlChange(*param->declared, change);
	}
	return Error::none();
}

Error ParamSet::label(const ParamHandle& handle, std::string& out) const
{
	const LoweredParam* param = nullptr;
	if (Error error = known(handle.id, param)) {
		return error;
	}
	ParamControlChange read{controlOf(*param).label, std::nullopt, std::nullopt};
	for (ParamObserver* observer : observers_) {
		observer->afterControlRead(*param->declared, read);
	}
	out = read.label.value_or(std::string());
	return Error::none();
}

Error ParamSet::flags(const ParamHandle& handle, bool& secret, bool& enabled) const
{
	const LoweredParam* param = nullptr;
	if (Error error = known(handle.id, param)) {
		return error;
	}
	ParamControlChange read = controlOf(*param);
	read.label.reset();
	for (ParamObserver* observer : observers_) {
		observer->afterControlRead(*param->declared, read);
	}
	secret = read.secret.value_or(false);
	enabled = read.enabled.value_or(true);
	return Error::none();
}

Error ParamSet::setOptions(const ParamHandle&, const std::vector<ChoiceEntry>&)
{
	return unsupported("the entries of a menu");
}

Error ParamSet::writeRange(ParameterId, bool, std::vector<double>, std::vector<double>)
{
	return unsupported("the range of a number");
}

void ParamSet::showControls() const
{
	const Call* call = Call::current();
	if (call == nullptr || call->values == nullptr || !call->values->changesAppearance()) {
		return;
	}
	NativeValues& panel = *call->values;
	const auto note = [this](const Error& error) {
		if (error && error.code() != ErrorCode::Unsupported && error.code() != ErrorCode::MissingHostFeature) {
			host_.log().warning("The panel did not take a change: " + error.describe());
		}
	};
	std::map<ParameterId, ParamControlChange> changed;
	{
		const std::lock_guard<std::mutex> lock(controlMutex_);
		changed = controls_;
	}
	for (const LoweredParam& param : lowered_.params()) {
		const auto found = changed.find(param.id());
		const ParamControlChange change = found == changed.end() ? ParamControlChange{} : found->second;
		// The end of a topic follows its start.
		const std::size_t parts = param.type == aegrip::ParamType::TopicStart ? 1 : param.ids.size();
		for (std::size_t part = 0; part < parts; ++part) {
			// Every row is written, because the panel can still show what an earlier object of this effect set.
			note(panel.hide(param.ids[part], change.secret.value_or(param.declared->secret)));
			note(panel.enable(param.ids[part], change.enabled.value_or(param.declared->enabled)));
		}
		if (change.label && parts == 1) {
			note(panel.rename(param.ids[0], adapters::nativeName(*change.label)));
		}
	}
}

// ---- what the panel shows --------------------------------------------------------------------------------------

std::vector<const ParamDeclaration*> ParamSet::changedSince()
{
	std::vector<const ParamDeclaration*> out;
	for (const LoweredParam& param : lowered_.params()) {
		Value value;
		if ((!paramHasValue(param.declared->type) && param.declared->type != ParamType::Parametric) || fetch(param, std::nullopt, value)) {
			continue;
		}
		const auto seen = seen_.find(param.id());
		if (seen == seen_.end()) {
			seen_.emplace(param.id(), std::move(value));
		} else if (!(seen->second == value)) {
			seen->second = std::move(value);
			out.push_back(param.declared);
		}
	}
	return out;
}

void ParamSet::noteValues()
{
	static_cast<void>(changedSince());
}

void ParamSet::readInto(RenderSnapshotBuilder& builder, Time time) const
{
	for (const LoweredParam& param : lowered_.params()) {
		const ParamDeclaration& d = *param.declared;
		if (paramHasValue(d.type)) {
			Value value;
			if (Error error = read(d.id, time, value)) {
				host_.log().warning("A parameter read failed, and the render uses its default: " + error.describe());
			}
			builder.set(d.id, std::move(value));
			continue;
		}
		if (d.type != ParamType::Parametric) {
			continue;
		}
		std::vector<std::vector<Point2D>> points;
		if (Error error = curves({{d.name, d.id}}, time, points)) {
			host_.log().warning("A curve read failed, and the render uses its default: " + error.describe());
		}
		const int count = std::max(2, d.curveSamples);
		std::vector<std::vector<double>> samples;
		for (const std::vector<Point2D>& curve : points) {
			samples.push_back(curveSteps(curve, d.curveRange.x, d.curveRange.y, count));
		}
		builder.setExtra(curveSamplesKey(d.name), encodeCurveSamples(d.curveRange, samples));
	}
}

AEGRIP_OFXGRIP_NAMESPACE_END
