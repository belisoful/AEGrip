// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Lowering.hpp
	@brief A manifest as Adobe's descriptor and parameters, and the values between the two.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include "../shared/NativeForm.hpp"

#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/ae/effect/EffectDescriptor.hpp>
#include <aegrip/ae/effect/Parameters.hpp>
#include <aegrip/ae/host/HostProfile.hpp>

#include <filesystem>
#include <functional>
#include <map>
#include <string>
#include <vector>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

using namespace adapters;

/*! The meta name that states the disk ID of a parameter's second half: the end of a group, the alpha of
    an RGBA color, or the family name of a font menu. */
inline constexpr std::string_view kMetaCompanionId = "adobe.companionId";
/*! The manifest property `adobe.layerId.<clip>` states the disk ID of the layer parameter of a clip that
    is neither the source nor an image parameter. */
inline constexpr std::string_view kPropertyLayerId = "adobe.layerId.";

/*! A manifest parameter with its place among Adobe's. */
struct LoweredParameter {
	ParameterSpec spec;
	ParamType type{ParamType::FloatSlider};
	ParameterId companion{kParameterIdNone};
	/*! The label can change after the declaration: a target preset or a host override names another. */
	bool renames{false};
};

/*! An input clip and the layer it reads. */
struct LoweredClip {
	ClipSpec spec;
	ParameterId layer{kParameterIdRoot};  /*!< The root for the layer the effect is on. */
};

/*! The value of a parameter as Adobe holds it, with its second half. */
struct NativeValue {
	ParamValue main;
	std::optional<ParamValue> companion;
};

/*! A manifest made ready for Adobe. Constant after `declare`. */
class LoweredManifest {
public:
	/*! Interpolates the text of a custom parameter. */
	using Interpolate = std::function<std::string(const ParameterSpec& spec, std::string_view left, std::string_view right, double amount)>;

	/*! Checks the manifest and places every parameter and clip. Throws on a manifest Adobe cannot take. */
	LoweredManifest(EffectManifest manifest, const std::filesystem::path& bundle, const std::filesystem::path& userSupport);

	const EffectManifest& manifest() const noexcept { return manifest_; }
	const std::vector<LoweredParameter>& parameters() const noexcept { return parameters_; }
	const std::vector<LoweredClip>& clips() const noexcept { return clips_; }
	/*! The parameters that Adobe has no form for, with the reason. */
	const std::vector<std::string>& omitted() const noexcept { return omitted_; }
	const LoweredParameter* find(ParameterId id) const noexcept;
	const LoweredParameter* find(std::string_view key) const noexcept;
	/*! The parameter that a native one belongs to, also for a second half. */
	const LoweredParameter* ownerOf(ParameterId native) const noexcept;

	/*! What Adobe stores for a type. Two parameters of one form can take each other's value. */
	static std::string storedForm(ParameterType type);

	void describe(EffectDescriptor& descriptor) const;
	void declare(ParamDeclarations& params, const Interpolate& interpolate) const;

	/*! A native value in the manifest's terms. */
	Value fromNative(const LoweredParameter& parameter, const NativeValue& value, const PointSpace& space) const;
	/*! The reverse. An error for a value of another kind. */
	Result<NativeValue> toNative(const LoweredParameter& parameter, const Value& value, const PointSpace& space) const;
	/*! The value a new effect starts with, in the manifest's terms. */
	Value initialValue(const ParameterSpec& spec, Point2D layerSize) const;

private:
	void place(ParameterSpec spec, const std::filesystem::path& bundle, const std::filesystem::path& userSupport);
	void placeClips();
	void declareOne(ParamDeclarations& params, const LoweredParameter& parameter, const Interpolate& interpolate) const;
	void declareChildren(ParamDeclarations& params, ParameterId parent, const Interpolate& interpolate) const;

	EffectManifest manifest_;
	std::vector<LoweredParameter> parameters_;
	std::map<ParameterId, std::size_t> places_;
	std::map<ParameterId, std::size_t> companions_;
	std::map<std::string, std::size_t, std::less<>> keys_;
	std::vector<LoweredClip> clips_;
	std::vector<std::string> omitted_;
};

/*! Whether a parameter only shows something, so the user cannot edit it. */
bool isDisplayOnly(ParameterType type) noexcept;
/*! Whether a manifest leaves a parameter out of a host. */
bool isExcludedBy(const ParameterSpec& spec, std::string_view host);
/*! The name a manifest gives a running host: `aftereffects` or `premiere`. */
std::string_view hostNameOf(const HostProfile& profile) noexcept;
/*! The label of a parameter in a host. */
std::string labelIn(const ParameterSpec& spec, std::string_view host);

AEGRIP_FXGRIP_NAMESPACE_END
