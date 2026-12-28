// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
#include "Flags.hpp"

#include <array>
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

std::string hexadecimal(A_u_long value)
{
	char text[16];
	std::snprintf(text, sizeof text, "0x%08X", static_cast<unsigned>(value));
	return text;
}

}  // namespace

OutFlags outFlags(const EffectFlags& flags) noexcept
{
	OutFlags out;
	for (const FlagBits& bits : kBits) {
		if (flags.has(bits.flag)) {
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

}  // namespace bridge

AEGRIP_NAMESPACE_END
