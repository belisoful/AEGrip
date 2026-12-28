// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeClip.cpp
	@brief The clip in Premiere Pro's sequence, in a render and at a click.

	`readsClip` keeps this effect out of the GPU filter. The Pixels probe logs the filter's own times.
*/
#include "../common/ProbeButton.hpp"
#include "../common/ProbeModule.hpp"

using namespace aegrip;
using probe::Fields;

namespace {

void logClip(const char* where, const std::optional<ClipInfo>& clip)
{
	Fields facts;
	facts.add("where", where).add("known", clip.has_value());
	if (clip) {
		facts.add("name", clip->name).add("file", clip->fileName).add("speed", clip->speed).add("start", clip->start).add("duration", clip->duration).add("track_start", clip->trackStart);
		facts.add("media_frame", clip->mediaFrame).add("media_rate", {static_cast<double>(clip->mediaFrameRate.num), static_cast<double>(clip->mediaFrameRate.den)}).add("drop_frame", clip->dropFrame);
		facts.add("sequence_time", clip->sequenceTime.value()).add("sequence_scale", clip->sequenceTime.scale());
	}
	probe::write("clip", facts);
}

class ProbeClip final : public Effect {
	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe Clip";
		effect.matchName = "BELI AEGrip Probe Clip";
		effect.category = "AEGrip Probes";
		effect.version = {0, 1, 0};
		effect.about = "Logs the clip in the sequence.";
		effect.readsClip = true;
	}

	void declareParams(ParamDeclarations& params) override { read_ = probe::button(params, 1, "Clip", "Write to log"); }

	void command(const CommandCall& call) const override
	{
		if (call.command != Command::GlobalSetup) {
			return;
		}
		// No clip exists yet. The answer shows whether the host takes the wish here.
		probe::withSuite<PF_UtilitySuite>(kPFUtilitySuite, kPFUtilitySuiteVersion9, [](const PF_UtilitySuite& suite, const PF_InData& in) {
			probe::write("depends_on_name", Fields().add("where", "global setup").add("error", suite.EffectDependsOnClipName(in.effect_ref, TRUE)));
		});
	}

	Error paramChanged(ParamChange& change) const override
	{
		logClip("change", change.clip());
		return Error::none();
	}
	Error preRender(PreRender& pre) const override
	{
		logClip("render", pre.clip());
		return Effect::preRender(pre);
	}

	ButtonParam read_;
};

}  // namespace

AEGRIP_PROBE(ProbeClip, {.name = "Clip"})
