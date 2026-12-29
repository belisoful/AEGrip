// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Composition.hpp"

#include "Params.hpp"

#include <aegrip/ae/host/SystemServices.hpp>

#include <atomic>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

CompositionMatrix fromHost(const A_Matrix4& matrix) noexcept
{
	CompositionMatrix out{};
	for (std::size_t row = 0; row < out.size(); ++row) {
		for (std::size_t column = 0; column < out[row].size(); ++column) {
			out[row][column] = matrix.mat[row][column];
		}
	}
	return out;
}

A_Time compositionTime(const AEGP_PFInterfaceSuite1& effects, const PF_InData& in, HostTime time)
{
	const TimeArguments at = timeArguments(in, time);
	A_Time out{0, 1};
	require(effects.AEGP_ConvertEffectToCompTime(in.effect_ref, at.time, at.scale, &out), "AEGP_ConvertEffectToCompTime");
	return out;
}

/*! The kind, or nothing for a light without a counterpart, such as an environment. */
std::optional<CompositionLightKind> kindOf(AEGP_LightType type) noexcept
{
	switch (type) {
	case AEGP_LightType_PARALLEL:
		return CompositionLightKind::Parallel;
	case AEGP_LightType_SPOT:
		return CompositionLightKind::Spot;
	case AEGP_LightType_POINT:
		return CompositionLightKind::Point;
	case AEGP_LightType_AMBIENT:
		return CompositionLightKind::Ambient;
	default:
		return std::nullopt;
	}
}

/*! The layer an effect is on, and the composition that has it. */
struct Place {
	AEGP_LayerH layer{nullptr};
	AEGP_CompH composition{nullptr};
};

Place placeOf(const PF_InData& in, const AEGP_PFInterfaceSuite1& effects)
{
	const Suite<AEGP_LayerSuite8> layers(in);
	Place place;
	require(effects.AEGP_GetEffectLayer(in.effect_ref, &place.layer), "AEGP_GetEffectLayer");
	require(layers.required().AEGP_GetLayerParentComp(place.layer, &place.composition), "AEGP_GetLayerParentComp");
	return place;
}

/*! An applied effect that the host lends. */
class EffectReference {
public:
	explicit EffectReference(const AEGP_EffectSuite4& suite) : suite_(suite) {}
	~EffectReference()
	{
		if (handle != nullptr) {
			suite_.AEGP_DisposeEffect(handle);
		}
	}
	EffectReference(const EffectReference&) = delete;
	EffectReference& operator=(const EffectReference&) = delete;
	/*! The same for every use of one plug-in in the session. */
	AEGP_InstalledEffectKey key() const
	{
		AEGP_InstalledEffectKey key = AEGP_InstalledEffectKey_NONE;
		require(suite_.AEGP_GetInstalledKeyFromLayerEffect(handle, &key), "AEGP_GetInstalledKeyFromLayerEffect");
		return key;
	}
	AEGP_EffectRefH handle{nullptr};

private:
	const AEGP_EffectSuite4& suite_;
};

class LightReader {
public:
	LightReader(const PF_InData& in, HostTime time)
	: in_(in), effects_(in), layers_(in), lights_(in), streams_(in), time_(compositionTime(effects_.required(), in, time))
	{
	}
	std::vector<CompositionLight> read() const
	{
		const AEGP_CompH composition = placeOf(in_, effects_.required()).composition;
		A_long count = 0;
		require(layers_.required().AEGP_GetCompNumLayers(composition, &count), "AEGP_GetCompNumLayers");
		std::vector<CompositionLight> out;
		for (A_long i = 0; i < count; ++i) {
			AEGP_LayerH layer = nullptr;
			require(layers_->AEGP_GetCompLayerByIndex(composition, i, &layer), "AEGP_GetCompLayerByIndex");
			if (std::optional<CompositionLight> light = lightOf(layer)) {
				out.push_back(*light);
			}
		}
		return out;
	}

private:
	std::optional<CompositionLight> lightOf(AEGP_LayerH layer) const
	{
		AEGP_ObjectType type = AEGP_ObjectType_NONE;
		require(layers_->AEGP_GetLayerObjectType(layer, &type), "AEGP_GetLayerObjectType");
		if (type != AEGP_ObjectType_LIGHT) {
			return std::nullopt;
		}
		A_Boolean isOn = FALSE;
		require(layers_->AEGP_IsVideoActive(layer, AEGP_LTimeMode_CompTime, &time_, &isOn), "AEGP_IsVideoActive");
		AEGP_LightType found = static_cast<AEGP_LightType>(AEGP_LightType_NONE);
		require(lights_.required().AEGP_GetLightType(layer, &found), "AEGP_GetLightType");
		const std::optional<CompositionLightKind> kind = kindOf(found);
		if (isOn == FALSE || !kind) {
			return std::nullopt;
		}
		CompositionLight light;
		light.kind = *kind;
		const AEGP_ColorVal color = value(layer, AEGP_LayerStream_COLOR).color;
		light.color = {color.redF, color.greenF, color.blueF};
		light.intensity = value(layer, AEGP_LayerStream_INTENSITY).one_d / 100;
		if (light.kind == CompositionLightKind::Spot) {
			light.coneAngle = value(layer, AEGP_LayerStream_CONE_ANGLE).one_d;
			light.coneFeather = value(layer, AEGP_LayerStream_CONE_FEATHER).one_d / 100;
		}
		if (light.kind != CompositionLightKind::Ambient) {
			A_Matrix4 matrix{};
			require(layers_->AEGP_GetLayerToWorldXform(layer, &time_, &matrix), "AEGP_GetLayerToWorldXform");
			light.toWorld = fromHost(matrix);
		}
		return light;
	}
	AEGP_StreamVal2 value(AEGP_LayerH layer, AEGP_LayerStream stream) const
	{
		AEGP_StreamVal2 out{};
		require(streams_.required().AEGP_GetLayerStreamValue(layer, stream, AEGP_LTimeMode_CompTime, &time_, FALSE, &out, nullptr), "AEGP_GetLayerStreamValue");
		return out;
	}

