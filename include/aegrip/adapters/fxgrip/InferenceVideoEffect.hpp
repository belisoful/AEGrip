// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferenceVideoEffect.hpp
	@brief The effect base whose model generates a whole clip, and its generator counterpart.

	Introduced in AEGrip 0.1.0. These are FxGrip's `FxGripMLVideoEffect` and `FxGripMLVideoGenerator`. The
	model runs once, for seconds to minutes, and writes a movie file.

	- `beginGeneration` builds the request from `generationInputs` and `generationParameters` and runs the
	  backend on a thread of the applied effect. The state moves Idle → Generating → Ready or Failed.
	- The clip is the result's `videoOutputName` output: a file path, or a `file://` URL.
	- While the clip is not ready, a render calls `renderWithoutClip`: the effect shows its source, and the
	  generator its placeholder.
	- Once the clip is ready, a render calls `renderFromClip`, which a subclass implements by decoding the
	  clip's frame. A frame that fails falls back to `renderWithoutClip`.

	@discussion These points differ from FxGrip:

	- A run ends outside every command. `onGenerationStateChanged` tells an object of the next command.
	- The renders after the end show the clip, and the user's next change saves its path with the project.
	  After Effects shows a frame it has cached until something asks for the frame again.
	- The path follows undo.
*/
#pragma once

#include <aegrip/adapters/fxgrip/InferenceEffect.hpp>
#include <aegrip/ae/features/InferenceClip.hpp>

#include <filesystem>
#include <map>
#include <memory>
#include <string>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

using InferenceVideoState = aegrip::InferenceClipState;
using aegrip::clipPathFromOutput;

/*! The clip-generating effect. */
class InferenceVideoEffect : public InferenceEffect {
public:
	InferenceVideoEffect();

	Error render(RenderContext& context) override;

	InferenceVideoState generationState();
	/*! 0 to 1, or -1 while unknown. A finished generation reads 1. */
	double generationProgress();
	/*! The clip, or an empty path. */
	std::filesystem::path generatedClip();
	/*! The failure once the state is Failed, otherwise none. */
	Error generationError();

	/*! The output the clip is read from. */
	virtual std::string videoOutputName() const { return "video"; }
	/*! The named inputs of a generation: a prompt, a reference image. */
	virtual std::map<std::string, InferenceItem> generationInputs(Time time);
	/*! The scalar controls of a generation. */
	virtual std::map<std::string, Value> generationParameters(Time time);

	/*! Starts a generation. Call it in a user's change. Does nothing while one runs. A backend that is not
	    ready fails the generation without running it. */
	void beginGeneration(Time time);
	/*! Returns a running generation to Idle. Its result is ignored when it arrives. */
	void cancelGeneration();
	/*! Returns to Idle and forgets the clip. */
	void resetGeneration();

protected:
	/*! Runs once for each move of the state: at once for begin, cancel, and reset, and in the next command
	    for a run that ended. */
	virtual void onGenerationStateChanged(InferenceVideoState state);
	/*! Draws a frame from the clip. The default fails with `Unsupported`. */
	virtual Error renderFromClip(RenderContext& context, const std::filesystem::path& clip);
	/*! Draws a frame while the clip is not ready. The default shows the source. */
	virtual Error renderWithoutClip(RenderContext& context);

private:
	struct Generation;
	/*! The applied effect's run, brought up to date with the project where the command has its data. */
	std::shared_ptr<Generation> generation();
	void tellMoves();
	Subscription atSnapshot_;
	Subscription atFlush_;
};

/*! The clip-generating generator: no source, a placeholder until the clip is ready. */
class InferenceVideoGenerator : public InferenceVideoEffect {
public:
	/*! Draws the frame while no clip frame is available. The default leaves it clear. */
	virtual Error writePlaceholder(RenderContext& context);

protected:
	Error renderWithoutClip(RenderContext& context) override { return writePlaceholder(context); }
};

AEGRIP_FXGRIP_NAMESPACE_END
