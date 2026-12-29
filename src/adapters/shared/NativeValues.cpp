// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "NativeValues.hpp"

#include <aegrip/ae/host/SystemServices.hpp>
#include <aegrip/gpu/AlphaConversion.hpp>

#include <algorithm>
#include <cmath>
#include <utility>

AEGRIP_NAMESPACE_BEGIN

namespace adapters {

namespace {

std::optional<InstanceState> stateIn(const ParamValue& value)
{
	const auto* state = static_cast<const InstanceState*>(value.arbitrary.get());
	return state == nullptr ? InstanceState{} : *state;
}

class ChangeValues final : public NativeValues {
public:
	explicit ChangeValues(ParamChange& change) : change_(change) {}
	const HostProfile& profile() const override { return change_.profile(); }
	Moment moment() const override { return {change_.currentTime(), change_.frameRate(), change_.duration(), {change_.layerSize(), {1, 1}}, change_.pixelAspect()}; }
	ParamValue read(ParameterId id) override { return change_.read(id); }
	ParamValue readAt(ParameterId id, HostTime time) override { return change_.readAt(id, time); }
	Result<std::vector<HostTime>> keyTimes(ParameterId id) override { return change_.keyTimes(id); }
	bool writes() const override { return true; }
	Error write(ParameterId id, ParamValue value) override { return change_.write(id, std::move(value)); }
	Error editKeys(ParameterId id, ParamKeyEdit edit) override { return change_.editKeys(id, std::move(edit)); }
	void showMessage(std::string text) override { change_.showMessage(std::move(text)); }
	Error readInput(HostTime time, const InputUse& use) override { return change_.readInput(time, use); }
	std::unique_ptr<ProgressDialog> startProgress(const std::string& title) override { return change_.startProgress(title); }
	/*! An adapter returns its errors, so the failure of a host's function becomes one. */
	Error movePlayhead(HostTime time) override
	{
		try {
			return change_.movePlayhead(time);
		} catch (const AEGripException& failure) {
			return failure.error();
		}
	}
	Result<std::vector<HostTime>> effectStarts() override
	{
		try {
			return change_.effectStarts();
		} catch (const AEGripException& failure) {
			return failure.error();
		}
	}
	std::optional<InstanceState> state() override { return stateIn(change_.read(kParameterIdInstanceState)); }

private:
	ParamChange& change_;
};

class AppearanceValues final : public NativeValues {
public:
	explicit AppearanceValues(ParamAppearance& params) : params_(params) {}
	const HostProfile& profile() const override { return params_.profile(); }
	Moment moment() const override { return {params_.currentTime(), params_.frameRate(), params_.duration(), {params_.layerSize(), {1, 1}}, params_.pixelAspect()}; }
	ParamValue read(ParameterId id) override { return params_.read(id); }
	ParamValue readAt(ParameterId id, HostTime time) override { return params_.readAt(id, time); }
	Result<std::vector<HostTime>> keyTimes(ParameterId id) override { return params_.keyTimes(id); }
	bool changesAppearance() const override { return true; }
	Error hide(ParameterId id, bool hidden) override { return params_.hide(id, hidden); }
	Error enable(ParameterId id, bool enabled) override { return params_.enable(id, enabled); }
	Error rename(ParameterId id, const std::string& name) override { return params_.rename(id, name); }
	std::optional<InstanceState> state() override { return stateIn(params_.read(kParameterIdInstanceState)); }

private:
	ParamAppearance& params_;
};

class ControlValues final : public NativeValues {
public:
	explicit ControlValues(UiParameters& params) : params_(params) {}
	const HostProfile& profile() const override { return params_.profile(); }
	Moment moment() const override
	{
		const ParamReader reader = params_.reader();
		return {reader.currentTime(), reader.frameRate(), reader.duration(), {reader.layerSize(), {1, 1}}, reader.pixelAspect()};
	}
	ParamValue read(ParameterId id) override { return params_.reader().read(id); }
	ParamValue readAt(ParameterId id, HostTime time) override { return params_.reader().readAt(id, time); }
	Result<std::vector<HostTime>> keyTimes(ParameterId id) override { return params_.reader().keyTimes(id); }
	bool writes() const override { return params_.isWritable(); }
	Error write(ParameterId id, ParamValue value) override { return params_.writer().write(id, std::move(value)); }
	Error editKeys(ParameterId id, ParamKeyEdit edit) override { return params_.writer().editKeys(id, std::move(edit)); }
	void showMessage(std::string text) override { params_.writer().showMessage(std::move(text)); }
	std::optional<InstanceState> state() override { return stateIn(params_.reader().read(kParameterIdInstanceState)); }

private:
	UiParameters& params_;
};

class RenderValues final : public NativeValues {
public:
	explicit RenderValues(PreRender& pre) : pre_(pre) {}
	const HostProfile& profile() const override { return pre_.profile(); }
	Moment moment() const override
	{
		const auto& info = pre_.info();
		return {info.time, info.frameRate, info.duration, {{static_cast<double>(info.layerWidth), static_cast<double>(info.layerHeight)}, info.downsample}, info.pixelAspect};
	}
	ParamValue read(ParameterId id) override { return pre_.valueOf(id); }
	ParamValue readAt(ParameterId id, HostTime time) override { return pre_.valueAt(id, time); }
	std::optional<InstanceState> state() override { return stateIn(pre_.valueOf(kParameterIdInstanceState)); }

private:
	PreRender& pre_;
};

class OldProjectValues final : public NativeValues {
public:
	explicit OldProjectValues(MigrationValues& values) : values_(values) {}
	const HostProfile& profile() const override { return values_.profile(); }
	Moment moment() const override
	{
		Moment moment;
		moment.space = {values_.layerSize(), values_.downsample()};
		return moment;
	}
	ParamValue read(ParameterId id) override { return values_.read(id); }
	/*! A migration works on the value of one time and never sees another. */
	ParamValue readAt(ParameterId id, HostTime) override { return values_.read(id); }
	Result<std::vector<HostTime>> keyTimes(ParameterId) override { return std::vector<HostTime>{}; }
	bool writes() const override { return true; }
	Error write(ParameterId id, ParamValue value) override { return values_.write(id, std::move(value)); }

private:
	MigrationValues& values_;
};

}  // namespace

Result<std::vector<HostTime>> NativeValues::keyTimes(ParameterId)
{
	return Error::make(ErrorCode::WrongPhase, "The keyframes are not readable here");
}

Error NativeValues::editKeys(ParameterId, ParamKeyEdit)
{
	return Error::make(ErrorCode::WrongPhase, "Keyframes are not writable here");
}

Error NativeValues::write(ParameterId, ParamValue)
{
	return Error::make(ErrorCode::WrongPhase, "Parameters are not writable here");
}

Error NativeValues::hide(ParameterId, bool)
{
	return Error::make(ErrorCode::WrongPhase, "The panel is not open for changes here");
}

Error NativeValues::enable(ParameterId, bool)
{
	return Error::make(ErrorCode::WrongPhase, "The panel is not open for changes here");
}

Error NativeValues::rename(ParameterId, const std::string&)
{
	return Error::make(ErrorCode::WrongPhase, "The panel is not open for changes here");
}

void NativeValues::showMessage(std::string text)
{
	systemLog().info(text);
}

Error NativeValues::readInput(HostTime, const InputUse&)
{
	return Error::make(ErrorCode::WrongPhase, "The frames of a layer are readable while the host reports a user's change only");
}

std::unique_ptr<ProgressDialog> NativeValues::startProgress(const std::string&)
{
	return std::make_unique<ProgressDialog>();
}

Error NativeValues::movePlayhead(HostTime)
{
	return Error::make(ErrorCode::WrongPhase, "The time marker moves while the host reports a user's change only");
}

Result<std::vector<HostTime>> NativeValues::effectStarts()
{
	return Error::make(ErrorCode::WrongPhase, "The other effects are known while the host reports a user's change only");
}

std::unique_ptr<NativeValues> valuesOf(ParamChange& change)
{
	return std::make_unique<ChangeValues>(change);
}

std::unique_ptr<NativeValues> valuesOf(ParamAppearance& params)
{
	return std::make_unique<AppearanceValues>(params);
}

std::unique_ptr<NativeValues> valuesOf(UiParameters& params)
{
	return std::make_unique<ControlValues>(params);
}

std::unique_ptr<NativeValues> valuesOf(PreRender& pre)
{
	return std::make_unique<RenderValues>(pre);
}

std::unique_ptr<NativeValues> valuesOf(MigrationValues& values)
{
	return std::make_unique<OldProjectValues>(values);
}

AnalysisInput analysisInput(NativeValues& values)
{
	const Moment at = values.moment();
	AnalysisInput input;
	input.last = std::max<Time>(0, std::ceil(at.duration.frames(at.rate) - 1e-6) - 1);
	input.read = [&values, at](Time time, const InputUse& use) {
		return values.readInput(hostTime(time, at), [&](const ImageView& straight) {
			KernelImage source;
			source.connected = true;
			source.cpu = straight;
			KernelImage image;
			if (Error error = premultipliedImage(source, {}, image)) {
				return error;
			}
			image.cpu.desc.regionOfDefinition = straight.desc.regionOfDefinition;
			return use(image.cpu);
		});
	};
	input.progress = [&values](const std::string& title) { return values.startProgress(title); };
	return input;
}

HostTime hostTime(Time frames, const Moment& at)
{
	if (frames == at.now.frames(at.rate)) {
		return at.now;
	}
	const double whole = std::floor(frames);
	if (frames == whole) {
		return HostTime::ofFrame(static_cast<std::int64_t>(whole), at.rate).value_or(at.now);
	}
	// A time between two frames, in thousandths of a frame.
	const auto thousandths = static_cast<std::int64_t>(std::llround(frames * 1000));
	return HostTime::ofFrame(thousandths, Rational{at.rate.num * 1000, at.rate.den}).value_or(at.now);
}

}  // namespace adapters

AEGRIP_NAMESPACE_END
