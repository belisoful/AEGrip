// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InferencePass.hpp
	@brief `aegrip::InferencePass` for the frames of this adapter.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/InputImage.hpp>
#include <aegrip/adapters/ofxgrip/RenderFrame.hpp>
#include <aegrip/ae/features/InferencePass.hpp>

#include <map>
#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class InferencePass : public aegrip::InferencePass {
public:
	using aegrip::InferencePass::InferencePass;
	/*! One frame through the model, over the frame's render window. */
	Error render(RenderFrame& frame, Run run, LogService& log, PathService& paths) { return aegrip::InferencePass::render(target(frame), std::move(run), log, paths); }

	/*! The backend's identifier, the render scale, the transition, the source time, and the parameters. */
	static std::string signature(const RenderSnapshot& snapshot, const InferenceBackend& backend, const std::map<std::string, Value>& parameters);
	/*! Whether an input has pixels a model can read. */
	static bool readable(const InputImage* image) noexcept;
	/*! Where a render writes. The whole frame can be larger than the output the host gives. */
	static Target target(RenderFrame& frame);
	/*! Clears the part of the output a render writes. */
	static Error clear(RenderFrame& frame) { return aegrip::InferencePass::clear(target(frame)); }
	/*! Writes an image over that part. */
	static Error write(const ImageView& image, RenderFrame& frame) { return aegrip::InferencePass::write(image, target(frame)); }
};

AEGRIP_OFXGRIP_NAMESPACE_END
