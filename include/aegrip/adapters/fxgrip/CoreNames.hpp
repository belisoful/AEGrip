// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CoreNames.hpp
	@brief The names of the tools, in the FxGrip adapter's namespace.

	Introduced in AEGrip 0.1.0. An effect says `using namespace aegrip::fxgrip` and has the names of an
	FxGrip effect: the adapter's and the tools'. The native layer's names stay out, because several of them,
	such as `Effect` and `RenderSnapshot`, are also the adapter's.
*/
#pragma once

#include <aegrip/adapters/fxgrip/Namespace.hpp>

#include <aegrip/ae/features/AboutMenu.hpp>
#include <aegrip/ae/features/Analysis.hpp>
#include <aegrip/ae/features/InstanceObjects.hpp>
#include <aegrip/ae/features/LicensingSpec.hpp>
#include <aegrip/ae/features/SimulationBake.hpp>
#include <aegrip/ae/host/HostProfile.hpp>
#include <aegrip/core/Curve.hpp>
#include <aegrip/core/Error.hpp>
#include <aegrip/core/FrameData.hpp>
#include <aegrip/core/Gradient.hpp>
#include <aegrip/core/Histogram.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/InstanceWindow.hpp>
#include <aegrip/core/KernelMetadata.hpp>
#include <aegrip/core/KernelValues.hpp>
#include <aegrip/core/LicensingSeam.hpp>
#include <aegrip/core/ObjectTrackerData.hpp>
#include <aegrip/core/Overlay.hpp>
#include <aegrip/core/OverlayPath.hpp>
#include <aegrip/core/ParameterType.hpp>
#include <aegrip/core/Services.hpp>
#include <aegrip/core/TextImage.hpp>
#include <aegrip/core/Timecode.hpp>
#include <aegrip/core/Transform2D.hpp>
#include <aegrip/core/Types.hpp>
#include <aegrip/core/Value.hpp>
#include <aegrip/core/Watermark.hpp>
#include <aegrip/gpu/KernelCpu.hpp>
#include <aegrip/gpu/KernelEngine.hpp>
#include <aegrip/gpu/PixelStage.hpp>
#include <aegrip/gpu/ResampleStage.hpp>

AEGRIP_FXGRIP_NAMESPACE_BEGIN

using aegrip::AboutEntry;
using aegrip::AboutMenu;
using aegrip::addTrackerRegionParts;
using aegrip::AEGripException;
using aegrip::AnalysisRequest;
using aegrip::AnalysisResult;
using aegrip::AngleDialPart;
using aegrip::BitDepth;
using aegrip::BoxCornerPart;
using aegrip::BoxPart;
using aegrip::boxParts;
using aegrip::Bytes;
using aegrip::ChangeReason;
using aegrip::ChoiceOption;
using aegrip::CirclePart;
using aegrip::circleParts;
using aegrip::CircleRadiusHandlePart;
using aegrip::ClipTiming;
using aegrip::Components;
using aegrip::CurvePart;
using aegrip::CurveSet;
using aegrip::DrawKit;
using aegrip::drawRamp;
using aegrip::EffectKind;
using aegrip::EmbeddedKernel;
using aegrip::Error;
using aegrip::ErrorCode;
using aegrip::FeedbackService;
using aegrip::Field;
using aegrip::FrameData;
using aegrip::FrameRange;
using aegrip::FrameRate;
using aegrip::frameRateFor;
using aegrip::GpuApi;
using aegrip::GpuImage;
using aegrip::GradientData;
using aegrip::HistogramLevels;
using aegrip::HostProfile;
using aegrip::HudPart;
using aegrip::ImageBuffer;
using aegrip::ImageDesc;
using aegrip::ImageView;
using aegrip::InstanceWindow;
using aegrip::KernelDispatch;
using aegrip::KernelImage;
using aegrip::KernelMetadata;
using aegrip::kernelRecordFor;
using aegrip::KernelValueMap;
using aegrip::kPathPartAll;
using aegrip::LicenseStatus;
using aegrip::LicensingProvider;
using aegrip::LicensingSpec;
using aegrip::LinePart;
using aegrip::lineParts;
using aegrip::LogLevel;
using aegrip::LogService;
using aegrip::MessageKind;
using aegrip::ObjectSet;
using aegrip::ObjectTrackerData;
using aegrip::OverlayColor;
using aegrip::OverlayColorRole;
using aegrip::OverlayControl;
using aegrip::OverlayGeometry;
using aegrip::OverlayModifier;
using aegrip::OverlayModifiers;
using aegrip::OverlayParameters;
using aegrip::OverlayPart;
using aegrip::OverlayShapeOption;
using aegrip::OverlayStipple;
using aegrip::OverlayTextAlign;
using aegrip::ParameterId;
using aegrip::ParameterType;
using aegrip::PathData;
using aegrip::PathPart;
using aegrip::PathService;
using aegrip::PersistenceService;
using aegrip::PixelOperation;
using aegrip::PixelStage;
using aegrip::Point2D;
using aegrip::Point3D;
using aegrip::PointHandlePart;
using aegrip::PolylinePart;
using aegrip::polylineParts;
using aegrip::Premultiplication;
using aegrip::RecordingDrawKit;
using aegrip::RectCorner;
using aegrip::RectCornerPart;
using aegrip::RectD;
using aegrip::RectI;
using aegrip::RectPart;
using aegrip::rectParts;
using aegrip::ResampleFilter;
using aegrip::ResampleStage;
using aegrip::Result;
using aegrip::RGB;
using aegrip::RGBA;
using aegrip::RotationHandlePart;
using aegrip::setKernelValue;
using aegrip::SimulationBake;
using aegrip::StandardFrameRate;
using aegrip::standardFrameRateNames;
using aegrip::textImage;
using aegrip::TextStyle;
using aegrip::ThreadingService;
using aegrip::ThreadSafety;
using aegrip::Time;
using aegrip::TimeService;
using aegrip::trackerRegionParts;
using aegrip::Transform2D;
using aegrip::Value;
using aegrip::Version;
using aegrip::WatermarkConfiguration;
using aegrip::WindowSize;

AEGRIP_FXGRIP_NAMESPACE_END
