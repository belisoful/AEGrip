// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/EffectWindow.hpp>

#include <aegrip/adapters/ofxgrip/HostInstance.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

Error EffectWindow::created(ImageEffect& effect)
{
	name_ = effect.host().effectLabel();
	return Error::none();
}

void EffectWindow::destroyed(ImageEffect&) noexcept
{
	close();
}

AEGRIP_OFXGRIP_NAMESPACE_END
