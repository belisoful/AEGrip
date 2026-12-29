// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  AfterEffects.hpp
	@brief A small host that sends an effect the commands After Effects sends, through its entry point.

	It keeps to the order and the threads of Adobe's documentation and records each rule the plug-in
	breaks (`takeBrokenRules`). It shows nothing and cannot prove how After Effects itself behaves.
*/
#pragma once

#include <aegrip/ae/effect/PixelFormat.hpp>
#include <aegrip/ae/effect/PixelRect.hpp>
#include <aegrip/raw/Adobe.hpp>

#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace minihost {

using aegrip::PixelF;
using aegrip::PixelRect;
using Bytes = std::vector<std::uint8_t>;

/*! Adobe's entry point with untyped pointers, as `EffectMain` is exported. */
using EntryPoint = std::function<std::int32_t(std::int32_t, void*, void*, void**, void*, void*)>;

/*! Whether a word of Adobe's flags holds a flag. */
constexpr bool has(A_long flags, long flag) noexcept
{
	return (static_cast<unsigned long>(flags) & static_cast<unsigned long>(flag)) != 0;
}

/*! What a layer shows. The color function takes a place in the layer's full-size pixels and a time in
    seconds. */
struct Picture {
	int width{0};
	int height{0};
	std::function<PixelF(double x, double y, double seconds)> color;
	/*! The part of the layer with pixels at a time, in the render's pixels. Without a function, the whole layer. */
	std::function<PixelRect(double seconds)> extent{};
};

/*! How one frame is rendered. */
struct RenderSettings {
	int bits{32};
	bool gpu{false};
	/*! The size is divided by these. */
	int downsampleX{1};
	int downsampleY{1};
	std::optional<PixelRect> requested;  /*!< Without one, the layer's whole output. */
	A_long time{0};
	A_long timeStep{1001};
	A_u_long timeScale{24000};
	PF_Field field{PF_Field_FRAME};
	PF_RationalScale pixelAspect{1, 1};
	PF_Quality quality{PF_Quality_HI};
	int margin{0};          /*!< The worlds hold this many pixels more on each side. */
	int cancelAfter{-1};    /*!< The abort call answers "cancel" after this many calls. */
	bool flatSequence{false};  /*!< The render copy of the sequence data was not set up again. */
	bool sequenceSuite{true};  /*!< Without it, the data is in the arguments. */
	bool wantsTransparentColor{false};  /*!< A later effect needs the color under zero alpha. */
};

/*! A layer request of the pre-render. */
struct Checkout {
	int index{0};
	A_long id{0};
	PixelRect asked;
	double seconds{0};
	PF_RenderRequest request{};
};

/*! What a render gave. */
struct Rendered {
	PF_Err preRenderError{PF_Err_NONE};
	PF_Err error{PF_Err_NONE};
	std::string message;
	PixelRect result;
	PixelRect largest;
	bool gpu{false};
	std::vector<Checkout> checkouts;
	std::vector<double> parameterTimes;
	Bytes dependencies;
	int width{0};
	std::vector<PixelF> pixels;  /*!< The result's pixels, row by row from the top. */

	PixelF at(int x, int y) const { return pixels.at(static_cast<std::size_t>((y - result.top) * width + (x - result.left))); }
	bool operator==(const Rendered& other) const;
};

/*! Suites by name and version. */
using SuiteTable = std::map<std::pair<std::string, int>, const void*>;

/*! What a host can lack or do in more than one way. */
struct Options {
	A_AppID application{kAppID_AfterEffects};
	PF_SpecVersion version{13, 27};
	std::set<std::string> missingSuites;
	const SuiteTable* suites{nullptr};  /*!< Without a table, the ones of After Effects. */
};

/*! A mask of the layer, in the layer's full-size pixels. */
struct Mask {
	bool open{false};
	std::vector<PF_PathVertex> vertices;
};

/*! A layer of the composition besides the effect's own: a light, the camera, or another picture. */
struct CompositionLayer {
	AEGP_ObjectType object{AEGP_ObjectType_LIGHT};
	/*! `AEGP_LightType_PARALLEL` and so on. */
	int light{AEGP_LightType_POINT};
	/*! Where the layer is at a time of the composition, row by row, with the place in the last row. */
	std::function<A_Matrix4(double seconds)> toWorld;
	bool on{true};
	AEGP_ColorVal color{1, 1, 1, 1};
	double intensity{100};  /*!< Percent. */
	double coneAngle{90};
	double coneFeather{50};  /*!< Percent. */
	/*! Where the layer starts in the composition, in seconds. */
	double start{0};
	/*! The effects on the layer. `kThisEffect` stands for another use of the plug-in under test. */
	std::vector<int> effects{};
	static constexpr int kThisEffect = 1;
};

