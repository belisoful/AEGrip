// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  CoreNames.hpp
	@brief The names of the tools that an effect in OfxGrip's model uses, in the adapter's namespace.

	Introduced in AEGrip 0.1.0. OfxGrip has one namespace. With these names an effect that says
	`using namespace ofxgrip` says `using namespace aegrip::ofxgrip` here, and its code stays as it is.
	The native layer's names stay out, because several of them are also OfxGrip's.
*/
#pragma once

#include <aegrip/adapters/ofxgrip/Namespace.hpp>

#include <aegrip/ae/effect/Priority.hpp>
#include <aegrip/ae/host/HostProfile.hpp>
#include <aegrip/core/CustomInterpolation.hpp>
#include <aegrip/core/Error.hpp>
#include <aegrip/core/Image.hpp>
#include <aegrip/core/KernelCatalog.hpp>
#include <aegrip/core/KernelValues.hpp>
#include <aegrip/core/Overlay.hpp>
#include <aegrip/core/Services.hpp>
#include <aegrip/core/Transform2D.hpp>
#include <aegrip/core/Value.hpp>
#include <aegrip/core/Watermark.hpp>
#include <aegrip/gpu/KernelCpu.hpp>
#include <aegrip/gpu/KernelEngine.hpp>
#include <aegrip/gpu/PixelStage.hpp>
#include <aegrip/gpu/ResampleStage.hpp>

AEGRIP_OFXGRIP_NAMESPACE_BEGIN

using aegrip::AEGripException;
using aegrip::AngleDialPart;
using aegrip::BitDepth;
using aegrip::BoxCornerPart;
using aegrip::BoxPart;
using aegrip::Bytes;
using aegrip::ChangeReason;
using aegrip::CirclePart;
using aegrip::CircleRadiusHandlePart;
using aegrip::Components;
using aegrip::CurvePart;
using aegrip::DrawKit;
using aegrip::EffectKind;
using aegrip::Error;
using aegrip::ErrorCode;
using aegrip::FeedbackService;
using aegrip::Field;
using aegrip::FrameRange;
using aegrip::GpuApi;
using aegrip::GpuImage;
using aegrip::HostProfile;
using aegrip::HudPart;
using aegrip::ImageBuffer;
using aegrip::ImageDesc;
using aegrip::ImageView;
using aegrip::KernelDispatch;
using aegrip::KernelImage;
using aegrip::KernelRecord;
using aegrip::KernelValueMap;
using aegrip::LinePart;
using aegrip::LogLevel;
using aegrip::LogService;
using aegrip::MessageKind;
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
using aegrip::PathData;
using aegrip::PathService;
using aegrip::PersistenceService;
using aegrip::PixelOperation;
using aegrip::PixelStage;
using aegrip::Point2D;
using aegrip::Point3D;
using aegrip::PointHandlePart;
using aegrip::PolylinePart;
using aegrip::Premultiplication;
using aegrip::RecordingDrawKit;
using aegrip::RectCorner;
using aegrip::RectCornerPart;
using aegrip::RectD;
using aegrip::RectI;
using aegrip::RectPart;
using aegrip::ResampleFilter;
using aegrip::ResampleStage;
using aegrip::RGB;
using aegrip::RGBA;
using aegrip::RotationHandlePart;
using aegrip::ThreadingService;
using aegrip::ThreadSafety;
using aegrip::Time;
using aegrip::TimeService;
using aegrip::Transform2D;
using aegrip::Value;
using aegrip::WatermarkConfiguration;
using aegrip::addTrackerRegionParts;
using aegrip::boxParts;
using aegrip::circleParts;
using aegrip::drawRamp;
using aegrip::kernelRecordFor;
using aegrip::lineParts;
using aegrip::polylineParts;
using aegrip::rectParts;
using aegrip::setKernelValue;
using aegrip::trackerRegionParts;

AEGRIP_OFXGRIP_NAMESPACE_END
