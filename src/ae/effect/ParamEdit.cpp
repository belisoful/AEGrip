// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/effect/ParamEdit.hpp>

#include <aegrip/ae/effect/EffectDescriptor.hpp>

AEGRIP_NAMESPACE_BEGIN

Error ParamHost::readInput(HostTime, const InputUse&)
{
	return Error::make(ErrorCode::Unsupported, "This application gives an effect no frames outside a render.");
}

std::unique_ptr<ProgressDialog> ParamHost::startProgress(const std::string&)
{
	return std::make_unique<ProgressDialog>();
}

namespace {

Error lacks(const ParamSpec& spec, const char* why)
{
	return Error::make(ErrorCode::MissingHostFeature, "The application does not support this change.", why).with("parameter", spec.name);
}

}  // namespace

const ParamSpec& ParamReader::spec(ParameterId id) const
{
	const ParamSpec* found = params_.find(id);
	if (found == nullptr) {
		throw AEGripException(Error::make(ErrorCode::InvalidParameter, "The effect failed.", "the parameter is not declared").with("id", std::to_string(id)));
	}
	return *found;
}

ParamValue ParamReader::read(ParameterId id) const
{
	const ParamSpec& wanted = spec(id);
	if (!wanted.isOfferedBy(host_.profile())) {
		return wanted.initialValue(host_.layerSize());
	}
	ParamValue out;
	if (Error error = host_.readCurrent(wanted, params_.indexOf(id), out)) {
		throw AEGripException(error.with("parameter", wanted.name));
	}
	return accepted(wanted, std::move(out));
}

ParamValue ParamReader::readAt(ParameterId id, HostTime time) const
{
	const ParamSpec& wanted = spec(id);
	if (!wanted.isOfferedBy(host_.profile())) {
		return wanted.initialValue(host_.layerSize());
	}
	ParamValue out;
	if (Error error = host_.readAt(wanted, params_.indexOf(id), time, out)) {
		throw AEGripException(error.with("parameter", wanted.name));
	}
	return accepted(wanted, std::move(out));
}

ParamValue ParamReader::accepted(const ParamSpec& wanted, ParamValue value) const
{
	if (wanted.type != ParamType::Arbitrary) {
		Result<Value> plain = wanted.acceptStored(value.value);
		if (!plain.ok()) {
			throw AEGripException(plain.error());
		}
		value.value = plain.value();
	} else if (value.arbitrary == nullptr) {
		value.arbitrary = wanted.arbitrary->make();
	}
	return value;
}

Result<std::vector<HostTime>> ParamReader::keyTimes(ParameterId id) const
{
	const ParamSpec& wanted = spec(id);
	if (!wanted.animates || !wanted.hasValue() || !wanted.isOfferedBy(host_.profile())) {
		return std::vector<HostTime>{};
	}
	return host_.keyTimes(wanted, params_.indexOf(id));
}

std::string ParamReader::entry(PopupParam popup) const
{
	return spec(popup.id).entry(value(popup))->key;
}

Error ParamWriter::write(ParameterId id, ParamValue value)
{
	const ParamSpec& wanted = spec(id);
	if (!host_.profile().supports(Capability::ParameterWrites)) {
		return lacks(wanted, "the host does not keep a value that an effect writes");
	}
	if (!wanted.isOfferedBy(host_.profile())) {
		return lacks(wanted, "the host does not offer this parameter type");
	}
	if (wanted.type != ParamType::Arbitrary) {
		Result<Value> accepted = wanted.accept(value.value);
		if (!accepted.ok()) {
			return accepted.error();
		}
		value.value = accepted.value();
	}
	return host_.write(wanted, params_.indexOf(id), value);
}

Error ParamWriter::setEntry(PopupParam popup, std::string_view key)
{
	const int index = spec(popup.id).entryIndex(key);
	if (index == 0) {
		return Error::make(ErrorCode::Value, "The value is not available.", "no popup entry has the key").with("key", std::string(key));
	}
	return write(popup.id, {Value(index), nullptr});
}

Error ParamAppearance::hide(ParameterId id, bool hidden)
{
	const ParamSpec& wanted = spec(id);
	// A placeholder stays hidden.
	return wanted.isOfferedBy(host_.profile()) ? host_.setHidden(wanted, params_.indexOf(id), hidden) : Error::none();
}

Error ParamAppearance::enable(ParameterId id, bool enabled)
{
	const ParamSpec& wanted = spec(id);
	if (!host_.profile().supports(Capability::ParameterEnabledState)) {
		return lacks(wanted, "the host shows no disabled state");
	}
	return host_.setEnabled(wanted, params_.indexOf(id), enabled);
}

Error ParamAppearance::rename(ParameterId id, const std::string& name)
{
	const ParamSpec& wanted = spec(id);
	if (Error error = checkName("the name", name)) {
		return error;
	}
	if (host_.profile().has(Quirk::IgnoresEnableAndLabel)) {
		return lacks(wanted, "the host ignores a new name");
	}
	return host_.setName(wanted, params_.indexOf(id), name);
}

AEGRIP_NAMESPACE_END
