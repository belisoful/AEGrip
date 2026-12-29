// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Effect.hpp
	@brief The effect of FxGrip's model on Adobe's hosts: a manifest, an effect class, and a factory.

	Introduced in AEGrip 0.1.0. An author derives a class from `Effect`, describes it in an
	`EffectManifest`, and exports a `ManifestEffect` with `AEGRIP_EFFECT`.

	@discussion Adobe's hosts have no object that lives as long as an applied effect. The adapter makes an
	`Effect` object for each command that needs one and for each render, and several exist at once on
	several threads. A member variable therefore does not last from one command to the next. What lasts
	goes into a parameter, the parameter's meta, or `HostServices::persistence`.
*/
#pragma once

#include <aegrip/adapters/fxgrip/CoreNames.hpp>
#include <aegrip/adapters/fxgrip/Events.hpp>
#include <aegrip/adapters/fxgrip/Extension.hpp>
#include <aegrip/adapters/fxgrip/HostServices.hpp>
#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/adapters/fxgrip/MetaExtension.hpp>
#include <aegrip/adapters/fxgrip/Parameters.hpp>
#include <aegrip/adapters/fxgrip/Presets.hpp>
#include <aegrip/adapters/fxgrip/RenderSnapshot.hpp>
#include <aegrip/ae/effect/Effect.hpp>
#include <aegrip/ae/features/Analysis.hpp>
#include <aegrip/ae/features/InstanceObjects.hpp>
#include <aegrip/ae/features/Licensing.hpp>
#include <aegrip/ae/features/SimulationBake.hpp>
#include <aegrip/core/InstanceWindow.hpp>
#include <aegrip/core/ViewContent.hpp>
#include <aegrip/core/Overlay.hpp>
#include <aegrip/core/StringTable.hpp>
#include <aegrip/gpu/FrameExtras.hpp>
#include <aegrip/gpu/KernelEngine.hpp>

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

AEGRIP_NAMESPACE_BEGIN
class Channel;
struct ChannelMessage;
AEGRIP_NAMESPACE_END

AEGRIP_FXGRIP_NAMESPACE_BEGIN

/*! One input of a render. Its pixels are premultiplied 32-bit float RGBA, on the CPU or on the GPU. */
struct InputImage {
	std::string clip;
	Time time{0};
	/*! The pixels, in the render's pixels with y up. The description's region of definition is the whole
	    layer. */
	KernelImage image;

	/*! False for a layer parameter set to None. */
	bool connected() const noexcept { return image.connected; }
	bool isGpu() const noexcept { return image.isGpu(); }
	/*! The pixels of a CPU render. */
	const ImageView& view() const noexcept { return image.cpu; }
	const GpuImage& gpu() const noexcept { return image.gpu; }
};

/*! What a render reads and writes.

	@discussion Adobe's frames hold straight color in ARGB or BGRA order at 8, 16, or 32 bits. The adapter
	converts them, so a render sees FxGrip's form everywhere: premultiplied 32-bit float RGBA, y up. */
class RenderContext {
public:
	RenderContext(const RenderSnapshot& snapshotRef, const RenderFrame& frameRef, HostServices& servicesRef) : snapshot(snapshotRef), frame(frameRef), services(servicesRef) {}
	RenderContext(const RenderContext&) = delete;
	RenderContext& operator=(const RenderContext&) = delete;

	const RenderSnapshot& snapshot;
	/*! Adobe's own frame. */
	const RenderFrame& frame;
	HostServices& services;
	/*! The pixels to write. They start transparent on the CPU. */
	RectI renderWindow;
	/*! Where the render writes. */
	KernelImage target;
	std::vector<InputImage> inputs;

	bool outputIsGpu() const noexcept { return target.isGpu(); }
	/*! The output of a CPU render. */
	const ImageView& output() const noexcept { return target.cpu; }
	const GpuImage& outputGpu() const noexcept { return target.gpu; }
	Time time() const noexcept { return snapshot.info().time; }
	Point2D renderScale() const noexcept { return snapshot.info().renderScale; }

