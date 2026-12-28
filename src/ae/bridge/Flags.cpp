// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Flags.hpp"

#include <array>
#include <cstdint>
#include <cstdio>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

namespace {

struct FlagBits {
	EffectFlag flag;
	PF_OutFlags first;
	PF_OutFlags2 second;
};

constexpr std::array<FlagBits, static_cast<std::size_t>(EffectFlag::Count)> kBits{{
	{EffectFlag::SixteenBit, PF_OutFlag_DEEP_COLOR_AWARE, 0},
	{EffectFlag::FloatColor, 0, PF_OutFlag2_FLOAT_COLOR_AWARE},
	{EffectFlag::SmartRender, 0, PF_OutFlag2_SUPPORTS_SMART_RENDER},
	{EffectFlag::ThreadedRendering, 0, PF_OutFlag2_SUPPORTS_THREADED_RENDERING},
	{EffectFlag::FlattenedSequenceData, 0, PF_OutFlag2_SUPPORTS_GET_FLATTENED_SEQUENCE_DATA},
	{EffectFlag::SequenceDataNeedsFlattening, PF_OutFlag_SEQUENCE_DATA_NEEDS_FLATTENING, 0},
	{EffectFlag::OtherTimes, PF_OutFlag_WIDE_TIME_INPUT, PF_OutFlag2_AUTOMATIC_WIDE_TIME_INPUT},
	{EffectFlag::VariesWithoutParameters, PF_OutFlag_NON_PARAM_VARY, 0},
	{EffectFlag::ExpandsOutput, PF_OutFlag_I_EXPAND_BUFFER, 0},
	{EffectFlag::EveryPixelIndependent, PF_OutFlag_PIX_INDEPENDENT, 0},
	{EffectFlag::ReadsTransparentPixels, 0, PF_OutFlag2_REVEALS_ZERO_ALPHA},
	{EffectFlag::MixesDependencies, 0, PF_OutFlag2_I_MIX_GUID_DEPENDENCIES},
	{EffectFlag::UpdatesParameterUI, PF_OutFlag_SEND_UPDATE_PARAMS_UI, 0},
	{EffectFlag::CustomUI, PF_OutFlag_CUSTOM_UI, 0},
	{EffectFlag::OptionsDialog, PF_OutFlag_I_DO_DIALOG, 0},
	{EffectFlag::GpuFloat, 0, PF_OutFlag2_SUPPORTS_GPU_RENDER_F32},
	{EffectFlag::CollapsedTopics, 0, PF_OutFlag2_PARAM_GROUP_START_COLLAPSED_FLAG},
	{EffectFlag::ExternalDependencies, PF_OutFlag_I_HAVE_EXTERNAL_DEPENDENCIES, 0},
	{EffectFlag::DynamicFlags, 0, PF_OutFlag2_SUPPORTS_QUERY_DYNAMIC_FLAGS},
	{EffectFlag::Utf8Text, 0, PF_OutFlag2_STRINGS_ARE_UTF8},
	{EffectFlag::CompositionCamera, 0, PF_OutFlag2_I_USE_3D_CAMERA},
	{EffectFlag::CompositionLights, 0, PF_OutFlag2_I_USE_3D_LIGHTS},
}};

/*! A text as Rez reads it. Every byte outside plain ASCII is written as a number. */
std::string rezText(std::string_view text)
{
	std::string out = "\"";
	for (const char c : text) {
		const auto byte = static_cast<unsigned char>(c);
		if (byte >= 0x20 && byte < 0x7F && c != '"' && c != '\\' && c != '\'') {
			out += c;
			continue;
		}
		char code[8];
		std::snprintf(code, sizeof code, "\\0x%02X", byte);
		out += code;
	}
	return out + "\"";
}

/*! Writes the resource as Adobe's PiPL tool lays it out on Windows: a word 1, a version 0, the count, and the
    properties. Numbers are little-endian, the four-character codes included. */
class PiplWriter {
public:
	void number(std::string_view key, std::uint32_t value) { property(key, longWord(value)); }
	/*! Two 16-bit numbers. */
	void pair(std::string_view key, std::uint16_t first, std::uint16_t second) { property(key, word(first) + word(second)); }
	/*! 16 bits. Adobe's tool states their length without the padding, unlike every other property. */
	void half(std::string_view key, std::uint16_t value) { property(key, word(value), 2); }
	/*! A text with its length in front. A declaration holds no text over 255 bytes. */
	void text(std::string_view key, std::string_view value) { property(key, static_cast<char>(static_cast<unsigned char>(value.size())) + std::string(value)); }
	/*! A text with a zero at its end. */
	void terminated(std::string_view key, std::string_view value) { property(key, std::string(value) + '\0'); }
	std::string finished() const { return word(1) + longWord(0) + longWord(count_) + properties_; }

private:
	static std::string word(std::uint16_t value) { return {static_cast<char>(value & 0xFF), static_cast<char>(value >> 8)}; }
	static std::string longWord(std::uint32_t value) { return word(static_cast<std::uint16_t>(value & 0xFFFF)) + word(static_cast<std::uint16_t>(value >> 16)); }
	static std::string code(std::string_view key) { return {key.rbegin(), key.rend()}; }
	/*! A length of 0 stands for the padded one, which Windows counts. Rez leaves the padding out. */
	void property(std::string_view key, std::string data, std::uint32_t length = 0)
	{
		data.resize((data.size() + 3) / 4 * 4, '\0');
		properties_ += code("8BIM") + code(key) + longWord(0) + longWord(length != 0 ? length : static_cast<std::uint32_t>(data.size())) + data;
		++count_;
	}

