// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  GeneratorExtent.hpp
	@brief The block that says how large a generated image is.

	Introduced in AEGrip 0.1.0. The user picks the project's frame or a rectangle. The block answers
	the region of definition with it where the effect gives no answer of its own.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/adapters/ofxgrip/ParamDeclaration.hpp>

#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

struct GeneratorExtentOptions {
	GroupParam parent{};
};

class GeneratorExtent : public Component {
public:
	enum class Mode : std::uint8_t {
		Project = 0,
		Rectangle,
	};

	explicit GeneratorExtent(GeneratorExtentOptions options = {}) : options_(std::move(options)) {}

	Mode mode(const RenderSnapshot& snapshot) const;
	/*! In canonical coordinates. The corners of a rectangle may be in any order. */
	RectD region(const RenderSnapshot& snapshot) const;

	void describe(ContextDescriptor& context) override;
	Error created(ImageEffect& effect) override;
	Error changed(ImageEffect& effect, const InstanceChangedArgs& change) override;
	void regionOfDefinition(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<RectD>& answer) override;

private:
	Error showCorners(ImageEffect& effect) const;
	GeneratorExtentOptions options_;
	ChoiceParam mode_;
	Double2DParam lowerLeft_;
	Double2DParam upperRight_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
