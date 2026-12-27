// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
// Vignette: darkens the corners of its source with a Slang kernel, written in OfxGrip's model.
//
// The class is the one of the OpenFX example `Native/Vignette`. Only the names of the framework differ,
// in the includes, the namespace, the macros, and the registration at the end. The kernel's metadata declares the parameters,
// and one kernel source renders on the CPU and the GPU.
#include <aegrip/adapters/ofxgrip/KernelImageEffect.hpp>
#include <aegrip/adapters/ofxgrip/MaskMix.hpp>
#include <aegrip/adapters/ofxgrip/Registration.hpp>
#include <aegrip/ae/bridge/EntryPoint.hpp>

using namespace aegrip::ofxgrip;

AEGRIP_DECLARE_KERNEL(VignetteKernel);

namespace {

class Vignette final : public KernelImageEffect {
public:
	Vignette() : KernelImageEffect(programs()) {}

protected:
	void configure(EffectDescriptor& effect) override
	{
		effect.label = "Vignette";
		effect.grouping = "AEGrip Examples";
	}
	void declare(ContextDescriptor& context) override { context.add<MaskMix>(); }

private:
	static const KernelPrograms& programs()
	{
		static const KernelPrograms kernels({kernelRecordFor(AEGRIP_KERNEL(VignetteKernel))});
		return kernels;
	}
};

class Plugin final : public ImageEffectPlugin {
public:
	Plugin() : ImageEffectPlugin({.identifier = "org.belisoful.aegrip.vignette", .matchName = "BELI AEGrip Vignette", .major = 0, .minor = 1}, makerOf<Vignette>()) {}
};

}  // namespace

AEGRIP_EFFECT(Plugin)
