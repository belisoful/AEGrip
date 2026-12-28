// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "InputFrames.hpp"

#include "Params.hpp"

#include <aegrip/ae/effect/RenderFrame.hpp>

#include <algorithm>
#include <cmath>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

/*! What a frame borrows from the host. It goes back on every way out. */
struct Borrowed {
	const AEGP_EffectSuite4& effects;
	const AEGP_LayerRenderOptionsSuite2& options;
	const AEGP_RenderSuite5& renders;
	AEGP_EffectRefH effect{nullptr};
	AEGP_LayerRenderOptionsH request{nullptr};
	AEGP_FrameReceiptH receipt{nullptr};
	~Borrowed()
	{
		if (receipt != nullptr) {
			renders.AEGP_CheckinFrame(receipt);
		}
		if (request != nullptr) {
			options.AEGP_Dispose(request);
		}
		if (effect != nullptr) {
			effects.AEGP_DisposeEffect(effect);
		}
	}
};

class HostProgress final : public ProgressDialog {
public:
	HostProgress(SPBasicSuite* basic, const std::string& title) : app_(basic)
	{
		if (!app_) {
			return;
		}
		if (app_->PF_CreateNewAppProgressDialog(toUtf16(title).data(), nullptr, FALSE, &dialog_) != PF_Err_NONE) {
			dialog_ = nullptr;
		}
	}
	~HostProgress() override
	{
		if (dialog_ != nullptr) {
			app_->PF_DisposeAppProgressDialog(dialog_);
		}
	}
	bool update(double fraction) override
	{
		constexpr A_long kSteps = 1000;
		const auto done = static_cast<A_long>(std::lround(std::clamp(fraction, 0.0, 1.0) * kSteps));
		return dialog_ == nullptr || app_->PF_AppProgressDialogUpdate(dialog_, done, kSteps) != PF_Interrupt_CANCEL;
	}

private:
	Suite<PFAppSuite6> app_;
	PF_AppProgressDialogP dialog_{nullptr};
};

}  // namespace

Error readInputFrame(const PF_InData& in, AEGP_PluginID plugin, HostTime time, const InputUse& use)
{
	const Suite<AEGP_PFInterfaceSuite1> references(in);
	const Suite<AEGP_EffectSuite4> effects(in);
	const Suite<AEGP_LayerRenderOptionsSuite2> options(in);
	const Suite<AEGP_RenderSuite5> renders(in);
	const Suite<AEGP_WorldSuite3> worlds(in);
	Borrowed held{effects.required(), options.required(), renders.required()};
	require(references.required().AEGP_GetNewEffectForEffect(plugin, in.effect_ref, &held.effect), "AEGP_GetNewEffectForEffect");
	require(held.options.AEGP_NewFromUpstreamOfEffect(plugin, held.effect, &held.request), "AEGP_NewFromUpstreamOfEffect");
	const TimeArguments at = timeArguments(in, time);
	require(held.options.AEGP_SetTime(held.request, A_Time{at.time, at.scale}), "AEGP_SetTime");
	require(held.options.AEGP_SetWorldType(held.request, AEGP_WorldType_32), "AEGP_SetWorldType");
	// The panel's resolution must not reach an analysis (Q-AE-014).
	require(held.options.AEGP_SetDownsampleFactor(held.request, 1, 1), "AEGP_SetDownsampleFactor");
	require(held.options.AEGP_SetMatteMode(held.request, AEGP_MatteMode_STRAIGHT), "AEGP_SetMatteMode");
	require(held.renders.AEGP_RenderAndCheckoutLayerFrame(held.request, nullptr, nullptr, &held.receipt), "AEGP_RenderAndCheckoutLayerFrame");
	AEGP_WorldH handle = nullptr;
	require(held.renders.AEGP_GetReceiptWorld(held.receipt, &handle), "AEGP_GetReceiptWorld");
	PF_EffectWorld world{};
	require(worlds.required().AEGP_FillOutPFEffectWorld(handle, &world), "AEGP_FillOutPFEffectWorld");
	HostPixels pixels;
	pixels.format = PixelFormat::Argb32f;
	pixels.bounds = {world.origin_x, world.origin_y, world.origin_x + world.width, world.origin_y + world.height};
	pixels.data = world.data;
	pixels.rowBytes = world.rowbytes;
	if (pixels.data == nullptr || pixels.bounds.empty()) {
		return Error::make(ErrorCode::HostCall, "The application gave no picture of the layer.").with("time", std::to_string(time.seconds()));
	}
	const PF_RationalScale& aspect = in.pixel_aspect_ratio;
	ImageView view = cpuView(pixels, in.height, aspect.num > 0 && aspect.den > 0 ? static_cast<double>(aspect.num) / static_cast<double>(aspect.den) : 1.0);
	view.desc.regionOfDefinition = {0, 0, in.width, in.height};
	return use(view);
}

std::unique_ptr<ProgressDialog> newProgressDialog(const PF_InData& in, const std::string& title)
{
	return std::make_unique<HostProgress>(in.pica_basicP, title);
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