	std::string properties_;
	std::uint32_t count_{0};
};

std::string hexadecimal(A_u_long value)
{
	char text[16];
	std::snprintf(text, sizeof text, "0x%08X", static_cast<unsigned>(value));
	return text;
}

}  // namespace

OutFlags outFlags(const EffectFlags& flags, bool hasGpuBackend) noexcept
{
	OutFlags out;
	for (const FlagBits& bits : kBits) {
		if (flags.has(bits.flag) && (hasGpuBackend || bits.flag != EffectFlag::GpuFloat)) {
			out.first |= bits.first;
			out.second |= bits.second;
		}
	}
	return out;
}

A_u_long packedVersion(const EffectVersion& version) noexcept
{
	// Adobe numbers the stages in the same order.
	return PF_VERSION(version.major, version.minor, version.bugfix, static_cast<A_u_long>(version.stage), version.build);
}

std::string piplSource(const EffectDeclaration& declaration, std::string_view entryName)
{
	const EffectDescriptor& effect = declaration.descriptor();
	const OutFlags flags = outFlags(declaration.flags());
	std::string out = "// Written by AEGrip's build from the effect's declaration. Do not edit.\n#include \"AE_General.r\"\n\nresource 'PiPL' (16000) {\n\t{\n";
	const auto property = [&out](std::string_view name, const std::string& value) { out += "\t\t" + std::string(name) + " { " + value + " },\n"; };
	property("Kind", "AEEffect");
	property("Name", rezText(effect.name));
	property("Category", rezText(effect.category));
	property("CodeMacIntel64", rezText(entryName));
	property("CodeMacARM64", rezText(entryName));
	property("AE_PiPL_Version", "2, 0");
	property("AE_Effect_Spec_Version", std::to_string(kOldestAfterEffectsApi.major) + ", " + std::to_string(kOldestAfterEffectsApi.minor));
	property("AE_Effect_Version", hexadecimal(packedVersion(effect.version)));
	property("AE_Effect_Info_Flags", "0");
	property("AE_Effect_Global_OutFlags", hexadecimal(static_cast<A_u_long>(flags.first)));
	property("AE_Effect_Global_OutFlags_2", hexadecimal(static_cast<A_u_long>(flags.second)));
	property("AE_Effect_Match_Name", rezText(effect.matchName));
	property("AE_Reserved_Info", std::to_string(kReservedInfo));
	property("AE_Effect_Support_URL", rezText(effect.supportUrl));
	return out + "\t}\n};\n";
}

std::string windowsPipl(const EffectDeclaration& declaration, std::string_view entryName)
{
	const EffectDescriptor& effect = declaration.descriptor();
	const OutFlags flags = outFlags(declaration.flags());
	PiplWriter out;
	out.number("kind", 0x65464B54);  // eFKT, an After Effects effect
	out.text("name", effect.name);
	out.text("catg", effect.category);
	out.terminated("8664", entryName);
	out.terminated("wa64", entryName);
	out.pair("ePVR", 2, 0);
	out.pair("eSVR", static_cast<std::uint16_t>(kOldestAfterEffectsApi.major), static_cast<std::uint16_t>(kOldestAfterEffectsApi.minor));
	out.number("eVER", packedVersion(effect.version));
	out.half("eINF", 0);
	out.number("eGLO", static_cast<A_u_long>(flags.first));
	out.number("eGL2", static_cast<A_u_long>(flags.second));
	out.text("eMNA", effect.matchName);
	out.number("aeFL", static_cast<A_u_long>(kReservedInfo));
	out.text("eURL", effect.supportUrl);
	return out.finished();
}

}  // namespace bridge

AEGRIP_NAMESPACE_END
