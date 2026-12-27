// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Panels.hpp
	@brief The panels of the mini host: they send an effect the events of After Effects and record what it
	       draws.

	Nothing appears on a screen. A panel reports a drawing outside the draw event, an object that is not
	released, a surface state that is not restored, and a value that is changed in the wrong event.
*/
#pragma once

#include "AfterEffects.hpp"

#include <memory>
#include <string>
#include <vector>

namespace minihost {

/*! A place in a panel, with y down. */
struct Place {
	double x{0};
	double y{0};
	bool operator==(const Place&) const = default;
};

/*! How a panel shows the layer. */
struct View {
	PF_WindowType window{PF_Window_COMP};
	double zoom{1};
	Place origin;            /*!< Where the composition's corner lies in the panel. */
	double layerScale{1};
	double layerAngle{0};    /*!< Degrees, clockwise. */
	Place layerPosition;     /*!< Where the layer's corner lies in the composition. */
};

/*! One thing an effect drew. */
struct Drawing {
	std::string op;  /*!< `stroke`, `fill`, `text`, or `image`. */
	std::vector<std::vector<Place>> runs;
	bool closed{false};
	DRAWBOT_ColorRGBA color{};
	float width{0};
	std::vector<float> dashes;
	std::u16string text;
	DRAWBOT_TextAlignment alignment{0};
	Place at;
	DRAWBOT_PixelLayout layout{0};
	int columns{0};
	int rows{0};
	std::vector<std::uint8_t> pixels;
	DRAWBOT_Rect32 clip{};  /*!< The clip at the time. */
};

/*! How an effect answered an event. */
struct Answer {
	PF_Err error{PF_Err_NONE};
	PF_EventOutFlags flags{0};
	bool drags{false};
	PF_CursorType cursor{PF_Cursor_NONE};
	bool redraws{false};
	bool handled() const { return has(flags, PF_EO_HANDLED_EVENT); }
};

struct PanelState;

/*! An open panel with one applied effect in it. */
class Panel {
public:
	explicit Panel(AppliedEffect& effect, View view = {});
	~Panel();
	Panel(const Panel&) = delete;
	Panel& operator=(const Panel&) = delete;

	/*! Draws the panel, or the row of a parameter in the Effect Controls panel. */
	std::vector<Drawing> draw(int row = 0, PF_EventInFlags flags = PF_EI_NONE);
	Answer click(Place at, int clicks = 1, PF_Modifiers modifiers = PF_Mod_NONE, int row = 0);
	/*! Reports the pointer after a click that asked for it. */
	Answer drag(Place at, bool last = false, PF_Modifiers modifiers = PF_Mod_NONE, PF_EventType type = PF_Event_DRAG);
	Answer hover(Place at, PF_Modifiers modifiers = PF_Mod_NONE, int row = 0);
	Answer key(PF_KeyCode code, PF_Modifiers modifiers = PF_Mod_NONE);
	/*! Sends an event without data of its own. */
	Answer send(PF_EventType type);
	/*! The place of a layer pixel in the panel. */
	Place fromLayer(Place layer) const;
	/*! The top left corner of a parameter's row. */
	Place row(int index) const;

	std::string message;
	bool noReference{false};     /*!< The host gives no drawing reference. */
	bool prefersBgra{true};
	float screenScale{1};

private:
	Answer send(PF_EventExtra& extra);
	PF_EventExtra event(PF_EventType type) const;
	void nameRow(PF_EventExtra& extra, int index) const;

	AppliedEffect& effect_;
	View view_;
	std::unique_ptr<PanelState> state_;
};

/*! The suites of After Effects for panels. */
const SuiteTable& panelSuites();

}  // namespace minihost
