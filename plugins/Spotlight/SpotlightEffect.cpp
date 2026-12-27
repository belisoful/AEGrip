// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  SpotlightEffect.cpp
	@brief A sample effect in FxGrip's model: it shades a layer outside a circle.

	A manifest describes the effect, and the metadata block of `Spotlight.slang` adds the parameters of the
	kernel. The menu sets other parameters through target presets, and a rule shows the color for one
	entry only. A second layer is a badge at the circle's center.
*/
#include <aegrip/adapters/fxgrip/KernelEffect.hpp>
#include <aegrip/ae/bridge/EntryPoint.hpp>

AEGRIP_DECLARE_KERNEL(Spotlight);

using namespace aegrip;

namespace {

fxgrip::EffectManifest spotlight()
{
	fxgrip::EffectManifest manifest;
	manifest.identity.pluginId = "org.belisoful.aegrip.spotlight";
	manifest.identity.matchName = "BELI AEGrip Spotlight";
	manifest.identity.uuid = "5F0E2F3E-3E55-4F0B-9D54-2C1F6C0B7A11";
	manifest.identity.name = "Spotlight";
	manifest.identity.grouping = "AEGrip Samples";
	manifest.identity.description = "Shades a layer outside a circle.";
	manifest.version = {0, 1, 0};
	manifest.about.mainText = "Spotlight 0.1.0";

	fxgrip::ParameterSpec look = fxgrip::ParameterSpec::menuParam(10, "look", "Look", {{"soft", "Soft"}, {"night", "Night"}, {"custom", "Custom"}}, 0);
	fxgrip::TargetPreset soft;
	soft.values = {{"shade", Value(0.5)}, {"shadeColor", Value(RGB{0, 0, 0})}};
	fxgrip::TargetPreset night;
	night.values = {{"shade", Value(0.9)}, {"shadeColor", Value(RGB{0, 0, 0.125})}};
	look.withTargetPreset("soft", soft).withTargetPreset("night", night);
	manifest.parameters = {look};
	return manifest;
}

class Plugin final : public fxgrip::ManifestEffect {
public:
	Plugin() : ManifestEffect(std::make_unique<fxgrip::KernelEffectFactoryFor<fxgrip::KernelEffect>>(spotlight(), std::vector{AEGRIP_KERNEL(Spotlight)})) {}
};

}  // namespace

AEGRIP_EFFECT(Plugin)
