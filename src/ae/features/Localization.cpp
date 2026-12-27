// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include <aegrip/ae/features/Localization.hpp>

#include <string>

AEGRIP_NAMESPACE_BEGIN

namespace {

/*! The text cut to a number of bytes, between two characters. */
std::string cut(std::string text, std::size_t most)
{
	if (text.size() > most) {
		std::size_t size = most;
		while (size > 0 && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80) {
			--size;
		}
		text.resize(size);
	}
	return text;
}

}  // namespace

void Localization::paramsDeclared(ParamDeclarations& params)
{
	for (ParamSpec& spec : params.specs()) {
		spec.name = cut(table_.localize(spec.name), kMaxNameBytes);
		spec.label = table_.localize(spec.label);
		for (PopupEntry& entry : spec.entries) {
			entry.label = table_.localize(entry.label);
		}
	}
}

AEGRIP_NAMESPACE_END