/*! The composition the effect's layer is in. */
struct Composition {
	/*! The camera that shows it. */
	std::optional<CompositionLayer> camera;
	double distanceToImagePlane{100};
	A_short imageWidth{40};
	A_short imageHeight{30};
	/*! Where the effect's layer starts, in seconds. */
	double layerStart{0};
	/*! The other layers, from the top of the timeline. The effect's own layer is below them. */
	std::vector<CompositionLayer> layers;
	AEGP_ColorVal background{1, 0, 0, 0};
	/*! Where a plug-in put the time marker, in seconds. */
	std::optional<double> timeMarker;
};

/*! An effect as a project file keeps it: the sequence data, and the values by their disk IDs. */
struct Project {
	struct Saved {
		PF_ParamDef def{};
		Bytes arbitrary;
	};
	Bytes sequence;
	std::map<A_long, Saved> values;
};

class Scene;

/*! A plug-in the host has set up. */
class Plugin {
public:
	explicit Plugin(EntryPoint entry, Options options = {});
	~Plugin();
	Plugin(const Plugin&) = delete;
	Plugin& operator=(const Plugin&) = delete;

	/*! Global setup and the parameters. Returns the first error. */
	PF_Err setUp();
	/*! Global setdown. The destructor calls it when the test did not. */
	PF_Err tearDown();
	/*! The GPU device. Returns whether the effect accepts it. */
	bool setUpGpu();
	void tearDownGpu();

	/*! Sends a command without an effect. */
	PF_Err send(PF_Cmd command, void* extra = nullptr);

	std::vector<PF_ParamDef> params;       /*!< As the effect declared them. The first is the input. */
	std::deque<std::string> paramTexts;    /*!< The menus and labels of the parameters. `params` points at them. */
	PF_OutFlags flags{0};
	PF_OutFlags2 flags2{0};
	A_u_long version{0};
	std::string message;                   /*!< The last message for the user. */
	std::string optionsName;               /*!< The name the effect gave its Options button. */
	PF_OutFlags lastFlags{0};              /*!< The flags of the last command. */
	void* gpuData{nullptr};
	PF_CustomEventFlags panelEvents{0};    /*!< The panels whose events the effect asked for. */

	const Options& options() const noexcept { return options_; }
	std::int32_t call(PF_Cmd command, PF_InData& in, PF_OutData& out, PF_ParamDef** definitions, void* extra, PF_LayerDef* output = nullptr) const;

private:
	EntryPoint entry_;
	Options options_;
	bool isSetUp_{false};
};

/*! Adobe states a point in the pixels of the render: a frame of half the size halves it. The header says
    so of every parameter with a width and a height. */
void scalePoint(PF_ParamDef& def, int downsampleX, int downsampleY) noexcept;

/*! An effect's state that a render reads: parameter values, layers, and sequence data. */
class Scene {
public:
	explicit Scene(const Plugin& plugin) : plugin_(plugin) {}
	~Scene();
	Scene(const Scene&) = delete;
	Scene& operator=(const Scene&) = delete;

	const Plugin& plugin() const noexcept { return plugin_; }
	/*! Renders a frame. Several threads can render one scene. */
	Rendered render(const RenderSettings& settings = {}) const;
	/*! Puts the value at a time into a definition. The host owns the arbitrary value in it. */
	PF_Err valueAt(int index, double seconds, PF_ParamDef& out) const;
	/*! Frees what `valueAt` made. */
	void release(PF_ParamDef& def) const;

	std::vector<PF_ParamDef> values;
	/*! Values that change over time. They replace the ones above. */
	std::map<int, std::function<void(double seconds, PF_ParamDef& def)>> animated;
	/*! A second keyframe of an arbitrary parameter at one second. The first is at zero. */
	std::map<int, PF_ArbitraryH> secondKeys;
	/*! The exact colors of the color parameters. */
	std::map<int, PF_PixelFloat> colors;
	std::map<int, Picture> layers;
	/*! The layer's masks by their path ID. */
	std::map<PF_PathID, Mask> masks;
	Composition composition;
	/*! The keyframes of a parameter, in seconds. */
	std::map<int, std::vector<double>> keys;
	A_long number{0};  /*!< The applied effect. Its copies have the same one. */
	PF_Handle sequence{nullptr};
	PF_Handle flatSequence{nullptr};

private:
	const Plugin& plugin_;
};

