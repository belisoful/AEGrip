// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  PhysicsBake.hpp
	@brief The component that keeps the simulated steps of an applied effect.

	Introduced in AEGrip 0.1.0. A physics engine keeps its steps in `store`, and render threads may add some
	at once.

	@discussion This differs from OfxGrip: Adobe's hosts ask an effect for no sync, so the steps that renders
	added reach the project with the user's next change of a parameter.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/ae/effect/Priority.hpp>
#include <aegrip/ae/features/SimulationBake.hpp>

#include <memory>
#include <string_view>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using aegrip::SimulationStore;

/*! The component. */
class PhysicsBake : public Component {
public:
	/*! The key of the steps in the effect's keyed data. */
	static constexpr std::string_view kPersistenceKey = SimulationBake::kStateKey;

	int priority() const noexcept override { return kPriorityFirst; }
	Error created(ImageEffect& effect) override;
	Error flush(ImageEffect& effect) override;

	SimulationStore& store() noexcept { return bake_->store(); }
	/*! What an engine that outlives the component holds on to. */
	const std::shared_ptr<SimulationBake>& bake() const noexcept { return bake_; }
	/*! Whether the project had steps. */
	bool loadedFromDocument() const { return bake_->loadedFromDocument(); }
	/*! The steps there are, without the signature. */
	std::vector<long> steps() const { return bake_->steps(); }

private:
	std::shared_ptr<SimulationBake> bake_{std::make_shared<SimulationBake>()};
	std::unique_ptr<StoredFrames> frames_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
