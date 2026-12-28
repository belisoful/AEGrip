// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Registration.hpp
	@brief Makes an effect in OfxGrip's model the plug-in's effect.

	Introduced in AEGrip 0.1.0.

	@code
	class Plugin final : public aegrip::ofxgrip::ImageEffectPlugin {
	public:
		Plugin() : ImageEffectPlugin({.identifier = "com.example.Gain", .major = 1, .minor = 2}, aegrip::ofxgrip::makerOf<Gain>()) {}
	};
	AEGRIP_EFFECT(Plugin)
	@endcode

	@discussion A subclass can override `setup` to add what the native layer offers, such as `About`,
	`Licensing`, or `Localization`. It calls the base first.

	The effect becomes one filter. The adapter takes the first context the effect has of Filter, General,
	Generator, and Transition:
	- Filter → `Source` is the layer the effect is on. Each other clip is a layer the user picks.
	- General → the first clip is the layer the effect is on.
	- Generator → the output covers the layer, and its pixels are not read.
	- Transition → `SourceFrom` is the layer the effect is on, `SourceTo` a layer the user picks, and
	  `Transition` a slider the user animates.

	An effect of the Retimer or the Paint context alone has no form in Adobe's hosts.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>
#include <aegrip/ae/effect/Effect.hpp>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using EffectMaker = std::function<std::unique_ptr<ImageEffect>()>;

template <typename T>
EffectMaker makerOf()
{
	return [] { return std::make_unique<T>(); };
}

/*! Who an effect is. */
struct EffectRegistration {
	std::string identifier;  /*!< Reverse-DNS, for example `com.example.Gain`. */
	/*! The name a project saves, up to 31 bytes of ASCII. Empty takes the identifier. It never changes
	    after a release. */
	std::string matchName{};
	unsigned major{1};       /*!< Up to 127. */
	unsigned minor{0};       /*!< Up to 15. */
	unsigned bugfix{0};      /*!< Up to 15. */
	/*! Disk IDs for names, where two names give the same one (`ParameterIds`). A part of a parameter has
	    a name of its own: `tint.a` for an alpha, `size.y` for a second number, `Shape.end` for the end of
	    a group, and `clip.Mask` for a clip. */
	std::map<std::string, ParameterId> parameterIds{};
	/*! Makes the objects that only describe the effect. Without it they are of the effect's class. */
	EffectMaker describer{};
	/*! Runs before the effect is described. A thrown `AEGripException` fails the load. */
	std::function<void(const HostProfile& host, LogService& log)> onLoad{};
	/*! Runs before the plug-in is unloaded. */
	std::function<void()> onUnload{};
};

/*! The native effect that runs an `ImageEffect`. */
class ImageEffectPlugin : public aegrip::Effect {
public:
	ImageEffectPlugin(EffectRegistration registration, EffectMaker make);
	~ImageEffectPlugin() override;

	void setup(aegrip::EffectDescriptor& descriptor) override;
	void declareParams(ParamDeclarations& params) override;
	void teardown() override;
	Error sequenceCreated(Instance& instance) const override;
	Error sequenceRestored(Instance& instance) const override;
	void sequenceDestroyed(const Instance& instance) const override;
	void sequenceRenamed(const std::string& from, const Instance& instance) const override;
	Error paramChanged(ParamChange& change) const override;
	Error updateParamsUI(ParamAppearance& params, const Instance& instance) const override;
	std::unique_ptr<EffectControl> createOverlay(UiParameters& params) const override;
	std::unique_ptr<EffectControl> createControl(ParameterId parameter, UiParameters& params) const override;
	Error preRender(PreRender& pre) const override;
	Error render(const aegrip::RenderFrame& frame) const override;

	/*! What the description says that Adobe's hosts cannot do. The log gets it too. Filled by `setup`. */
	const std::vector<std::string>& omissions() const;

private:
	struct Core;
	std::unique_ptr<Core> core_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
