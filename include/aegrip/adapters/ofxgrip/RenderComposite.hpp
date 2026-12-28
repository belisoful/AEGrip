// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderComposite.hpp
	@brief Composites a picture or a text over a render's output, on the CPU or on the GPU.

	Introduced in AEGrip 0.1.0. Call the functions after the commands that draw the frame. Positions are
	pixels of the output at the render's own scale, y up.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/RenderFrame.hpp>
#include <aegrip/core/Error.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/TextImage.hpp>

#include <string_view>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using aegrip::TextStyle;

/*! Composites a picture over the output with source-over, within the render window. The picture holds
    premultiplied color, its bounds place it, and `opacity` from 0 to 1 scales it. A picture outside the
    window draws nothing. */
Error compositeOver(RenderFrame& frame, const ImageView& picture, float opacity = 1.0f);

/*! Draws a text with the lower left corner of its image at (x, y). Fails where the system draws no text,
    and for an empty text. */
Error drawText(RenderFrame& frame, std::string_view utf8, const TextStyle& style, int x, int y);

AEGRIP_OFXGRIP_NAMESPACE_END
