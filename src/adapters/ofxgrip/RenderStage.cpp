// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/RenderStage.hpp>

#if defined(AEGRIP_HAS_METAL)
#include <aegrip/gpu/MetalBackend.hpp>
#endif

#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

KernelImage stageImage(const InputImage* input)
{
	KernelImage image;
	if (input != nullptr && input->connected) {
		image.connected = true;
		image.gpu = input->gpu;
		image.cpu = input->view;
	}
	return image;
}

KernelImage stageOutput(const RenderFrame& frame)
{
	KernelImage image;
	image.connected = true;
	image.gpu = frame.outputGpu;
	image.cpu = frame.output;
	return image;
}

Error runRenderStage(RenderFrame& frame, PixelStage stage)
{
	if (!stage.destination.connected) {
		stage.destination = stageOutput(frame);
		stage.window = frame.args.renderWindow;
	}
	if (!stage.image.connected) {
		stage.image = stage.destination;
	}
	stage.pixelScale = frame.args.renderScale;
	stage.rowsAscend = false;
	stage.threading = &frame.threading();
	stage.abort = [&frame] { return frame.abortRequested(); };
	return runPixelStage(stage);
}

Error runRenderStage(RenderFrame& frame, ResampleStage stage)
{
	if (!stage.destination.connected) {
		stage.destination = stageOutput(frame);
		stage.window = frame.args.renderWindow;
	}
	stage.rowsAscend = false;
	stage.threading = &frame.threading();
	stage.abort = [&frame] { return frame.abortRequested(); };
	return runResampleStage(stage);
}

Error clearOutput(RenderFrame& frame)
{
	// A blend with nothing, entirely.
	PixelStage stage;
	stage.operation = PixelOperation::Blend;
	stage.mix = 0;
	return runRenderStage(frame, std::move(stage));
}

bool renderStageRunsOn(GpuApi api) noexcept
{
	return pixelStageRunsOn(api) && resampleStageRunsOn(api);
}

Error makeStageImage(const KernelImage& like, KernelImage& out)
{
	out = KernelImage{};
	if (!like.isGpu()) {
		auto buffer = std::make_shared<ImageBuffer>(like.cpu.desc);
		out.connected = true;
		out.cpu = buffer->view();
		out.owner = std::move(buffer);
		return Error::none();
	}
	KernelBackend* backend = KernelEngine::shared().backend(like.gpu.api);
	if (backend == nullptr) {
		return Error::make(ErrorCode::Unsupported, "No stage's image is made on this API").with("api", std::string(toString(like.gpu.api)));
	}
	if (Error e = backend->makeScratch(like, like.bounds(), out)) {
		return e;
	}
#if defined(AEGRIP_HAS_METAL)
	if (like.gpu.api == GpuApi::Metal) {
		// The effect's own command buffers may still read the pixels when the render returns. A
		// command buffer after them on the queue keeps the pixels out of the pool until they are done.
		out.owner = std::shared_ptr<void>(out.owner.get(), [owner = out.owner, queue = like.gpu.queue](void*) mutable {
			if (const std::shared_ptr<metal::MetalContext> context = metal::MetalContext::forQueue(queue)) {
				metal::MetalCommandBuffer last = context->commandBuffer();
				if (last.valid()) {
					last.retain(*std::static_pointer_cast<metal::MetalBuffer>(owner));
					static_cast<void>(last.commit());
				}
			}
			owner.reset();
		});
	}
#endif
	return Error::none();
}

void replacePixels(InputImage& input, const KernelImage& image)
{
	input.gpu = image.gpu;
	input.view = image.isGpu() ? ImageView{} : image.cpu;
	if (image.isGpu()) {
		input.view.desc = image.gpu.desc;
	}
}

AEGRIP_OFXGRIP_NAMESPACE_END
