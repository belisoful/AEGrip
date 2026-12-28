// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeProject.cpp
	@brief One effect in an old and a new release, for a project that the old one saved.

	The file is built twice. `PROBE_OLD_RELEASE` leaves out the parameters that the new release adds. Only
	one of the two is installed at a time.
*/
#include "../common/ProbeModule.hpp"
#include "../common/ProbeNote.hpp"

using namespace aegrip;
using probe::Fields;
using probe::Note;

namespace {

class ProbeProject final : public Effect {
	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe Project";
		effect.matchName = "BELI AEGrip Probe Project";
		effect.category = "AEGrip Probes";
#if defined(PROBE_OLD_RELEASE)
		effect.version = {0, 1, 0};
#else
		effect.version = {0, 2, 0};
#endif
		effect.about = "Logs what a saved project brings back.";
	}

	void declareParams(ParamDeclarations& params) override
	{
		first_ = params.floatSlider(1, "First").defaultValue(10);
		// The value stays at its default, so the log shows whether a project stores it.
		same_ = params.arbitrary<Note>(2, "Same as default").defaultValue(Note{4});
#if !defined(PROBE_OLD_RELEASE)
		added_ = params.arbitrary<Note>(3, "Added").defaultValue(Note{5}).valueInOldProjects(Note{6});
		slider_ = params.floatSlider(4, "Added slider").defaultValue(50).valueInOldProjects(60.0);
#endif
	}

	Error render(const RenderFrame& frame) const override
	{
		Fields facts;
		facts.add("first", frame.value(first_)).add("same", frame.value(same_).value);
#if !defined(PROBE_OLD_RELEASE)
		facts.add("added", frame.value(added_).value).add("added_slider", frame.value(slider_));
#endif
		probe::write("project_values", facts);
		return Effect::render(frame);
	}

	FloatSliderParam first_;
	ArbitraryParam<Note> same_;
#if !defined(PROBE_OLD_RELEASE)
	ArbitraryParam<Note> added_;
	FloatSliderParam slider_;
#endif
};

}  // namespace

#if defined(PROBE_OLD_RELEASE)
AEGRIP_PROBE(ProbeProject, {.name = "ProjectOld"})
#else
AEGRIP_PROBE(ProbeProject, {.name = "Project"})
#endif
