// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  ProbeScene.cpp
	@brief The composition's camera and lights, frames read at a click, and a result that comes later.
*/
#include "../common/ProbeButton.hpp"
#include "../common/ProbeModule.hpp"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

using namespace aegrip;
using probe::Fields;

namespace {

Fields matrixFacts(const CompositionMatrix& matrix)
{
	Fields facts;
	static constexpr const char* kRows[]{"x", "y", "z", "origin"};
	for (std::size_t i = 0; i < matrix.size(); ++i) {
		facts.add(kRows[i], {matrix[i][0], matrix[i][1], matrix[i][2], matrix[i][3]});
	}
	return facts;
}

/*! Reads the layer's time remapping, once a second over its length (Q-AE-017). */
void readTimeRemap()
{
	probe::withSuite<AEGP_PFInterfaceSuite1>(kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1, [](const AEGP_PFInterfaceSuite1& effects, const PF_InData& in) {
		probe::withSuite<AEGP_StreamSuite5>(kAEGPStreamSuite, kAEGPStreamSuiteVersion5, [&](const AEGP_StreamSuite5& streams, const PF_InData&) {
			AEGP_LayerH layer = nullptr;
			AEGP_StreamRefH stream = nullptr;
			A_Err code = effects.AEGP_GetEffectLayer(in.effect_ref, &layer);
			if (code == A_Err_NONE) {
				code = streams.AEGP_GetNewLayerStream(probe::pluginId(), layer, AEGP_LayerStream_TIME_REMAP, &stream);
			}
			probe::write("time_remap_stream", Fields().add("error", code));
			for (int second = 0; second <= 10 && code == A_Err_NONE && stream != nullptr; ++second) {
				const A_Time time{second, 1};
				AEGP_StreamValue2 value{};
				code = streams.AEGP_GetNewStreamValue(probe::pluginId(), stream, AEGP_LTimeMode_LayerTime, &time, FALSE, &value);
				probe::write("time_remap", Fields().add("layer_second", second).add("source_second", static_cast<double>(value.val.one_d)).add("error", code));
				if (code == A_Err_NONE) {
					streams.AEGP_DisposeStreamValue(&value);
				}
			}
			if (stream != nullptr) {
				streams.AEGP_DisposeStream(stream);
			}
		});
	});
}

/*! Work that ends on a thread of its own, outside every command, as a model's run does. */
class LaterResult {
public:
	enum State : int { Idle = 0, Running, Done };

	~LaterResult() { stop(); }
	void start()
	{
		stop();
		stopping_ = false;
		state_ = Running;
		thread_ = std::thread([this] {
			std::unique_lock lock(mutex_);
			if (!wake_.wait_for(lock, std::chrono::seconds(5), [this] { return stopping_; })) {
				state_ = Done;
				probe::write("later_done");
			}
		});
	}
	void stop()
	{
		{
			const std::lock_guard lock(mutex_);
			stopping_ = true;
		}
		wake_.notify_all();
		if (thread_.joinable()) {
			thread_.join();
		}
	}
	int state() const noexcept { return state_; }

private:
	std::atomic<int> state_{Idle};
	std::mutex mutex_;
	std::condition_variable wake_;
	bool stopping_{false};
	std::thread thread_;
};

class ProbeScene final : public Effect {
	void setup(EffectDescriptor& effect) override
	{
		effect.name = "AEGrip Probe Scene";
		effect.matchName = "BELI AEGrip Probe Scene";
		effect.category = "AEGrip Probes";
		effect.version = {0, 1, 0};
		effect.about = "Logs the camera, the lights, and frames read at a click.";
		effect.readsCamera = true;
		effect.readsLights = true;
		effect.mixesDependencies = true;
	}

	void declareParams(ParamDeclarations& params) override
	{
		analyze_ = probe::button(params, 1, "Analysis", "Read five frames");
		slow_ = probe::button(params, 2, "Progress", "Work for ten seconds");
		remap_ = probe::button(params, 3, "Time remapping", "Write to log");
		later_ = probe::button(params, 4, "Later result", "Finish in 5 seconds");
	}

	void teardown() override { result_.stop(); }

