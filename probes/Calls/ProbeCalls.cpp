// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeCalls.cpp
	@brief The order and the threads of the calls, the sequence data, the dialogs, and what the host refuses.
*/
#include "../common/ProbeButton.hpp"
#include "../common/ProbeModule.hpp"
#include "../common/ProbeNote.hpp"

#include <atomic>
#include <chrono>
#include <thread>

using namespace aegrip;
using probe::Fields;
using probe::Note;

namespace {

void logInstance(const char* event, const Instance& instance)
{
	probe::write(event, Fields().add("id", instance.id()).add("owns_id", instance.ownsId()).add("count", instance.data<Note>().value));
}

/*! Asks for a name with a dialog of After Effects' scripts (Q-AE-016, Q-PPRO-012). */
void scriptDialog()
{
	probe::withSuite<AEGP_MemorySuite1>(kAEGPMemorySuite, kAEGPMemorySuiteVersion1, [](const AEGP_MemorySuite1& memory, const PF_InData&) {
		probe::withSuite<AEGP_UtilitySuite6>(kAEGPUtilitySuite, kAEGPUtilitySuiteVersion6, [&](const AEGP_UtilitySuite6& utility, const PF_InData&) {
			AEGP_MemHandle answer = nullptr;
			AEGP_MemHandle problem = nullptr;
			const A_Err code = utility.AEGP_ExecuteScript(probe::pluginId(), "prompt('AEGrip Probe Calls', 'Type a word');", FALSE, &answer, &problem);
			Fields facts;
			facts.add("error", code);
			for (const auto& [key, handle] : {std::pair{"answer", answer}, std::pair{"problem", problem}}) {
				void* text = nullptr;
				if (handle != nullptr && memory.AEGP_LockMemHandle(handle, &text) == A_Err_NONE) {
					facts.add(key, static_cast<const char*>(text));
					memory.AEGP_UnlockMemHandle(handle);
				}
				if (handle != nullptr) {
					memory.AEGP_FreeMemHandle(handle);
				}
			}
			probe::write("script", facts);
		});
	});
}

/*! Q-PPRO-010. */
void colorPicker()
{
	probe::withSuite<PFAppSuite6>(kPFAppSuite, kPFAppSuiteVersion6, [](const PFAppSuite6& app, const PF_InData&) {
		if (app.PF_AppColorPickerDialog == nullptr) {
			probe::write("color_picker", Fields().add("function", false));
			return;
		}
		const PF_PixelFloat start{1, 0.25f, 0.5f, 0.75f};
		PF_PixelFloat chosen{};
		const PF_Err code = app.PF_AppColorPickerDialog("AEGrip Probe Calls", &start, TRUE, &chosen);
		probe::write("color_picker", Fields().add("error", code).add("color", {static_cast<double>(chosen.red), static_cast<double>(chosen.green), static_cast<double>(chosen.blue)}));
	});
}

/*! Q-PPRO-008. The host states a thread and a number for each step. */
struct Steps {
	std::atomic<int> count{0};
	std::atomic<int> highestThread{0};
};

PF_Err step(void* data, A_long thread, A_long, A_long)
{
	Steps& steps = *static_cast<Steps*>(data);
	++steps.count;
	int highest = steps.highestThread;
	while (thread > highest && !steps.highestThread.compare_exchange_weak(highest, static_cast<int>(thread))) {
	}
	return PF_Err_NONE;
}

void iterate()
{
	probe::withSuite<PF_Iterate8Suite2>(kPFIterate8Suite, kPFIterate8SuiteVersion2, [](const PF_Iterate8Suite2& suite, const PF_InData&) {
		if (suite.iterate_generic == nullptr) {
			probe::write("iterate", Fields().add("function", false));
			return;
		}
		Steps steps;
		const PF_Err code = suite.iterate_generic(1000, &steps, &step);
		probe::write("iterate", Fields().add("error", code).add("steps", steps.count.load()).add("highest_thread", steps.highestThread.load()));
	});
}

class ProbeCalls final : public Effect {
	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe Calls";
		effect.matchName = "BELI AEGrip Probe Calls";
		effect.category = "AEGrip Probes";
		effect.version = {0, 1, 0};
		effect.about = "Logs the host's calls.";
		effect.optionsDialog = true;
		effect.sequenceData<Note>();
	}

