// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ClipInstance.hpp
	@brief One clip of an effect: what the host tells about it.

	Introduced in AEGrip 0.1.0. A render reads images from its `RenderFrame`. This class answers the
	questions of the hooks before it. Adobe tells about a layer at the start of a render and in no other
	command.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/HostInstance.hpp>
#include <aegrip/core/Types.hpp>

#include <optional>
#include <string>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! A view, made where it is used. */
class ClipInstance {
public:
	ClipInstance(HostInstance& host, std::string name, bool exists) : host_(host), name_(std::move(name)), exists_(exists) {}

	const std::string& name() const noexcept { return name_; }
	/*! Whether the context has the clip. */
	bool exists() const noexcept { return exists_; }
	/*! Whether the user picked a layer. True outside a render, where the host does not tell. */
	bool connected() const;
	/*! The format of every image the adapter hands out. */
	Components components() const noexcept { return Components::RGBA; }
	BitDepth depth() const noexcept { return BitDepth::Float; }
	Premultiplication premultiplication() const noexcept { return Premultiplication::Premultiplied; }
	double pixelAspect() const { return host_.time().projectPixelAspect(); }
	/*! The frames of the layer the effect is on. Adobe tells nothing else about another layer's time. */
	ClipTiming timing() const { return host_.time().clipTiming(name_); }
	/*! In canonical coordinates. Empty for a clip without an image, and outside a render. */
	std::optional<RectD> regionOfDefinition(Time time) const;

private:
	HostInstance& host_;
	std::string name_;
	bool exists_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
