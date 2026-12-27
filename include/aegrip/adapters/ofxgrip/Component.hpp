// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Component.hpp
	@brief A reusable part of a native effect: its parameters and clips, and its share of the
	       effect's actions.

	Introduced in AEGrip 0.1.0. `ContextDescriptor::add` creates one per effect object. At
	creation and at a change the components run before the effect's own hook, so the effect sees
	their result. For a snapshot, an answer to the host, and a render the effect runs first, and the
	components see its result. `rendering` is the exception: it runs before the effect's render. An error in a hook without a result is thrown as an
	`AEGripException`.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/core/Error.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/Overlay.hpp>
#include <aegrip/adapters/ofxgrip/RenderSnapshot.hpp>
#include <aegrip/core/Watermark.hpp>
#include <aegrip/adapters/ofxgrip/Actions.hpp>
#include <aegrip/adapters/ofxgrip/Answers.hpp>

#include <memory>
#include <optional>
#include <string_view>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class ContextDescriptor;
class ImageEffect;
class RenderFrame;

class Component {
public:
	Component() = default;
	virtual ~Component() = default;
	Component(const Component&) = delete;
	Component& operator=(const Component&) = delete;

	/*! Components run from the lowest number to the highest, and in the order they were added
	    where the numbers are equal. */
	virtual int priority() const noexcept { return 0; }
	/*! Declares the component's parameters and clips. */
	virtual void describe(ContextDescriptor& context) { (void)context; }
	virtual Error created(ImageEffect& effect) { (void)effect; return Error::none(); }
	virtual void destroyed(ImageEffect& effect) noexcept { (void)effect; }
	virtual Error changesBegan(ImageEffect& effect) { (void)effect; return Error::none(); }
	virtual Error changed(ImageEffect& effect, const InstanceChangedArgs& change) { (void)effect; (void)change; return Error::none(); }
	virtual Error changesEnded(ImageEffect& effect) { (void)effect; return Error::none(); }
	/*! Writes what the component keeps to `HostInstance::state`, under a key of its own. Runs
	    after a creation, a change, and an overlay gesture, before the framework saves the state. */
	virtual Error flush(ImageEffect& effect) { (void)effect; return Error::none(); }
	/*! Adds to the snapshot a render reads. Runs on render threads. */
	virtual void buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder) { (void)effect; (void)builder; }

	/*! Each may replace the answer so far, which is empty while the host's default stands. */
	virtual void regionOfDefinition(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<RectD>& answer) { (void)effect; (void)args; (void)snapshot; (void)answer; }
	virtual void regionsOfInterest(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot, std::optional<ClipRegions>& answer) { (void)effect; (void)args; (void)snapshot; (void)answer; }
	virtual void framesNeeded(ImageEffect& effect, Time time, const RenderSnapshot& snapshot, std::optional<ClipFrames>& answer) { (void)effect; (void)time; (void)snapshot; (void)answer; }
	virtual void identity(ImageEffect& effect, const IsIdentityArgs& args, const RenderSnapshot& snapshot, std::optional<Identical>& answer) { (void)effect; (void)args; (void)snapshot; (void)answer; }

	/*! The overlay of an effect whose own `createOverlay` returns none. The first component with
	    one supplies it. */
	virtual std::unique_ptr<OverlayControl> createOverlay(ImageEffect& effect, OverlayParameters& parameters) { (void)effect; (void)parameters; return nullptr; }
	/*! Whether the component's part of a render runs on frames of a GPU API. The host is offered the
	    APIs the effect declares and every component runs on. */
	virtual bool rendersOn(GpuApi api) const { (void)api; return true; }
	/*! Whether `rendering` or `rendered` changes the output of a render that reads `snapshot`. A host
	    can then not take the effect's matrix for its image. A component with either hook answers it. */
	virtual bool changesRender(ImageEffect& effect, const RenderSnapshot& snapshot) { (void)effect; (void)snapshot; return false; }
	/*! Runs before the effect's `render`. The component may change an input (`RenderFrame::filterInput`). */
	virtual Error rendering(ImageEffect& effect, RenderFrame& frame) { (void)effect; (void)frame; return Error::none(); }
	/*! Runs on the output after the effect's `render`. */
	virtual Error rendered(ImageEffect& effect, RenderFrame& frame) { (void)effect; (void)frame; return Error::none(); }
	/*! A mark the framework composites over the output last. A frame whose mark cannot be drawn
	    fails to render. */
	virtual std::optional<WatermarkConfiguration> watermark(ImageEffect& effect, const RenderSnapshot& snapshot) { (void)effect; (void)snapshot; return std::nullopt; }
};

AEGRIP_OFXGRIP_NAMESPACE_END