	/*! A clip's image at the render time, or null for a clip the render did not ask for. */
	const InputImage* input(std::string_view clip) const noexcept { return inputAt(clip, time()); }
	/*! A clip's image at a time that `Effect::onFramesNeeded` named, or null. */
	const InputImage* inputAt(std::string_view clip, Time at) const noexcept;
	/*! The first clip at the render time, or its first frame where `Effect::onFramesNeeded` named other
	    times alone. Null for a generator. */
	const InputImage* source() const noexcept;
	/*! Whether to stop. `forEachBand` and a kernel ask by themselves. */
	bool abortRequested() const { return frame.aborted(); }
	/*! The window and the threads, for `compositeOver` and `drawText` on the target. */
	FramePass pass() const;
	/*! Runs `work` on horizontal bands of the window, on the host's threads. */
	Error forEachBand(const std::function<void(const RectI& band)>& work, unsigned bandCount = 0) const;
};

/*! What the region hooks work with. Regions are in full-size pixels of the effect's layer, y up. */
struct RegionArgs {
	Time time{0};
	Point2D renderScale{1, 1};
	/*! The region the host wants. */
	RectD regionOfInterest;
	/*! The layer the effect is on. */
	RectD project;
	/*! The whole region of a clip, or nothing for a clip that is not connected. Each first question asks
	    the host. */
	std::function<std::optional<RectD>(std::string_view clip)> clipRegion;
};

/*! How the view of a Custom parameter reaches the parameter's text. It outlives the effect object. Outside an
    event of the panel and after the panel closed, `read` throws and `write` returns an error. */
struct CustomValue {
	std::function<std::string()> read;
	/*! Stores a text. `isEnd` is false for the steps of a drag before its last one, and true ends the
	    gesture, after which `Effect::onInstanceChanged` runs. */
	std::function<Error(const std::string& text, bool isEnd)> write;
};
/*! What a Custom parameter shows in its row. */
struct CustomView {
	std::shared_ptr<ViewContent> content;
	/*! Shows the parameter's text. It runs before the content draws or takes a press, because an undo or a
	    keyframe can have changed the text. */
	std::function<void(const std::string& text)> show;
};

/*! The effect base. */
class Effect : public EffectHost {
public:
	Effect();
	~Effect() override;
	Effect(const Effect&) = delete;
	Effect& operator=(const Effect&) = delete;

	/*! The host. Valid from `loadExtensions` on. */
	HostServices& services() override;
	EventBus& bus() override { return *bus_; }
	const EffectManifest& manifest() const override;
	Effect* effectBase() override { return this; }
	ExtensionSystem& extensions() noexcept { return *extensions_; }

	/*! The parameter objects. */
	ParameterModel& parameters();
	/*! A parameter by ID or key, or null. `effect[kGain]` and `effect["gain"]` read the same. */
	Parameter* param(ParameterId id);
	Parameter* param(std::string_view key);
	Parameter* operator[](ParameterId id) { return param(id); }
	Parameter* operator[](std::string_view key) { return param(key); }
	/*! The tags and the meta. Null in the render itself and at creation, where the host gives no
	    parameters, and when the manifest sets `manageMeta` to false. */
	MetaManager* meta() noexcept { return metaExtension_ == nullptr ? nullptr : &metaExtension_->manager(); }
	PresetManager& presets();
	/*! The licensing, or null when the manifest declares no provider. */
	const Licensing* licensing() const noexcept { return licensing_; }
	/*! The table of the user's language, or null without the property `internationalize` or a table in the
	    bundle. */
	const StringTable* stringTable() const noexcept { return strings_; }

