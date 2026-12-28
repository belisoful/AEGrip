// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Views.hpp
	@brief The parameters that show a web page, a video, or live images.

	Introduced in AEGrip 0.1.0. A row in Adobe's panel holds no platform view. These parameters are buttons
	that show their view in the effect's window.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/core/InstanceWindow.hpp>
#include <aegrip/core/LiveImage.hpp>
#include <aegrip/core/MediaView.hpp>
#include <aegrip/gpu/FrameExtras.hpp>

#include <map>
#include <memory>
#include <mutex>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! Whether a parameter shows a platform view. */
bool isView(ParameterType type) noexcept;

/*! What a web or a video parameter shows. The meta values `whitelist`, `autoplay`, and `loop` have FxGrip's
    names. The whitelist is one text with its patterns separated by white space or commas. */
MediaSource mediaSourceOf(const ParameterSpec& spec);
/*! The window's size: the meta values `width` and `height`, or a size for the type. */
WindowSize viewSizeOf(const ParameterSpec& spec);

/*! The live images of an applied effect. */
class LiveImages {
public:
	/*! The publisher of a parameter. The first use makes it. */
	std::shared_ptr<LiveImagePublisher> of(const ParameterSpec& spec);

private:
	std::mutex mutex_;
	std::map<ParameterId, std::shared_ptr<LiveImagePublisher>> publishers_;
};
/*! The look of a strip, from the meta values `labels`, `showInfo`, and `checkerboard`. */
LiveImageStyle liveImageStyleOf(const ParameterSpec& spec);

/*! Shows a parameter's view in a window. `images` is null for a parameter without live images. */
Error presentView(const ParameterSpec& spec, InstanceWindow& window, const std::shared_ptr<LiveImagePublisher>& images);

AEGRIP_FXGRIP_NAMESPACE_END
