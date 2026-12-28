// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  EffectWindow.hpp
	@brief The component that gives an effect a window of its own.

	Introduced in AEGrip 0.1.0. Add it in `describeInContext`, give it a view (`setContentView`), and present
	it from a button.

	@discussion This differs from OfxGrip: the window closes with the object, which ends with the last copy of
	the effect. An object that is idle for long can end too (`ImageEffect`), and its window with it.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/adapters/ofxgrip/Component.hpp>
#include <aegrip/core/InstanceWindow.hpp>

#include <string>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

/*! The component. */
class EffectWindow final : public Component, public InstanceWindow {
public:
	Error created(ImageEffect& effect) override;
	void destroyed(ImageEffect& effect) noexcept override;

private:
	std::string effectName() const override { return name_; }
	std::string name_;
};

AEGRIP_OFXGRIP_NAMESPACE_END
