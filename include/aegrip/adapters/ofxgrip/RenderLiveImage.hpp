// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  RenderLiveImage.hpp
	@brief Publishes a render's frames to a live image feed, from the CPU or from the GPU.

	Introduced in AEGrip 0.1.0. An effect holds one publisher and calls it in its render:

		publisher_.publish(0, *frame.source());
		// ... render ...
		publisher_.publishOutput(1, frame);

	Nothing is copied while no window shows the feed. A host also renders thumbnails and reduced frames, and
	each replaces the last one. An effect that shows full frames alone looks at `renderScale` first.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/RenderFrame.hpp>
#include <aegrip/gpu/FrameExtras.hpp>

#include <cstddef>
#include <memory>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using aegrip::LiveImageFeed;

/*! The publisher. Any render thread may call it. The destructor waits for the copies under way. */
class LiveImagePublisher {
public:
	explicit LiveImagePublisher(std::shared_ptr<LiveImageFeed> feed) : publisher_(std::move(feed)) {}

	const std::shared_ptr<LiveImageFeed>& feed() const noexcept { return publisher_.feed(); }
	/*! Returns whether a copy was stored or started. */
	bool publish(std::size_t slot, const InputImage& input);
	/*! The output, once the effect has drawn it. A render of a part of the frame is not published, because
	    each part would replace the last one. */
	bool publishOutput(std::size_t slot, const RenderFrame& frame);

private:
	aegrip::LiveImagePublisher publisher_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
