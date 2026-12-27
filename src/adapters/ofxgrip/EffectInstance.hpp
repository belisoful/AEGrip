// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectInstance.hpp
	@brief What the adapter keeps in an effect object.

	Introduced in AEGrip 0.1.0.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

#include "Lowering.hpp"

#include <memory>
#include <string>
#include <vector>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

struct ImageEffect::Instance {
	Instance(std::shared_ptr<const HostInstance::Identity> identity, const LoweredEffect& effect, std::string bundle)
	: host(std::move(identity)), lowered(effect), params(host, effect), bundlePath(std::move(bundle))
	{
	}

	HostInstance host;
	const LoweredEffect& lowered;
	ParamSet params;
	std::string bundlePath;
	/*! In the order they run. */
	std::vector<std::unique_ptr<Component>> components;
};

AEGRIP_OFXGRIP_NAMESPACE_END