	/*! The objects of the applied effect that outlive this one, which works for one command:

		const std::shared_ptr<Emitter> emitter = kept().of<Emitter>([] { return std::make_shared<Emitter>(); });

	    Renders of the applied effect share them, on several threads. They never reach the project, and a
	    render process starts without them. A captured `this` would outlive its object. */
	ObjectSet& kept();
	/*! The applied effect's window (`EffectWindow`), which stays open between commands. Its content must not
	    capture this object. */
	InstanceWindow& window();
	/*! The start of each layer of the composition that has this effect, in frames from the start of this
	    layer, which is among them. It takes the place of FxGrip's list of siblings, whose objects Adobe gives
	    an effect no way to reach. It works while the host reports a user's change, in After Effects.
	    `services().time().movePlayhead` goes to one. Introduced in AEGrip 0.1.0. */
	Result<std::vector<Time>> effectStarts();
	/*! The link to a companion application, or null without the property `channel`. */
	const Channel* channel() const noexcept { return channel_; }
	/*! The feed of a LiveImage parameter, for the frames a render shows in the effect's window:

		if (const auto live = liveImage("scopes")) {
			live->publish(0, context.source()->image);
		}

	    Null for another parameter, and for an object without an applied effect. */
	std::shared_ptr<LiveImagePublisher> liveImage(std::string_view key);
	/*! Sends the values of the applied effect to the companion as a preset. `keyframes` sends the keyframes
	    too. */
	Error publishPreset(std::string_view name, bool keyframes = true, ChannelMessage* out = nullptr);

	/*! The stored analysis records, or null for none. The manifest declares an Analyzer, an object tracker,
	    or the property `analysis`. A render reads the records that were stored when it started. */
	std::shared_ptr<const FrameData> analysis();
	/*! The record at a time, or the nearest one before it. */
	std::optional<Bytes> analysisRecordAt(Time time);
	/*! Runs the object trackers and `onAnalyzeFrame` over the frames of the source clip, and stores the
	    records. It works in a button's click. A click on an Analyzer runs it over the whole layer. Premiere
	    Pro gives an effect no frames outside a render, so the result there is `Unsupported`. */
	AnalysisResult runAnalysis(const AnalysisRequest& request = {});

	/*! The simulated steps of the applied effect, which outlive this object, or null without the property
	    `physicsBake`. A render adds steps, and the user's next change of a parameter saves them with the
	    project. */
	const std::shared_ptr<SimulationBake>& physicsBake() const noexcept { return bake_; }

	/*! Replaces a parameter's keyframes with values placed over the effect's duration: a preset animation,
	    such as a fade. It works in a change of a parameter or a click, in After Effects.
	    @param key A Float, Percent, Angle, or Int parameter that animates.
	    @param values The values in time order, at least one.
	    @param fractions The place of each value from 0, the first frame, through 1, the last one. They
	        increase, one for each value. Empty spreads the values evenly, and one value goes at the start.
	    @return `InvalidParameter` for arguments that do not fit. The keyframes then stay, as they do where no
	        write is allowed. Introduced in AEGrip 0.1.0. */
	Error setKeyframeValues(std::string_view key, const std::vector<double>& values, const std::vector<double>& fractions = {});
	/*! Removes every keyframe of a parameter. The host decides the value that remains. Introduced in
	    AEGrip 0.1.0. */
	Error removeKeyframes(std::string_view key);

	/*! Writes a draw from a Random parameter's range: the click of a `ParameterSpec::rerollButton`. */
	Error rerollRandom(std::string_view key);
	/*! The work of a button whose `ParameterSpec::selector` names it. It replaces the button's default
	    action. */
	using ClickAction = std::function<Error(ParameterId id, Time time)>;
	/*! Names a click action. An empty one removes the name. `onCreate` is the place to call it. */
	void setClickAction(std::string name, ClickAction action);
	const ClickAction* clickAction(std::string_view name) const;
	/*! The work of a parameter whose `ParameterSpec::selector` names it, after the user changed it. */
	using ChangeAction = std::function<Error(ParameterId id, Time time)>;
	void setChangeAction(std::string name, ChangeAction action);
	const ChangeAction* changeAction(std::string_view name) const;

