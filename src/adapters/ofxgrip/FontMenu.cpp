// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/adapters/ofxgrip/FontMenu.hpp>

#include <aegrip/core/FontCatalog.hpp>
#include <aegrip/adapters/ofxgrip/Names.hpp>
#include <aegrip/adapters/ofxgrip/FrameworkParams.hpp>
#include <aegrip/adapters/ofxgrip/ImageEffect.hpp>

#include <algorithm>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

std::string fontFamilyParameter(std::string_view menu)
{
	return "aegrip_family_" + std::string(menu);
}

void FontMenu::describe(ContextDescriptor& context)
{
	// Adobe gets the entries as one text with a bar between them.
	const auto shown = [](const std::string& name) { return !name.empty() && name.find('|') == std::string::npos; };
	// A font may be installed while the host runs, and an instance declares what the host was told.
	if (const ParamDeclaration* described = context.described(options_.parameter)) {
		for (const ChoiceEntry& entry : described->options) {
			families_.push_back(entry.label);
		}
	} else {
		families_ = systemFontFamilies();
		std::erase_if(families_, [&](const std::string& name) { return !shown(name); });
	}
	if (families_.empty()) {
		families_.push_back(shown(options_.family) ? options_.family : "Default");
	}
	const auto found = std::find(families_.begin(), families_.end(), options_.family);
	const std::size_t index = found == families_.end() ? 0 : static_cast<std::size_t>(found - families_.begin());

	ParamDeclaration& menu = FrameworkParams::declare(context.params(), options_.parameter, ParamType::Choice, options_.id);
	menu.label = options_.label;
	menu.parent = options_.parent.name;
	menu.animates = false;
	for (const std::string& family : families_) {
		menu.options.push_back({family, family, std::nullopt});
	}
	menu.defaultValue = Value(static_cast<int>(index));
	menu_ = FrameworkParams::handle(context.params(), menu);
	ParamDeclaration& stored = FrameworkParams::declare(context.params(), fontFamilyParameter(options_.parameter), ParamType::String);
	stored.label = options_.label;
	stored.parent = options_.parent.name;
	stored.secret = true;
	stored.animates = false;
	stored.evaluateOnChange = false;
	stored.defaultValue = Value(families_[index]);
	stored_ = FrameworkParams::handle(context.params(), stored);
}

Error FontMenu::storeFamily(ImageEffect& effect)
{
	Value index;
	Value stored;
	if (Error e = effect.params().read(menu_.id, std::nullopt, index)) {
		return e;
	}
	const std::size_t at = static_cast<std::size_t>(std::max(index.toInt(0), 0));
	if (at >= families_.size() || (effect.params().read(stored_.id, std::nullopt, stored).ok() && stored == Value(families_[at]))) {
		return Error::none();
	}
	return effect.params().write(stored_.id, std::nullopt, Value(families_[at]));
}

Error FontMenu::created(ImageEffect& effect)
{
	Value stored;
	if (effect.params().read(stored_.id, std::nullopt, stored).ok() && stored.is<std::string>() && std::find(families_.begin(), families_.end(), stored.as<std::string>()) == families_.end()) {
		effect.host().log().warning("The font family " + stored.as<std::string>() + " of " + menu_.name + " is not installed");
	}
	return Error::none();
}

Error FontMenu::changed(ImageEffect& effect, const InstanceChangedArgs& change)
{
	// An undo brings both parameters back.
	const bool picked = !change.isClip && change.name == menu_.name && change.reason != ChangeReason::TimeChanged;
	return picked ? storeFamily(effect) : Error::none();
}

void FontMenu::buildSnapshot(ImageEffect& effect, RenderSnapshotBuilder& builder)
{
	// The stored name wins, because the menu's index names another family on another machine. A host that
	// keeps no written value (Q-PPRO-001) has the index alone.
	const std::string stored = builder.snapshot().string(stored_.id);
	const int index = builder.snapshot().integer(menu_.id, -1);
	const bool keepsWrites = effect.host().profile().supports(Capability::ParameterWrites);
	if (!stored.empty() && keepsWrites) {
		builder.set(menu_.id, Value(stored));
	} else if (index >= 0 && static_cast<std::size_t>(index) < families_.size()) {
		builder.set(menu_.id, Value(families_[static_cast<std::size_t>(index)]));
	}
}

AEGRIP_OFXGRIP_NAMESPACE_END
