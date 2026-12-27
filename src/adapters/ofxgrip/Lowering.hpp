// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Lowering.hpp
	@brief An effect's OpenFX description as a native declaration.

	Introduced in AEGrip 0.1.0. `Docs/Layering.md`, section 6, lists the form of each parameter type.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/EffectDescriptor.hpp>
#include <aegrip/adapters/ofxgrip/ParamDeclaration.hpp>
#include <aegrip/ae/effect/EffectDescriptor.hpp>
#include <aegrip/ae/effect/Parameters.hpp>

#include "../shared/NativeForm.hpp"

#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using adapters::PointSpace;

/*! One parameter and the native parameters that hold it. */
struct LoweredParam {
	const ParamDeclaration* declared{nullptr};
	aegrip::ParamType type{aegrip::ParamType::Arbitrary};
	/*! The first holds the value or the first number. The others hold more numbers, a color's alpha, or
	    the end of a topic. */
	std::vector<ParameterId> ids;
	/*! The native number is this many times the declared one. */
	double shown{1};

	ParameterId id() const noexcept { return declared->id; }
};

struct LoweredClip {
	const ClipDeclaration* declared{nullptr};
	/*! The layer parameter, or `kParameterIdRoot` for the layer the effect is on. */
	ParameterId layer{kParameterIdRoot};
};

/*! The curves of a parametric parameter as text, and back. The points are in the order they were added. */
std::string curveText(const std::vector<std::vector<Point2D>>& curves);
bool parseCurveText(std::string_view text, std::vector<std::vector<Point2D>>& curves);

class LoweredEffect {
public:
	/*! Blends the text of a custom parameter between two keyframes. */
	using Interpolate = std::function<std::string(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount)>;

	/*! Throws `InvalidManifest` for a declaration Adobe cannot hold. */
	LoweredEffect(EffectDescriptor effect, EffectKind context, std::deque<ParamDeclaration> params, std::deque<ClipDeclaration> clips, ParameterIds& ids);
	LoweredEffect(const LoweredEffect&) = delete;
	LoweredEffect& operator=(const LoweredEffect&) = delete;

	void describe(aegrip::EffectDescriptor& native, bool gpu) const;
	void declare(ParamDeclarations& native, const Interpolate& interpolate) const;

	const EffectDescriptor& effect() const noexcept { return effect_; }
	EffectKind context() const noexcept { return context_; }
	const std::deque<ParamDeclaration>& declarations() const noexcept { return declarations_; }
	const std::deque<ClipDeclaration>& clipDeclarations() const noexcept { return clipDeclarations_; }
	const std::deque<LoweredParam>& params() const noexcept { return params_; }
	const std::vector<LoweredClip>& clips() const noexcept { return clips_; }
	/*! What the description asks for and Adobe's hosts do not have. */
	const std::vector<std::string>& omissions() const noexcept { return omissions_; }

	/*! By the declared ID, by the name, and by the ID of any native part. */
	const LoweredParam* find(ParameterId id) const noexcept;
	const LoweredParam* find(std::string_view name) const noexcept;
	const LoweredParam* ownerOf(ParameterId native) const noexcept;
	/*! An empty name is the clip OpenFX takes by default: `Source`, or the first. */
	const LoweredClip* clip(std::string_view name) const noexcept;
	const LoweredClip* clipOf(ParameterId layer) const noexcept;

	/*! The declared value of the native ones, in the order of `ids`. */
	Value fromNative(const LoweredParam& param, const std::vector<ParamValue>& values, const PointSpace& space) const;
	Result<std::vector<ParamValue>> toNative(const LoweredParam& param, const Value& value, const PointSpace& space) const;
	/*! The value before the user sets one. A point is a fraction of the layer, whose full size is given. */
	Value initialValue(const ParamDeclaration& declared, Point2D layerSize) const;
	static std::vector<std::vector<Point2D>> initialCurves(const ParamDeclaration& declared);

private:
	void noteOmissions();
	LoweredParam lower(const ParamDeclaration& declared, ParameterIds& ids) const;
	void declareChildren(ParamDeclarations& native, const std::string& parent, const Interpolate& interpolate) const;
	void declareOne(ParamDeclarations& native, const LoweredParam& param, const Interpolate& interpolate) const;

	EffectDescriptor effect_;
	EffectKind context_;
	std::deque<ParamDeclaration> declarations_;
	std::deque<ClipDeclaration> clipDeclarations_;
	std::deque<LoweredParam> params_;
	std::vector<LoweredClip> clips_;
	std::vector<std::string> omissions_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