	void declareParams(ParamDeclarations& params) override
	{
		count_ = probe::button(params, 1, "Both counts", "Count up");
		report_ = probe::button(params, 2, "Report", "Write to log");
		fail_ = params.popup(3, "Fail in", {{"nothing", "Nothing"}, {"preRender", "Pre-render"}, {"render", "Render"}, {"change", "Change"}}).notifies().notAnimated();
		message_ = probe::button(params, 4, "Message", "Show a message");
		script_ = probe::button(params, 5, "Script", "Ask for a word");
		picker_ = probe::button(params, 6, "Color picker", "Choose a color");
		iterate_ = probe::button(params, 7, "Iterate", "Run 1000 steps");
		delay_ = params.floatSlider(8, "Render time in ms").range(0, 2000).defaultValue(0);
		kept_ = params.arbitrary<Note>(9, "Kept count");
		plain_ = probe::plainButton(params, 10, "Plain button", "Click");
	}

	void command(const CommandCall& call) const override
	{
		if (call.command != Command::ParamsSetup) {
			return;
		}
		// The host takes the name in this command alone.
		probe::withSuite<PF_EffectUISuite1>(kPFEffectUISuite, kPFEffectUISuiteVersion1, [](const PF_EffectUISuite1& suite, const PF_InData& in) {
			probe::write("options_name", Fields().add("error", suite.PF_SetOptionsButtonName(in.effect_ref, "Probe...")));
		});
	}

	Error sequenceCreated(Instance& instance) const override
	{
		logInstance("instance_created", instance);
		return Error::none();
	}
	Error sequenceRestored(Instance& instance) const override
	{
		logInstance("instance_restored", instance);
		return Error::none();
	}
	void sequenceDestroyed(const Instance& instance) const override { logInstance("instance_destroyed", instance); }
	void sequenceRenamed(const std::string& from, const Instance& instance) const override
	{
		probe::write("instance_renamed", Fields().add("from", from).add("id", instance.id()));
	}

	Error options(Instance& instance, std::string&) const override
	{
		logInstance("options", instance);
		return Error::none();
	}

	Error paramChanged(ParamChange& change) const override
	{
		if (change.is(count_)) {
			// One count the host undoes and one it does not (Q-AE-011).
			change.instance().edit<Note>().value += 1;
			if (Error error = change.set(kept_, Note{change.value(kept_).value + 1})) {
				probe::write("write_refused", Fields().add("detail", error.message()));
			}
		} else if (change.is(plain_)) {
			probe::write("plain_button", Fields());
		} else if (change.is(message_)) {
			change.showMessage("AEGrip Probe Calls shows a message without an error.");
		} else if (change.is(script_)) {
			scriptDialog();
		} else if (change.is(picker_)) {
			colorPicker();
		} else if (change.is(iterate_)) {
			iterate();
		} else if (change.is(fail_) && change.entry(fail_) == "change") {
			return failure("change");
		}
		probe::write("counts", Fields().add("id", change.instance().id()).add("sequence", change.instance().data<Note>().value).add("arbitrary", change.value(kept_).value));
		return Error::none();
	}

	Error preRender(PreRender& pre) const override
	{
		probe::write("pre_render", Fields().add("id", pre.snapshot().instanceId()).add("count", pre.instanceData<Note>().value).add("frame", pre.info().frame()));
		if (pre.entry(fail_) == "preRender") {
			return failure("pre-render");
		}
		return Effect::preRender(pre);
	}

	Error render(const RenderFrame& frame) const override
	{
		probe::write("render", Fields().add("id", frame.snapshot().instanceId()).add("count", frame.instanceData<Note>().value).add("frame", frame.info().frame()));
		// A slow frame lets the log show renders side by side.
		std::this_thread::sleep_for(std::chrono::duration<double, std::milli>(frame.value(delay_)));
		if (frame.entry(fail_) == "render") {
			return failure("render");
		}
		return Effect::render(frame);
	}

	static Error failure(const char* where)
	{
		return Error::make(ErrorCode::Render, std::string("AEGrip Probe Calls fails in the ") + where + " on purpose.", "the user chose it");
	}

	ButtonParam count_;
	ButtonParam report_;
	ButtonParam plain_;
	PopupParam fail_;
	ButtonParam message_;
	ButtonParam script_;
	ButtonParam picker_;
	ButtonParam iterate_;
	FloatSliderParam delay_;
	ArbitraryParam<Note> kept_;
};

}  // namespace

AEGRIP_PROBE(ProbeCalls, {.name = "Calls"})