/*! An effect on a layer, as the user interface holds it. One thread uses it. */
class AppliedEffect {
public:
	/*! Applies the effect to a layer. */
	AppliedEffect(const Plugin& plugin, Picture layer);
	/*! Opens a saved effect. */
	AppliedEffect(const Plugin& plugin, Picture layer, const Bytes& saved);
	/*! Opens a project. A parameter it lacks starts as Adobe's flag for old projects says. */
	AppliedEffect(const Plugin& plugin, Picture layer, const Project& project);
	~AppliedEffect();
	AppliedEffect(const AppliedEffect&) = delete;
	AppliedEffect& operator=(const AppliedEffect&) = delete;

	/*! The sequence data as a project file keeps it, without disturbing the effect. */
	Bytes save();
	/*! The effect as a project file keeps it. */
	Project project();
	/*! The older way to save, which replaces the effect's data. The effect is then set up again. */
	Bytes flatten();
	/*! The user changes a parameter. */
	PF_Err change(int index, const std::function<void(PF_ParamDef&)>& edit = {});
	/*! The host refreshes the Effect Controls panel. */
	PF_Err updateUI();
	/*! Sends another command with this effect's data. */
	PF_Err send(PF_Cmd command, void* extra = nullptr);
	/*! A copy of the parameters and layers, without sequence data. */
	std::shared_ptr<Scene> values() const;
	/*! A copy for After Effects' render threads. */
	std::shared_ptr<const Scene> scene();
	Rendered render(const RenderSettings& settings = {}) { return scene()->render(settings); }

	Scene state;
	std::string message;
	PF_OutFlags lastFlags{0};
	PF_OutFlags2 lastFlags2{0};
	std::set<int> changedParams;       /*!< The parameters the last command changed. */
	PF_RationalScale pixelAspect{1, 1};
	A_long time{0};
	/*! The frames the effect rendered in a command, in seconds. */
	std::vector<double> layerFrames;
	/*! The titles of the progress windows. */
	std::vector<std::string> progressTitles;
	/*! The user cancels the progress window at this update, counted from 0. */
	int cancelProgressAt{-1};
	int renderCopies{0};              /*!< How often the render threads got new sequence data. */
	std::map<int, PF_ParamDef> shown;  /*!< What the effect changed in the panel. */
	std::map<int, std::string> entries;  /*!< The entries the effect gave a popup, as Adobe's one text. */
	std::set<int> hidden;              /*!< The parameters whose stream is hidden. */
	/*! The keyframes after a change by the effect: a parameter, a second, and the value. */
	std::map<int, std::map<double, AEGP_StreamVal2>> keyframes;
	/*! The color the user picks in the color picker. Nothing cancels it. */
	std::optional<PF_PixelFloat> picked;
	/*! The color the color picker started with. */
	std::optional<PF_PixelFloat> pickerStart;
	int undoGroups{0};                 /*!< The steps of the Undo command the effect made. */
	std::vector<std::string> scripts;  /*!< The scripts the effect ran. Each one answers "word". */

private:
	const Plugin& plugin_;
	bool renderDataIsOld_{true};
	Bytes renderData_;
};

/*! An arbitrary value's operations, through the callbacks of the plug-in. */
class Arbitrary {
public:
	Arbitrary(const Plugin& plugin, int index);

	PF_ArbitraryH make() const;
	PF_ArbitraryH copy(PF_ArbitraryH source) const;
	PF_ArbitraryH interpolate(PF_ArbitraryH left, PF_ArbitraryH right, double t) const;
	Bytes flatten(PF_ArbitraryH value) const;
	PF_ArbitraryH unflatten(const Bytes& bytes) const;
	PF_ArbCompareResult compare(PF_ArbitraryH a, PF_ArbitraryH b) const;
	std::string print(PF_ArbitraryH value) const;
	/*! Null when the plug-in refuses the text. */
	PF_ArbitraryH scan(const std::string& text) const;
	void dispose(PF_ArbitraryH value) const;
	/*! Sends a callback as it is and returns the plug-in's answer. */
	PF_Err send(PF_ArbParamsExtra& extra) const;

private:
	const Plugin& plugin_;
	A_short id_;
};

/*! A plug-in's bundle, loaded as the system loads it. It stays loaded. */
struct Bundle {
	explicit Bundle(const std::filesystem::path& bundle);
	std::filesystem::path resource;
	void* library{nullptr};
	void* symbol(const std::string& name) const;
};

}  // namespace minihost
