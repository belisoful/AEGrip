// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

#include "EffectInstance.hpp"
#include "InstanceActions.hpp"

#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/core/CustomInterpolation.hpp>

#include <algorithm>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

ImageEffect::ImageEffect() = default;
ImageEffect::~ImageEffect() = default;

ImageEffect::Instance& ImageEffect::instance() const
{
	if (!instance_) {
		throw AEGripException(Error::make(ErrorCode::WrongPhase, "The effect object only describes the effect"));
	}
	return *instance_;
}

HostInstance& ImageEffect::host() const
{
	return instance().host;
}

ParamSet& ImageEffect::params() const
{
	return instance().params;
}

EffectKind ImageEffect::context() const
{
	return instance().lowered.context();
}

ClipInstance ImageEffect::clip(std::string_view name) const
{
	Instance& self = instance();
	return ClipInstance(self.host, std::string(name), name == kClipOutput || (!name.empty() && self.lowered.clip(name) != nullptr));
}

const std::deque<ClipDeclaration>& ImageEffect::clips() const
{
	return instance().lowered.clipDeclarations();
}

const std::string& ImageEffect::bundlePath() const
{
	return instance().bundlePath;
}

RenderSnapshot ImageEffect::snapshotAt(const RenderMoment& moment)
{
	Instance& self = instance();
	std::vector<std::string> names;
	for (const ClipDeclaration& clip : self.lowered.clipDeclarations()) {
		names.push_back(clip.name);
	}
	RenderInfo info = self.host.renderInfo(moment, context(), names);
	if (context() == EffectKind::Transition) {
		info.transition = 0.0;
		if (const ParamHandle progress = params().handle(kParamTransition)) {
			info.transition = params().get(DoubleParam{progress}, moment.time);
		}
	}
	return snapshotFor(std::move(info));
}

RenderSnapshot ImageEffect::snapshotFor(RenderInfo info)
{
	const Time time = info.time;
	RenderSnapshotBuilder builder;
	builder.setInfo(std::move(info));
	readParameters(builder, time);
	buildSnapshot(builder);
	InstanceActions::addToSnapshot(*this, builder);
	return builder.build();
}

bool ImageEffect::componentsChangeRender(const RenderSnapshot& snapshot)
{
	const auto& components = instance().components;
	return std::any_of(components.begin(), components.end(), [&](const std::unique_ptr<Component>& component) {
		return component->changesRender(*this, snapshot) || component->watermark(*this, snapshot).has_value();
	});
}

Error ImageEffect::flush()
{
	return InstanceActions::flush(*this);
}

std::string ImageEffect::interpolateCustom(const ParamDeclaration& param, const std::string& left, const std::string& right, double amount, Time time)
{
	(void)param;
	(void)time;
	return interpolateCustomText(left, right, amount);
}

AEGRIP_OFXGRIP_NAMESPACE_END