	const PF_InData& in_;
	Suite<AEGP_PFInterfaceSuite1> effects_;
	Suite<AEGP_LayerSuite8> layers_;
	Suite<AEGP_LightSuite2> lights_;
	Suite<AEGP_StreamSuite5> streams_;
	A_Time time_;
};

}  // namespace

std::optional<CompositionCamera> readCamera(const PF_InData& in, HostTime time)
{
	const Suite<AEGP_PFInterfaceSuite1> effects(in);
	const A_Time at = compositionTime(effects.required(), in, time);
	AEGP_LayerH layer = nullptr;
	require(effects->AEGP_GetEffectCamera(in.effect_ref, &at, &layer), "AEGP_GetEffectCamera");
	if (layer == nullptr) {
		return std::nullopt;
	}
	A_Matrix4 matrix{};
	A_FpLong distance = 0;
	A_short width = 0;
	A_short height = 0;
	require(effects->AEGP_GetEffectCameraMatrix(in.effect_ref, &at, &matrix, &distance, &width, &height), "AEGP_GetEffectCameraMatrix");
	return CompositionCamera{fromHost(matrix), distance, static_cast<double>(width), static_cast<double>(height)};
}

std::vector<CompositionLight> readLights(const PF_InData& in, HostTime time)
{
	return LightReader(in, time).read();
}

std::optional<RGB> readBackground(const PF_InData& in)
{
	try {
		const Suite<AEGP_PFInterfaceSuite1> effects(in);
		const Suite<AEGP_CompSuite10> compositions(in);
		AEGP_ColorVal color{};
		require(compositions.required().AEGP_GetCompBGColor(placeOf(in, effects.required()).composition, &color), "AEGP_GetCompBGColor");
		return RGB{color.redF, color.greenF, color.blueF};
	} catch (const AEGripException& failure) {
		// A render thread asks, and Adobe's general suites can refuse one (Q-AE-009).
		static std::atomic<bool> isLogged{false};
		if (!isLogged.exchange(true)) {
			systemLog().warning("The composition's background color is unknown: " + failure.error().describe());
		}
		return std::nullopt;
	}
}

void moveTimeMarker(const PF_InData& in, HostTime time)
{
	const Suite<AEGP_PFInterfaceSuite1> effects(in);
	const Suite<AEGP_CompSuite10> compositions(in);
	const Suite<AEGP_ItemSuite8> items(in);
	const A_Time at = compositionTime(effects.required(), in, time);
	const Place own = placeOf(in, effects.required());
	AEGP_ItemH item = nullptr;
	require(compositions.required().AEGP_GetItemFromComp(own.composition, &item), "AEGP_GetItemFromComp");
	require(items.required().AEGP_SetItemCurrentTime(item, &at), "AEGP_SetItemCurrentTime");
}

std::vector<HostTime> startsOfEffect(const PF_InData& in, AEGP_PluginID plugin)
{
	const Suite<AEGP_PFInterfaceSuite1> effects(in);
	const Suite<AEGP_LayerSuite8> layers(in);
	const Suite<AEGP_EffectSuite4> applied(in);
	const Place own = placeOf(in, effects.required());
	EffectReference self(applied.required());
	require(effects->AEGP_GetNewEffectForEffect(plugin, in.effect_ref, &self.handle), "AEGP_GetNewEffectForEffect");
	const AEGP_InstalledEffectKey wanted = self.key();
	A_long count = 0;
	require(layers.required().AEGP_GetCompNumLayers(own.composition, &count), "AEGP_GetCompNumLayers");
	std::vector<HostTime> starts;
	for (A_long i = 0; i < count; ++i) {
		AEGP_LayerH layer = nullptr;
		require(layers->AEGP_GetCompLayerByIndex(own.composition, i, &layer), "AEGP_GetCompLayerByIndex");
		A_long effectCount = 0;
		require(applied->AEGP_GetLayerNumEffects(layer, &effectCount), "AEGP_GetLayerNumEffects");
		for (A_long e = 0; e < effectCount; ++e) {
			EffectReference each(applied.required());
			require(applied->AEGP_GetLayerEffectByIndex(plugin, layer, e, &each.handle), "AEGP_GetLayerEffectByIndex");
			if (each.key() != wanted) {
				continue;
			}
			A_Time start{0, 1};
			A_Time ownStart{0, 1};
			require(layers->AEGP_GetLayerInPoint(layer, AEGP_LTimeMode_CompTime, &start), "AEGP_GetLayerInPoint");
			require(layers->AEGP_ConvertCompToLayerTime(own.layer, &start, &ownStart), "AEGP_ConvertCompToLayerTime");
			starts.emplace_back(ownStart.value, ownStart.scale);
		}
	}
	return starts;
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
