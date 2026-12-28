// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "InstanceActions.hpp"

#include "Call.hpp"
#include "EffectInstance.hpp"

#include <aegrip/adapters/ofxgrip/Names.hpp>

#include <algorithm>
#include <utility>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

InstanceActions::Components& InstanceActions::components(ImageEffect& effect)
{
	return effect.instance().components;
}

ParamAccess InstanceActions::paramAccess(ImageEffect& effect)
{
	return ParamAccess(effect.params());
}

void InstanceActions::addToSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	for (const auto& component : components(effect)) {
		component->buildSnapshot(effect, builder);
	}
}

// ---- the life of an object -----------------------------------------------------------------------------------

Error InstanceActions::describeContext(ImageEffect& effect, ContextDescriptor& context)
{
	effect.describeInContext(context);
	if (context.context() == EffectKind::Transition && context.params().find(kParamTransition) == nullptr) {
		context.contextParameter();
	}
	return context.finish();
}

Error InstanceActions::create(ImageEffect& effect, const Binding& binding)
{
	const LoweredEffect& lowered = binding.lowered;
	ContextDescriptor context(lowered.context(), unnamedHost(), binding.ids, binding.bundlePath);
	context.setDescribed(binding.described);
	if (Error error = describeContext(effect, context)) {
		return error;
	}
	if (context.clips() != lowered.clipDeclarations() || context.params().declarations() != lowered.declarations()) {
		return Error::make(ErrorCode::InvalidManifest, "The effect declares other clips or parameters than in its description");
	}
	effect.instance_ = std::make_unique<ImageEffect::Instance>(binding.identity, lowered, binding.bundlePath);
	ImageEffect::Instance& self = *effect.instance_;
	self.host.effectLock().configure(lowered.effect().threadSafety, binding.renderLock);
	self.components = context.takeComponents();
	std::stable_sort(self.components.begin(), self.components.end(), [](const auto& a, const auto& b) { return a->priority() < b->priority(); });

	std::size_t made = 0;
	const auto start = [&] {
		for (const auto& component : self.components) {
			if (Error error = component->created(effect); error && !error.isCancellation()) {
				return error;
			}
			++made;
		}
		Error error = effect.created();
		return error.isCancellation() ? Error::none() : error;
	};
	const auto undo = [&] {
		while (made > 0) {
			self.components[--made]->destroyed(effect);
		}
	};
	try {
		if (Error error = start()) {
			undo();
			return error;
		}
	} catch (...) {
		undo();
		throw;
	}
	if (Error error = flush(effect)) {
		effect.host().log().warning("The state of a new effect was not saved: " + error.describe());
	}
	if (const Error status = effect.creationStatus()) {
		effect.host().log().warning("The effect started with a problem: " + status.describe());
	}
	// `created` read the values of this command, and a render's differ from the panel's.
	effect.params().noteValues();
	return Error::none();
}

void InstanceActions::destroy(ImageEffect& effect) noexcept
{
	effect.destroyed();
	Components& all = effect.instance_->components;
	for (auto each = all.rbegin(); each != all.rend(); ++each) {
		(*each)->destroyed(effect);
	}
}

Error InstanceActions::flush(ImageEffect& effect)
{
	// The state is saved whatever fails.
	Error error;
	for (const auto& component : components(effect)) {
		const Error failed = component->flush(effect);
		error = error ? error : failed;
	}
	const Error saved = effect.host().state().commit();
	return error ? error : saved;
}

// ---- changes -------------------------------------------------------------------------------------------------

Error InstanceActions::report(ImageEffect& effect, const InstanceChangedArgs& change)
{
	for (const auto& component : components(effect)) {
		if (Error error = component->changed(effect, change)) {
			return error;
		}
	}
	return effect.changed(change);
}

