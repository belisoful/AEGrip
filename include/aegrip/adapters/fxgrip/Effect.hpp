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

#include <aegrip/adapters/fxgrip/Events.hpp>
#include <aegrip/adapters/fxgrip/Extension.hpp>
#include <aegrip/adapters/fxgrip/HostServices.hpp>
#include <aegrip/adapters/fxgrip/Manifest.hpp>
#include <aegrip/adapters/fxgrip/MetaExtension.hpp>
#include <aegrip/adapters/fxgrip/Parameters.hpp>
#include <aegrip/adapters/fxgrip/Presets.hpp>
#include <aegrip/adapters/fxgrip/RenderSnapshot.hpp>
#include <aegrip/ae/effect/Effect.hpp>
#include <aegrip/ae/features/Licensing.hpp>
#include <aegrip/core/StringTable.hpp>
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
	/*! The first input, or null for a generator. */
	const InputImage* source() const noexcept { return inputs.empty() ? nullptr : &inputs.front(); }
	/*! Whether to stop. `forEachBand` and a kernel ask by themselves. */
	bool abortRequested() const { return frame.aborted(); }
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
	virtual Error onParameterClicked(ParameterId id);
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
	Error preRender(PreRender& pre) const override;
	Error render(const aegrip::RenderFrame& frame) const override;

	/*! The manifest as it was declared. Valid after `setup`. */
	const EffectManifest& manifest() const;
	/*! The parameters Adobe has no form for, with the reason. */
	const std::vector<std::string>& omittedParameters() const;

private:
	struct Core;
	std::unique_ptr<Core> core_;
};

AEGRIP_FXGRIP_NAMESPACE_END
