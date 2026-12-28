// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Premiere.hpp
	@brief The mini host as Premiere Pro: whole frames in one render command, copies that share their
	       sequence data, and a GPU filter with an entry of its own.

	It follows Adobe's headers and guide. Where they leave a question open, this host takes the answer
	AEGrip expects, and a test proves only what AEGrip does with it. `Docs/Plan.md` lists these questions
	for the live tests.
*/
#pragma once

#include "AfterEffects.hpp"

#include <aegrip/raw/Premiere.hpp>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace minihost::premiere {

/*! The options that make a `Plugin` run in Premiere Pro. */
Options options(std::set<std::string> missingSuites = {});

/*! How one frame is rendered in software. */
struct FrameSettings {
	PrPixelFormat format{PrPixelFormat_BGRA_4444_32f};
	int downsample{1};
	A_long time{0};
	A_long timeStep{1001};
	A_u_long timeScale{24000};
	/*! A field gives a world of half the height in a native format. */
	PF_Field field{PF_Field_FRAME};
	/*! The rows run backward in memory. */
	bool negativeRows{false};
	int cancelAfter{-1};
};

/*! A copy of an effect for a render thread. Its own sequence data starts empty. */
std::shared_ptr<const Scene> renderCopy(const AppliedEffect& effect);
/*! Renders a frame with a copy. One thread uses a copy at a time, as the host's critical section has
    it. */
Rendered render(const Scene& copy, const FrameSettings& settings = {});

/*! The ticks of a second. */
inline constexpr PrTime kTicks = 254016000000;

/*! The clip that every effect is on. */
struct Clip {
	std::string name{"Harbor"};
	std::string fileName{"A001_C002.mov"};
	double speed{1};
	int start{10};
	int duration{240};
	int trackStart{100};
	int mediaFrame{86410};
	PF_TimeDisplay display{PF_TimeDisplay_24};
	PrTime ticksPerFrame{10584000000};  /*!< 24 frames a second. */
	PrTime sequenceTime{0};
	/*! The host has no file and no frame rate, as for a color matte. */
	bool synthetic{false};
};
void setClip(Clip clip);
/*! Whether the plug-in stated that its pictures depend on the clip's name. */
bool dependsOnClipName();
/*! The strings the plug-in got and did not dispose. */
std::size_t liveStrings();

/*! How many effects have shared data now. */
std::size_t sharedData();
/*! The pixel formats the plug-in stated, in its order. */
std::vector<PrPixelFormat> statedFormats();

#if defined(AEGRIP_HAS_PPRO_SDK) && defined(AEGRIP_HAS_METAL)

using FilterEntry = std::function<std::int32_t(std::uint32_t, std::int32_t*, std::int32_t, void*, void*, void*)>;

/*! What the host does in another way than usual. */
struct GpuFaults {
	bool noNumber{false};          /*!< The node states no number of the effect. */
	bool oneParameterMore{false};
	bool weakDevice{false};
	bool otherFramework{false};
	bool noOtherFrames{false};     /*!< The render gets the current frame alone. */
	bool noNewFrames{false};       /*!< The device's memory is full. */
};

struct GpuSettings {
	bool half{false};              /*!< 16-bit frames. */
	int downsample{1};
	PrTime time{0};                /*!< In the host's ticks, from the start of the clip. */
	PrTime ticksPerFrame{0};       /*!< 0 for 24 frames a second. */
	PrTime clipStart{0};           /*!< Where the clip starts in the sequence. */
	prFieldType fieldOrder{prFieldsNone};
	/*! The host ignores it for a sequence without fields. */
	pmFieldDisplay field{pmFieldDisplay_ShowFirstField};
};

/*! The filter's functions, from the start of the host to its end. */
class GpuFilter {
public:
	explicit GpuFilter(FilterEntry entry);
	~GpuFilter();
	GpuFilter(const GpuFilter&) = delete;
	GpuFilter& operator=(const GpuFilter&) = delete;

	prSuiteError started{suiteError_NoError};
	PrGPUFilter functions{};
	PrGPUFilterInfo info{};
	GpuFaults faults;

private:
	FilterEntry entry_;
};

/*! An instance of the filter for one set of parameters. Several threads can render with it. */
class GpuInstance {
public:
	GpuInstance(const GpuFilter& filter, std::shared_ptr<const Scene> scene);
	~GpuInstance();
	GpuInstance(const GpuInstance&) = delete;
	GpuInstance& operator=(const GpuInstance&) = delete;

	/*! What the filter answered. After an error the host renders in software. */
	prSuiteError created{suiteError_NoError};
	/*! The times at which the filter read a parameter, in seconds. */
	std::vector<double> parameterTimes() const;
	/*! `checkouts` states the other frames: the track as the index, and the sequence time. */
	Rendered render(const GpuSettings& settings = {}) const;

	static void addSuites(SuiteTable& suites);

private:
	struct Node;
	const GpuFilter& filter_;
	std::unique_ptr<Node> node_;
	mutable PrGPUFilterInstance instance_{};
};

#endif

}  // namespace minihost::premiere
