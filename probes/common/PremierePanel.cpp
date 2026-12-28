// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "PremierePanel.hpp"

#include "ProbeModule.hpp"

namespace probe {

bool giveControl(PF_ParamDef& def) noexcept
{
	if (def.param_type != PF_Param_ARBITRARY_DATA && def.param_type != PF_Param_COLOR) {
		return false;
	}
	def.ui_flags &= ~PF_PUI_NO_ECW_UI;
	def.ui_flags |= PF_PUI_CONTROL;
	def.ui_width = 160;
	def.ui_height = 40;
	return true;
}

void registerPremierePanel(const PF_InData& in) noexcept
{
	PF_CustomUIInfo info{};
	info.events = PF_CustomEFlag_EFFECT | PF_CustomEFlag_COMP | PF_CustomEFlag_LAYER;
	const PF_Err code = in.inter.register_ui(in.effect_ref, &info);
	write("register_ui", Fields().add("events", info.events).add("error", code));
}

void drawPremierePanel(const PF_InData& in, PF_EventExtra& extra) noexcept
{
	if (extra.e_type != PF_Event_DRAW || extra.contextH == nullptr) {
		return;
	}
	const auto* panel = static_cast<const PF_EffectCustomUISuite1*>(acquireSuite(in.pica_basicP, kPFEffectCustomUISuite, 1));
	const auto* drawbot = static_cast<const DRAWBOT_DrawbotSuite1*>(acquireSuite(in.pica_basicP, kDRAWBOT_DrawSuite, kDRAWBOT_DrawSuite_Version1));
	const auto* surfaces = static_cast<const DRAWBOT_SurfaceSuite2*>(acquireSuite(in.pica_basicP, kDRAWBOT_SurfaceSuite, kDRAWBOT_SurfaceSuite_Version2));
	Fields facts;
	facts.add("panel_suite", panel != nullptr).add("draw_suite", drawbot != nullptr).add("surface_suite", surfaces != nullptr);
	DRAWBOT_DrawRef reference = nullptr;
	DRAWBOT_SurfaceRef surface = nullptr;
	if (panel != nullptr && drawbot != nullptr && surfaces != nullptr) {
		facts.add("reference_error", panel->PF_GetDrawingReference(extra.contextH, &reference));
		if (reference != nullptr) {
			facts.add("surface_error", static_cast<int>(drawbot->GetSurface(reference, &surface)));
		}
	}
	if (surface != nullptr) {
		const bool inRow = (*extra.contextH)->w_type == PF_Window_EFFECT;
		const float left = inRow ? static_cast<float>(extra.effect_win.current_frame.left) : 20;
		const float top = inRow ? static_cast<float>(extra.effect_win.current_frame.top) : 20;
		static constexpr DRAWBOT_ColorRGBA kColors[]{{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}, {1, 1, 1, 1}};
		int code = 0;
		for (int i = 0; i < 4 && code == 0; ++i) {
			const DRAWBOT_RectF32 square{left + static_cast<float>(i) * 30, top, 28, 28};
			code = static_cast<int>(surfaces->PaintRect(surface, &kColors[i], &square));
		}
		facts.add("paint_error", code);
		extra.evt_out_flags |= PF_EO_HANDLED_EVENT;
	}
	write("premiere_draw", facts);
	if (panel != nullptr) {
		releaseSuite(in.pica_basicP, kPFEffectCustomUISuite, 1);
	}
	if (drawbot != nullptr) {
		releaseSuite(in.pica_basicP, kDRAWBOT_DrawSuite, kDRAWBOT_DrawSuite_Version1);
	}
	if (surfaces != nullptr) {
		releaseSuite(in.pica_basicP, kDRAWBOT_SurfaceSuite, kDRAWBOT_SurfaceSuite_Version2);
	}
}

}  // namespace probe
