// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  InstanceActions.hpp
	@brief Runs the hooks of an effect object and of its components, in OfxGrip's order.

	Introduced in AEGrip 0.1.0. Each function works on the call its thread is in.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

#include "Lowering.hpp"
#include "ParamAccess.hpp"

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

class InstanceActions {
public:
	/*! What every object of an effect shares. */
	struct Binding {
		const LoweredEffect& lowered;
		std::shared_ptr<const HostInstance::Identity> identity;
		ParameterIds& ids;
		/*! The parameters as the host was told about them. */
		std::shared_ptr<const std::deque<ParamDeclaration>> described;
		std::string bundlePath;
		/*! One for the plug-in, for an effect that is not safe in two renders at once. */
		std::shared_ptr<std::recursive_mutex> renderLock;
	};
	/*! Has an object describe a context. A transition gets its `Transition` parameter, also where the effect
	    does not name it. */
	static Error describeContext(ImageEffect& effect, ContextDescriptor& context);
	/*! Gives a new object its parameters, clips, and components, and runs `created`. */
	static Error create(ImageEffect& effect, const Binding& binding);
	static void destroy(ImageEffect& effect) noexcept;

	static ParamAccess paramAccess(ImageEffect& effect);
	static void addToSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder);
	static Error flush(ImageEffect& effect);

	/*! A change by the user, with the hooks around it. */
	static Error changed(ImageEffect& effect, const InstanceChangedArgs& change);
	/*! The panel refreshes. Reports the values that differ, and shows the labels and the flags. */
	static void refresh(ImageEffect& effect);
	/*! The panel's values are known, so the next refresh reports none of them. */
	static void noteValues(ImageEffect& effect);

	static std::optional<RectD> regionOfDefinition(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot);
	static std::optional<ClipRegions> regionsOfInterest(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot);
	static std::optional<ClipFrames> framesNeeded(ImageEffect& effect, Time time, const RenderSnapshot& snapshot);
	static std::optional<Identical> identity(ImageEffect& effect, const IsIdentityArgs& args, const RenderSnapshot& snapshot);
	static std::unique_ptr<OverlayControl> createOverlay(ImageEffect& effect, OverlayParameters& parameters);
	static Error render(ImageEffect& effect, RenderFrame& frame);
	/*! The marks that go over the output last. */
	static std::vector<WatermarkConfiguration> watermarks(ImageEffect& effect, const RenderSnapshot& snapshot);

private:
	using Components = std::vector<std::unique_ptr<Component>>;
	static Components& components(ImageEffect& effect);
	static Error report(ImageEffect& effect, const InstanceChangedArgs& change);
};

AEGRIP_OFXGRIP_NAMESPACE_END