	/*! Override points. Each default does nothing and returns success. */
	virtual void loadExtensions(ExtensionSystem& system);
	/*! The object is ready. It runs for every object, so it sets up the object and nothing else: actions,
	    members. A write of a parameter returns `WrongPhase`. */
	virtual Error onCreate();
	/*! Brings the values of an older schema or version forward, after the manifest's renames. It runs before
	    every render of an old project, on any thread, and once more at the user's first change, which
	    stores the result. It reads and writes parameters, and depends on them alone. */
	virtual Error onMigrate(unsigned fromSchema, unsigned toSchema, Version fromVersion);
	virtual Error onInstanceChanged(const ChangeEvent& change);
	/*! Works out the analysis record of a frame, which has the form a render's inputs have. Set `store` to
	    keep `record`. */
	virtual Error onAnalyzeFrame(const ImageView& frame, Time time, long frameIndex, Bytes& record, bool& store);
	virtual Error onParameterClicked(ParameterId id);
	/*! Makes the control over the layer, once for each panel. The manifest's property `overlay` is true.
	    `parameters` outlives the control, this object does not, so the control must not capture it. Points
	    are places in the layer's full-size pixels, y up, and angles are radians, counterclockwise. When a
	    gesture ends, `onInstanceChanged` runs for each parameter it changed. */
	virtual std::unique_ptr<OverlayControl> createOverlay(OverlayParameters& parameters);
	/*! Makes the view in the row of a Custom parameter, once for each panel. The parameter's meta `viewWidth`
	    and `viewHeight` state the size of the row, and a parameter without them has none. The view outlives
	    this object, so it must not capture it. */
	virtual CustomView createCustomView(ParameterId id, const CustomValue& value);
	virtual Error onBuildSnapshot(RenderSnapshotBuilder& builder, const RenderInfo& info);
	/*! Sets `handled` to answer the output's whole region. Without an answer it is the source's, or the
	    layer's for a generator. The answer must not depend on the region of interest. */
	virtual Error onRegionOfDefinition(const RegionArgs& args, const RenderSnapshot& snapshot, RectD& regionOfDefinition, bool& handled);
	/*! Sets `handled` to answer the region to read of each clip. A clip left out reads the region of
	    interest. */
	virtual Error onRegionsOfInterest(const RegionArgs& args, const RenderSnapshot& snapshot, std::map<std::string, RectD>& regions, bool& handled);
	/*! Sets `handled` to name the frames to read of each clip. The manifest states temporal access. A clip
	    left out reads the render time. A clip that is named reads the named frames only. */
	virtual Error onFramesNeeded(Time time, const RenderSnapshot& snapshot, std::map<std::string, std::vector<FrameRange>>& frames, bool& handled);
	/*! Sets `identity` to pass a clip through. An empty `clip` means the source. */
	virtual Error onIsIdentity(const RegionArgs& args, const RenderSnapshot& snapshot, std::string& clip, Time& time, bool& identity);
	/*! The render. Any thread, beside other renders. */
	virtual Error render(RenderContext& context) = 0;
	/*! A custom parameter's text between two keyframes. `amount` runs from 0 at the left one to 1. The
	    object is not attached to a host here. The default is `interpolateCustomText`. */
	virtual std::string interpolateCustom(const ParameterSpec& spec, std::string_view left, std::string_view right, double amount) const;

private:
	friend class Session;
	std::unique_ptr<EventBus> bus_;
	std::unique_ptr<HostServices> services_;
	std::unique_ptr<ParameterModel> parameters_;
	std::unique_ptr<PresetManager> presets_;
	std::unique_ptr<ExtensionSystem> extensions_;
	const EffectManifest* manifest_{nullptr};
	const Licensing* licensing_{nullptr};
	const StringTable* strings_{nullptr};
	std::shared_ptr<ObjectSet> kept_;
	std::function<std::shared_ptr<InstanceWindow>()> makeWindow_;
	std::function<Result<std::vector<Time>>()> effectStarts_;
	std::shared_ptr<InstanceWindow> window_;
	const Channel* channel_{nullptr};
	std::shared_ptr<SimulationBake> bake_;
	const StoredFrames* analysisFrames_{nullptr};
	std::shared_ptr<const FrameData> analysis_;
	std::function<Result<AnalysisInput>()> analysisInput_;
	MetaExtension* metaExtension_{nullptr};
	std::map<std::string, ClickAction, std::less<>> clickActions_;
	std::map<std::string, ChangeAction, std::less<>> changeActions_;
};

