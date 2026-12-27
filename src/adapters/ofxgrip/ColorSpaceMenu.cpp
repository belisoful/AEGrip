// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/ColorSpaceMenu.hpp>

#include <aegrip/core/ColorGamut.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

void ColorSpaceMenu::describe(ContextDescriptor& context)
{
	ChoiceBuilder menu = context.params().addChoice(options_.parameter);
	menu.label("Color Space").hint("The color space of the frames. Automatic follows the host").animates(false).parent(options_.parent);
	menu.option("Automatic");
	for (const ColorSpaceChoice& choice : colorSpaceChoices()) {
		menu.option(std::string(choice.label));
	}
	menu_ = menu.defaultIndex(0);
}

void ColorSpaceMenu::buildSnapshot(ImageEffect&, RenderSnapshotBuilder& builder)
{
	const std::string_view chosen = colorSpaceOfMenuEntry(menu_.in(builder.snapshot()));
	if (!chosen.empty()) {
		RenderInfo info = builder.info();
		info.colourspace = std::string(chosen);
		builder.setInfo(std::move(info));
	}
}

AEGRIP_OFXGRIP_NAMESPACE_END
