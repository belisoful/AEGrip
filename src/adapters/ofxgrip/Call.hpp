// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Call.hpp
	@brief The host's command that a thread is in, for an effect object that many commands share.

	Introduced in AEGrip 0.1.0. `HostInstance`, `ParamSet`, and `ClipInstance` ask for the call of their own
	thread. A thread the effect starts itself has none.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>
#include <aegrip/adapters/ofxgrip/RenderSnapshot.hpp>
#include <aegrip/core/Scene.hpp>
#include <aegrip/core/Services.hpp>

#include "../shared/NativeValues.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string_view>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using adapters::Moment;
using adapters::NativeValues;
using adapters::PointSpace;

/*! What one command lends. */
struct Call {
	explicit Call(const HostProfile& host) : profile(host) {}

	const HostProfile& profile;
	/*! The native parameters, or null in a render and where an effect starts or ends. */
	NativeValues* values{nullptr};
	/*! The time and the size of a render. */
	std::optional<Moment> renders;
	/*! What a render reads in place of the parameters. */
	const RenderSnapshot* snapshot{nullptr};
	ThreadingService* threading{nullptr};
	std::function<bool()> aborted;
	/*! The region of a clip at a time, or nothing for one without an image. Empty where the host does not
	    tell. */
	std::function<std::optional<RectD>(std::string_view clip, Time time)> clipRegion;
	/*! Puts the composition's camera and lights into a scene. Empty outside the start of a render. */
	std::function<void(SceneSnapshot& scene)> useComposition;
	/*! The keyed data, read at its first use and written once. */
	std::optional<InstanceState> state;
	bool stateChanged{false};
	std::unique_ptr<ProgressDialog> progress;
	/*! The user cancelled the progress window. */
	bool cancelled{false};

	Moment moment() const { return values != nullptr ? values->moment() : renders.value_or(Moment{}); }
	/*! From full-size square pixels to the pixels of the native layer. */
	static PointSpace space(const Moment& at) noexcept { return {at.space.layerSize, {at.space.downsample.x / at.pixelAspect, at.space.downsample.y}}; }
	/*! The layer in full-size square pixels. */
	static Point2D layerSize(const Moment& at) noexcept
	{
		const PointSpace s = space(at);
		return {s.layerSize.x / s.downsample.x, s.layerSize.y / s.downsample.y};
	}

	/*! The call of this thread, or null. */
	static Call* current() noexcept;
};

/*! Makes a call the current one of its thread, and brings the one before it back. */
class CallScope {
public:
	explicit CallScope(Call& call) noexcept;
	~CallScope();
	CallScope(const CallScope&) = delete;
	CallScope& operator=(const CallScope&) = delete;

private:
	Call* before_;
};

/*! The profile where no command names the host. */
const HostProfile& unnamedHost();

AEGRIP_OFXGRIP_NAMESPACE_END
