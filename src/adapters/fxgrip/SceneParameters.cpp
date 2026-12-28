// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/fxgrip/SceneParameters.hpp>

#include <utility>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

namespace {

using Form = SceneParameter::Form;

ParameterSpec recordOf(ParameterId id, const SceneParameter& each)
{
	switch (each.form) {
	case Form::Group:
		return ParameterSpec::groupParam(id, each.key, each.label);
	case Form::Toggle:
		return ParameterSpec::boolParam(id, each.key, each.label, each.value != 0).withHost("premiere", {true, std::nullopt});
	case Form::Angle:
		return ParameterSpec::angleParam(id, each.key, each.label, each.value);
	case Form::Color:
		return ParameterSpec::rgbParam(id, each.key, each.label, {each.value, each.value, each.value});
	case Form::Menu: {
		std::vector<ChoiceOption> options;
		for (const auto& [key, label] : kSceneLightKinds) {
			options.push_back({std::string(key), std::string(label)});
		}
		return ParameterSpec::menuParam(id, each.key, each.label, std::move(options), 0);
	}
	default:
		return ParameterSpec::floatParam(id, each.key, each.label, each.value, each.minimum, each.maximum).withDisplayRange(each.shownMinimum, each.shownMaximum);
	}
}

}  // namespace

ParameterId addSceneParameters(EffectManifest& manifest, ParameterId firstId, unsigned lightCount)
{
	ParameterId id = firstId;
	std::vector<ParameterSpec>* place = &manifest.parameters;
	for (const SceneParameter& each : sceneParameters(lightCount)) {
		ParameterSpec record = recordOf(id++, each);
		record.withHint(each.hint).withVisibleWhen(each.visibleWhen);
		if (each.form == Form::Group) {
			manifest.parameters.push_back(std::move(record));
			place = &manifest.parameters.back().children;
		} else {
			place->push_back(std::move(record));
		}
	}
	manifest.properties["scene"] = Value(true);
	return id;
}

Error captureScene(ParameterService& parameters, Time time, double frameRate, SceneSnapshot& out)
{
	const SceneSource source{[&](const std::string& name) { return parameters.idForKey(name) != kParameterIdNone; }, [&](const std::string& name, Time at, Value& value) { return parameters.get(parameters.idForKey(name), at, value); }};
	return captureScene(source, time, frameRate, out);
}

std::optional<SceneSnapshot> sceneFrom(const RenderSnapshot& snapshot)
{
	const Bytes* bytes = snapshot.extra(kSceneSnapshotKey);
	SceneSnapshot scene;
	return bytes == nullptr || SceneSnapshot::decode(*bytes, scene) ? std::nullopt : std::optional(std::move(scene));
}

AEGRIP_FXGRIP_NAMESPACE_END
