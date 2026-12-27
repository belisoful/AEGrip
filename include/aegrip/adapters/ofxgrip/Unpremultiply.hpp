// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Unpremultiply.hpp
	@brief The block that hands an effect color without the alpha product, and puts the product back.

	Introduced in AEGrip 0.1.0. A color correction works on unpremultiplied color. Where the host
	states that a clip is premultiplied, the block divides the color by the alpha before the effect
	reads it, also in a frame of another time (`RenderFrame::inputAt`). It multiplies the output
	after the effect wrote it. A clip the host states as opaque or unpremultiplied stays as it is.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/ae/effect/Priority.hpp>
#include <aegrip/adapters/ofxgrip/ParamDeclaration.hpp>

#include <string>
#include <utility>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

struct UnpremultiplyOptions {
	std::vector<std::string> clips{kClipSource};
	/*! Whether the user can turn the block off, with the `unpremultiply` parameter. */
	bool parameter{true};
	bool defaultOn{true};
	GroupParam parent{};
};

class Unpremultiply : public Component {
public:
	explicit Unpremultiply(UnpremultiplyOptions options = {}) : options_(std::move(options)) {}

	bool on(const RenderSnapshot& snapshot) const;

	int priority() const noexcept override { return kPriorityUnpremultiply; }
	void describe(ContextDescriptor& context) override;
	bool rendersOn(GpuApi api) const override;
	bool changesRender(ImageEffect&, const RenderSnapshot& snapshot) override { return on(snapshot); }
	Error rendering(ImageEffect& effect, RenderFrame& frame) override;
	Error rendered(ImageEffect& effect, RenderFrame& frame) override;

private:
	UnpremultiplyOptions options_;
	BooleanParam on_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
