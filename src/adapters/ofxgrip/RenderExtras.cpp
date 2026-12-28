// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/RenderComposite.hpp>
#include <aegrip/adapters/ofxgrip/RenderLiveImage.hpp>
#include <aegrip/adapters/ofxgrip/RenderStage.hpp>
#include <aegrip/gpu/FrameExtras.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

namespace {

FramePass passOf(RenderFrame& frame)
{
	return {frame.args.renderWindow, &frame.threading(), [&frame] { return frame.abortRequested(); }};
}

}  // namespace

Error compositeOver(RenderFrame& frame, const ImageView& picture, float opacity)
{
	return aegrip::compositeOver(stageOutput(frame), passOf(frame), picture, opacity);
}

Error drawText(RenderFrame& frame, std::string_view utf8, const TextStyle& style, int x, int y)
{
	return aegrip::drawText(stageOutput(frame), passOf(frame), utf8, style, x, y);
}

bool LiveImagePublisher::publish(std::size_t slot, const InputImage& input)
{
	return publisher_.publish(slot, stageImage(&input));
}

bool LiveImagePublisher::publishOutput(std::size_t slot, const RenderFrame& frame)
{
	const KernelImage output = stageOutput(frame);
	return frame.args.renderWindow == output.desc().regionOfDefinition && publisher_.publish(slot, output);
}

AEGRIP_OFXGRIP_NAMESPACE_END