Error InstanceActions::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	Error error;
	const auto keep = [&error](Error failed) { error = error ? error : std::move(failed); };
	for (const auto& component : components(effect)) {
		if (!error) {
			keep(component->changesBegan(effect));
		}
	}
	if (!error) {
		keep(effect.changesBegan());
	}
	if (!error) {
		keep(report(effect, change));
	}
	for (const auto& component : components(effect)) {
		keep(component->changesEnded(effect));
	}
	keep(effect.changesEnded());
	keep(flush(effect));
	effect.params().noteValues();
	return error;
}

void InstanceActions::refresh(ImageEffect& effect)
{
	for (const ParamDeclaration* param : effect.params().changedSince()) {
		const InstanceChangedArgs change{false, param->name, ChangeReason::TimeChanged, effect.host().time().currentTime(), {1, 1}};
		if (const Error error = report(effect, change); error && !error.isCancellation()) {
			effect.host().log().warning("The effect did not follow a value: " + error.describe());
		}
	}
	effect.params().showControls();
}

void InstanceActions::noteValues(ImageEffect& effect)
{
	effect.params().noteValues();
}

// ---- before a render ------------------------------------------------------------------------------------------

std::optional<RectD> InstanceActions::regionOfDefinition(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot)
{
	std::optional<RectD> answer = effect.regionOfDefinition(args, snapshot);
	for (const auto& component : components(effect)) {
		component->regionOfDefinition(effect, args, snapshot, answer);
	}
	return answer;
}

std::optional<ClipRegions> InstanceActions::regionsOfInterest(ImageEffect& effect, const RegionArgs& args, const RenderSnapshot& snapshot)
{
	std::optional<ClipRegions> answer = effect.regionsOfInterest(args, snapshot);
	for (const auto& component : components(effect)) {
		component->regionsOfInterest(effect, args, snapshot, answer);
	}
	return answer;
}

std::optional<ClipFrames> InstanceActions::framesNeeded(ImageEffect& effect, Time time, const RenderSnapshot& snapshot)
{
	std::optional<ClipFrames> answer = effect.framesNeeded(time, snapshot);
	for (const auto& component : components(effect)) {
		component->framesNeeded(effect, time, snapshot, answer);
	}
	return answer;
}

std::optional<Identical> InstanceActions::identity(ImageEffect& effect, const IsIdentityArgs& args, const RenderSnapshot& snapshot)
{
	std::optional<Identical> answer = effect.identity(args, snapshot);
	for (const auto& component : components(effect)) {
		component->identity(effect, args, snapshot, answer);
	}
	return answer;
}

std::unique_ptr<OverlayControl> InstanceActions::createOverlay(ImageEffect& effect, OverlayParameters& parameters)
{
	std::unique_ptr<OverlayControl> control = effect.createOverlay(parameters);
	for (const auto& component : components(effect)) {
		if (control == nullptr) {
			control = component->createOverlay(effect, parameters);
		}
	}
	return control;
}

// ---- the render ----------------------------------------------------------------------------------------------

Error InstanceActions::render(ImageEffect& effect, RenderFrame& frame)
{
	const EffectLock::Hold lock = effect.host().effectLock().holdForRender();
	for (const auto& component : components(effect)) {
		if (Error error = component->rendering(effect, frame)) {
			return error;
		}
	}
	if (Error error = effect.render(frame)) {
		return error;
	}
	for (const auto& component : components(effect)) {
		if (Error error = component->rendered(effect, frame)) {
			return error;
		}
	}
	return Error::none();
}

std::vector<WatermarkConfiguration> InstanceActions::watermarks(ImageEffect& effect, const RenderSnapshot& snapshot)
{
	std::vector<WatermarkConfiguration> marks;
	for (const auto& component : components(effect)) {
		if (std::optional<WatermarkConfiguration> mark = component->watermark(effect, snapshot); mark && !mark->text.empty()) {
			marks.push_back(std::move(*mark));
		}
	}
	return marks;
}

AEGRIP_OFXGRIP_NAMESPACE_END