	Error paramChanged(ParamChange& change) const override
	{
		if (change.is(analyze_)) {
			readFrames(change);
		} else if (change.is(slow_)) {
			const std::unique_ptr<ProgressDialog> progress = change.startProgress("AEGrip Probe Scene");
			bool goesOn = true;
			// Premiere Pro has no window for it, and the wait would only block it.
			const int steps = probe::currentCall()->in->appl_id == kAppID_Premiere ? 1 : 100;
			for (int i = 0; i < steps && goesOn; ++i) {
				std::this_thread::sleep_for(std::chrono::milliseconds(100));
				goesOn = progress->update(i / 100.0);
			}
			probe::write("progress_ended", Fields().add("cancelled", !goesOn));
		} else if (change.is(remap_)) {
			readTimeRemap();
		} else if (change.is(later_)) {
			result_.start();
			// The state is no parameter, so the host would keep its frames.
			probe::currentCall()->out->out_flags |= PF_OutFlag_FORCE_RERENDER;
		}
		return Error::none();
	}

	Error preRender(PreRender& pre) const override
	{
		const HostTime time = pre.info().time;
		if (const std::optional<CompositionCamera> camera = pre.camera(time)) {
			probe::write("camera", Fields().add("second", time.seconds()).add("matrix", matrixFacts(camera->toWorld)).add("distance", camera->distanceToImagePlane).add("image_width", camera->imageWidth).add("image_height", camera->imageHeight).add("downsample", {pre.info().downsample.x, pre.info().downsample.y}).add("pixel_aspect", pre.info().pixelAspect));
		} else {
			probe::write("no_camera", Fields().add("second", time.seconds()));
		}
		const std::vector<CompositionLight> lights = pre.lights(time);
		probe::write("lights", Fields().add("count", lights.size()));
		for (const CompositionLight& light : lights) {
			probe::write("light", Fields().add("kind", static_cast<int>(light.kind)).add("matrix", matrixFacts(light.toWorld)).add("color", {light.color.r, light.color.g, light.color.b}).add("intensity", light.intensity).add("cone_angle", light.coneAngle).add("cone_feather", light.coneFeather));
		}
		if (const std::optional<RGB> color = pre.background()) {
			probe::write("background", Fields().add("color", {color->r, color->g, color->b}));
		} else {
			probe::write("no_background", {});
		}
		const int state = result_.state();
		pre.dependsOn([state](ByteWriter& writer) { writer.f64(state); });
		pre.keep(state);
		return Effect::preRender(pre);
	}

	/*! Red while the later result is on its way, green once it is there. */
	Error render(const RenderFrame& frame) const override
	{
		const int state = frame.kept<int>();
		probe::write("render_state", Fields().add("later", state).add("frame", frame.info().frame()));
		if (state == LaterResult::Idle) {
			return Effect::render(frame);
		}
		const PixelF color = state == LaterResult::Running ? PixelF{1, 0, 0, 1} : PixelF{0, 1, 0, 1};
		return frame.forEachPixel([color](int, int) { return color; });
	}

	/*! Five frames from the start of the layer on, a fifth of its length apart. */
	void readFrames(ParamChange& change) const
	{
		const HostTime length = change.duration();
		const Point2D size = change.layerSize();
		probe::write("analysis", Fields().add("layer_width", size.x).add("layer_height", size.y).add("duration", length.seconds()).add("now", change.currentTime().seconds()));
		for (int i = 0; i < 5; ++i) {
			const HostTime time(length.value() * i / 5, length.scale());
			const Error error = change.readInput(time, [&](const ImageView& frame) {
				Fields facts;
				facts.add("second", time.seconds()).add("bounds", {static_cast<double>(frame.desc.bounds.x1), static_cast<double>(frame.desc.bounds.y1), static_cast<double>(frame.desc.bounds.x2), static_cast<double>(frame.desc.bounds.y2)});
				facts.add("layer", {static_cast<double>(frame.desc.regionOfDefinition.x1), static_cast<double>(frame.desc.regionOfDefinition.y1), static_cast<double>(frame.desc.regionOfDefinition.x2), static_cast<double>(frame.desc.regionOfDefinition.y2)});
				const auto* middle = reinterpret_cast<const float*>(frame.pixel((frame.desc.bounds.x1 + frame.desc.bounds.x2) / 2, (frame.desc.bounds.y1 + frame.desc.bounds.y2) / 2));
				if (middle != nullptr) {
					// The frame is ARGB, and the log says red, green, blue, and alpha.
					facts.add("middle", {static_cast<double>(middle[1]), static_cast<double>(middle[2]), static_cast<double>(middle[3]), static_cast<double>(middle[0])});
				}
				probe::write("analysis_frame", facts);
				return Error::none();
			});
			if (error) {
				probe::write("analysis_refused", Fields().add("detail", error.message()));
				return;
			}
		}
	}

	ButtonParam analyze_;
	ButtonParam slow_;
	ButtonParam remap_;
	ButtonParam later_;
	mutable LaterResult result_;
};

}  // namespace

AEGRIP_PROBE(ProbeScene, {.name = "Scene"})
