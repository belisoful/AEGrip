// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/SceneCapture.hpp>

#include "Call.hpp"
#include "InstanceActions.hpp"

#include <aegrip/adapters/ofxgrip/EffectDescriptor.hpp>

#include <algorithm>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

std::vector<VisibilityRule> lightRules(unsigned lightCount)
{
	std::vector<VisibilityRule> rules;
	for (unsigned n = 1; n <= lightCount; ++n) {
		const auto key = [n](std::string_view field) { return sceneParameterKey(field, n); };
		const std::string lit = key("kind") + " != 'Off'";
		const std::string placed = key("kind") + " in ('Directional', 'Point', 'Spot')";
		const std::string spot = key("kind") + " == 'Spot'";
		rules.insert(rules.end(), {{key("color"), lit, ""}, {key("intensity"), lit, ""}, {key("position"), placed, ""}, {key("target"), placed, ""}, {key("cone"), spot, ""}, {key("falloff"), spot, ""}});
	}
	return rules;
}

}  // namespace

std::optional<SceneSnapshot> sceneFrom(const RenderSnapshot& snapshot)
{
	const Bytes* bytes = snapshot.extra(SceneCapture::kSnapshotKey);
	SceneSnapshot scene;
	return bytes == nullptr || SceneSnapshot::decode(*bytes, scene) ? std::nullopt : std::optional(std::move(scene));
}

SceneCapture::SceneCapture(unsigned lightCount) : lightCount_(std::min(lightCount, kMaximumSceneLightParameters)), visibility_(lightRules(lightCount_)) {}

void SceneCapture::describe(ContextDescriptor& context)
{
	ParamSetDescriptor& params = context.params();
	params.addBoolean(std::string(kSceneCompositionKey)).label("Composition Camera and Lights").defaultValue(true);

	const auto camera = [](std::string_view field) { return sceneParameterKey(field); };
	const GroupParam cameraGroup = params.addGroup("camera").label("Camera");
	params.addDouble3D(camera("position")).label("Position").defaultValue(kSceneCameraPosition).parent(cameraGroup);
	params.addDouble3D(camera("target")).label("Target").defaultValue({0, 0, 0}).parent(cameraGroup);
	params.addDouble(camera("roll")).label("Roll").doubleType(DoubleType::Angle).defaultValue(0).parent(cameraGroup);
	params.addDouble(camera("focalLength")).label("Focal Length").hint("The focal length in millimeters on a 24 mm sensor height.").defaultValue(kSceneFocalLength).range(1, 2000).displayRange(10, 300).parent(cameraGroup);
	params.addDouble(camera("near")).label("Near Plane").defaultValue(0.01).range(0.0001, 1e6).displayRange(0.001, 10).parent(cameraGroup);
	params.addDouble(camera("far")).label("Far Plane").defaultValue(1000).range(0.001, 1e9).displayRange(10, 10000).parent(cameraGroup);

	for (unsigned n = 1; n <= lightCount_; ++n) {
		const auto key = [n](std::string_view field) { return sceneParameterKey(field, n); };
		const GroupParam group = params.addGroup("light" + std::to_string(n)).label("Light " + std::to_string(n));
		params.addChoice(key("kind")).label("Kind").option("Off").option("Ambient").option("Directional").option("Point").option("Spot").defaultIndex(0).parent(group);
		params.addRGB(key("color")).label("Color").defaultValue({1, 1, 1}).parent(group);
		params.addDouble(key("intensity")).label("Intensity").defaultValue(1).range(0, 1000).displayRange(0, 4).parent(group);
		params.addDouble3D(key("position")).label("Position").defaultValue({0, 0, 1}).parent(group);
		params.addDouble3D(key("target")).label("Target").defaultValue({0, 0, 0}).parent(group);
		params.addDouble(key("cone")).label("Cone Angle").defaultValue(45).range(0, 180).parent(group);
		params.addDouble(key("falloff")).label("Falloff Angle").defaultValue(0).range(0, 180).displayRange(0, 90).parent(group);
	}
}

void SceneCapture::buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	const RenderInfo& info = builder.info();
	const ParamAccess params = InstanceActions::paramAccess(effect);
	const SceneSource source{[&](const std::string& name) { return params.has(name); }, [&](const std::string& name, Time time, Value& out) { return params.read(name, time, out); }};
	SceneSnapshot scene;
	Value follows(false);
	Error error = captureScene(source, info.time, info.frameRate, scene);
	if (!error) {
		error = params.read(kSceneCompositionKey, info.time, follows);
	}
	if (error) {
		effect.host().log().warning("The scene parameters could not be read: " + error.describe());
		return;
	}
	const Call* call = Call::current();
	if (follows.toBool(false) && call != nullptr && call->useComposition) {
		call->useComposition(scene);
	}
	builder.setExtra(std::string(kSnapshotKey), scene.encode());
}

AEGRIP_OFXGRIP_NAMESPACE_END