/*! Creates effect objects and owns the manifest. */
class EffectFactory {
public:
	virtual ~EffectFactory() = default;
	virtual const EffectManifest& manifest() const = 0;
	/*! Makes an object. Any thread, several at once. */
	virtual std::unique_ptr<Effect> create() const = 0;
	/*! Edits the manifest before it is declared, for example to append an extension's parameters. */
	virtual void augmentManifest(EffectManifest& manifest) { (void)manifest; }
	/*! Whether the debug menu may exist. A release build returns false, so a manifest edit cannot bring it
	    back. */
	virtual bool allowsDebugFeatures() const { return true; }
	/*! The licensing provider of the plug-in. Null has the registry make the one the manifest names. */
	virtual std::shared_ptr<LicensingProvider> licensingProvider() { return nullptr; }
	/*! The bus for the events before any effect exists. Subscribe in the factory's constructor.

		- `Load` and `Unload`, around the life of the binary.
		- `AddParameters`, a `ManifestEvent`: observers may append or edit parameters.
		- `Describe` and `DescribeInContext`, a `DescribeEvent`.
		- `ApiParameterAddPre` and `ApiParameterAdd`, an `ApiEvent` with `spec`, around each parameter. A
		  veto of the first leaves the parameter out.

		A veto of one of the others keeps the effect from loading. */
	EventBus& describeBus() noexcept { return describeBus_; }
	virtual void onLoad(LogService& log) { (void)log; }
	virtual void onUnload() {}

private:
	EventBus describeBus_;
};

/*! A factory that default-constructs an effect class. */
template <typename E>
class EffectFactoryFor final : public EffectFactory {
public:
	explicit EffectFactoryFor(EffectManifest manifest) : manifest_(std::move(manifest)) {}
	const EffectManifest& manifest() const override { return manifest_; }
	std::unique_ptr<Effect> create() const override { return std::make_unique<E>(); }

private:
	EffectManifest manifest_;
};

/*! The native effect that runs a manifest-based one.

	@code
	class Plugin final : public aegrip::fxgrip::ManifestEffect {
	public:
		Plugin() : ManifestEffect(std::make_unique<EffectFactoryFor<Glow>>(glowManifest())) {}
	};
	AEGRIP_EFFECT(Plugin)
	@endcode */
class ManifestEffect : public aegrip::Effect {
public:
	explicit ManifestEffect(std::unique_ptr<EffectFactory> factory);
	~ManifestEffect() override;

	void setup(EffectDescriptor& descriptor) override;
	void declareParams(ParamDeclarations& params) override;
	void teardown() override;
	Error sequenceCreated(Instance& instance) const override;
	void sequenceDestroyed(const Instance& instance) const override;
	Error paramChanged(ParamChange& change) const override;
	Error updateParamsUI(ParamAppearance& params, const Instance& instance) const override;
	std::unique_ptr<EffectControl> createOverlay(UiParameters& params) const override;
	std::unique_ptr<EffectControl> createControl(ParameterId parameter, UiParameters& params) const override;
	Error preRender(PreRender& pre) const override;
	Error render(const aegrip::RenderFrame& frame) const override;

	/*! The manifest as it was declared. Valid after `setup`. */
	const EffectManifest& declaredManifest() const;
	/*! The parameters Adobe has no form for, with the reason. */
	const std::vector<std::string>& omittedParameters() const;

private:
	struct Core;
	std::unique_ptr<Core> core_;
};

AEGRIP_FXGRIP_NAMESPACE_END
