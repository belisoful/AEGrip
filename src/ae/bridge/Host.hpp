// SPDX-License-Identifier: MIT
// Copyright © 2026 Belisoful
/*!
	@file  Host.hpp
	@brief What every part of the bridge needs from the host: errors, suites, handles, and a log.
*/
#pragma once

#include <aegrip/core/Error.hpp>
#include <aegrip/ae/host/SystemServices.hpp>
#include <aegrip/core/Services.hpp>
#include <aegrip/raw/Premiere.hpp>

#include <cstddef>
#include <string_view>
#include <vector>

AEGRIP_NAMESPACE_BEGIN

namespace bridge {

// ---- errors -----------------------------------------------------------------------------------------

/*! The error of a host's function, or none for its success. A cancelled render stays one. */
Error hostError(PF_Err code, const char* function);
/*! What the entry point returns for an error. */
PF_Err codeOf(const Error& error) noexcept;
/*! The error of the exception in flight. */
Error caught() noexcept;
/*! Throws the error of a host's function. */
inline void require(PF_Err code, const char* function)
{
	if (code != PF_Err_NONE) {
		throw AEGripException(hostError(code, function));
	}
}

// ---- suites -----------------------------------------------------------------------------------------

struct SuiteName {
	const char* name;
	int version;
};

/*! The name and the version of a suite's type. The versions are the ones After Effects 22.0 and
    Premiere Pro 22.0 have. */
template <typename T>
inline constexpr SuiteName kSuiteName{nullptr, 0};
template <>
inline constexpr SuiteName kSuiteName<PF_WorldSuite2>{kPFWorldSuite, kPFWorldSuiteVersion2};
template <>
inline constexpr SuiteName kSuiteName<PF_Iterate8Suite2>{kPFIterate8Suite, kPFIterate8SuiteVersion2};
template <>
inline constexpr SuiteName kSuiteName<PF_ColorParamSuite1>{kPFColorParamSuite, kPFColorParamSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_PointParamSuite1>{kPFPointParamSuite, kPFPointParamSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_AngleParamSuite1>{kPFAngleParamSuite, kPFAngleParamSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_ParamUtilsSuite3>{kPFParamUtilsSuite, kPFParamUtilsSuiteVersion3};
template <>
inline constexpr SuiteName kSuiteName<PF_EffectUISuite1>{kPFEffectUISuite, kPFEffectUISuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_PathQuerySuite1>{kPFPathQuerySuite, kPFPathQuerySuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_PathDataSuite1>{kPFPathDataSuite, kPFPathDataSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_EffectSequenceDataSuite1>{kPFEffectSequenceDataSuite, kPFEffectSequenceDataSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_GPUDeviceSuite1>{kPFGPUDeviceSuite, kPFGPUDeviceSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<AEGP_UtilitySuite6>{kAEGPUtilitySuite, kAEGPUtilitySuiteVersion6};
template <>
inline constexpr SuiteName kSuiteName<AEGP_PFInterfaceSuite1>{kAEGPPFInterfaceSuite, kAEGPPFInterfaceSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<AEGP_EffectSuite4>{kAEGPEffectSuite, kAEGPEffectSuiteVersion4};
template <>
inline constexpr SuiteName kSuiteName<AEGP_StreamSuite5>{kAEGPStreamSuite, kAEGPStreamSuiteVersion5};
template <>
inline constexpr SuiteName kSuiteName<AEGP_KeyframeSuite4>{kAEGPKeyframeSuite, kAEGPKeyframeSuiteVersion4};
template <>
inline constexpr SuiteName kSuiteName<AEGP_DynamicStreamSuite4>{kAEGPDynamicStreamSuite, kAEGPDynamicStreamSuiteVersion4};
template <>
inline constexpr SuiteName kSuiteName<AEGP_LayerRenderOptionsSuite2>{kAEGPLayerRenderOptionsSuite, kAEGPLayerRenderOptionsSuiteVersion2};
template <>
inline constexpr SuiteName kSuiteName<AEGP_RenderSuite5>{kAEGPRenderSuite, kAEGPRenderSuiteVersion5};
template <>
inline constexpr SuiteName kSuiteName<AEGP_WorldSuite3>{kAEGPWorldSuite, kAEGPWorldSuiteVersion3};
template <>
inline constexpr SuiteName kSuiteName<AEGP_LayerSuite8>{kAEGPLayerSuite, kAEGPLayerSuiteVersion8};
template <>
inline constexpr SuiteName kSuiteName<AEGP_LightSuite2>{kAEGPLightSuite, kAEGPLightSuiteVersion2};
template <>
inline constexpr SuiteName kSuiteName<AEGP_CompSuite10>{kAEGPCompSuite, kAEGPCompSuiteVersion10};
template <>
inline constexpr SuiteName kSuiteName<AEGP_ItemSuite8>{kAEGPItemSuite, kAEGPItemSuiteVersion8};
/*! The first version with a progress window. */
template <>
inline constexpr SuiteName kSuiteName<PFAppSuite6>{kPFAppSuite, kPFAppSuiteVersion6};
/*! The oldest version that redraws a part of a panel, which Adobe's own samples use. */
template <>
inline constexpr SuiteName kSuiteName<PFAppSuite4>{kPFAppSuite, kPFAppSuiteVersion4};
/*! Version 2 adds asynchronous renders only, and Premiere Pro lacks it (Q-PPRO-005). */
template <>
inline constexpr SuiteName kSuiteName<PF_EffectCustomUISuite1>{kPFEffectCustomUISuite, kPFEffectCustomUISuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_EffectCustomUIOverlayThemeSuite1>{kPFEffectCustomUIOverlayThemeSuite, kPFEffectCustomUIOverlayThemeSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<DRAWBOT_DrawbotSuite1>{kDRAWBOT_DrawSuite, kDRAWBOT_DrawSuite_Version1};
template <>
inline constexpr SuiteName kSuiteName<DRAWBOT_SupplierSuite1>{kDRAWBOT_SupplierSuite, kDRAWBOT_SupplierSuite_Version1};
template <>
inline constexpr SuiteName kSuiteName<DRAWBOT_SurfaceSuite2>{kDRAWBOT_SurfaceSuite, kDRAWBOT_SurfaceSuite_Version2};
template <>
inline constexpr SuiteName kSuiteName<DRAWBOT_PathSuite1>{kDRAWBOT_PathSuite, kDRAWBOT_PathSuite_Version1};
template <>
inline constexpr SuiteName kSuiteName<DRAWBOT_PenSuite1>{kDRAWBOT_PenSuite, kDRAWBOT_PenSuite_Version1};
template <>
inline constexpr SuiteName kSuiteName<PF_PixelFormatSuite1>{kPFPixelFormatSuite, kPFPixelFormatSuiteVersion1};
template <>
inline constexpr SuiteName kSuiteName<PF_UtilitySuite4>{kPFUtilitySuite, kPFUtilitySuiteVersion4};
/*! Later versions only add functions at the end. */
template <>
inline constexpr SuiteName kSuiteName<PF_UtilitySuite>{kPFUtilitySuite, kPFUtilitySuiteVersion9};
#if defined(AEGRIP_HAS_PPRO_SDK)
template <>
inline constexpr SuiteName kSuiteName<PrSDKOpaqueEffectDataSuite>{kPrSDKOpaqueEffectDataSuite, kPrSDKOpaqueEffectDataSuiteVersion2};
template <>
inline constexpr SuiteName kSuiteName<PrSDKGPUDeviceSuite>{kPrSDKGPUDeviceSuite, kPrSDKGPUDeviceSuiteVersion};
template <>
inline constexpr SuiteName kSuiteName<PrSDKPPixSuite>{kPrSDKPPixSuite, kPrSDKPPixSuiteVersion};
template <>
inline constexpr SuiteName kSuiteName<PrSDKStringSuite>{kPrSDKStringSuite, kPrSDKStringSuiteVersion};
template <>
inline constexpr SuiteName kSuiteName<PrSDKTimeSuite>{kPrSDKTimeSuite, kPrSDKTimeSuiteVersion};
template <>
inline constexpr SuiteName kSuiteName<PrSDKMemoryManagerSuite>{kPrSDKMemoryManagerSuite, kPrSDKMemoryManagerSuiteVersion};
/*! A later version of this suite only adds functions at its end, and AEGrip calls the first ones. */
template <>
inline constexpr SuiteName kSuiteName<PrSDKVideoSegmentSuite>{kPrSDKVideoSegmentSuite, kPrSDKVideoSegmentSuiteVersion4};
#endif

/*! A suite, held while the object lives. A host that lacks it gives an empty one. */
template <typename T>
class Suite {
public:
	explicit Suite(const PF_InData& in) noexcept : Suite(in.pica_basicP) {}
	explicit Suite(SPBasicSuite* basic) noexcept : basic_(basic)
	{
		static_assert(kSuiteName<T>.name != nullptr, "the suite has no entry in kSuiteName");
		const void* found = nullptr;
		if (basic_ != nullptr && basic_->AcquireSuite(kSuiteName<T>.name, kSuiteName<T>.version, &found) == 0) {
			suite_ = static_cast<const T*>(found);
		}
	}
	~Suite()
	{
		if (suite_ != nullptr) {
			basic_->ReleaseSuite(kSuiteName<T>.name, kSuiteName<T>.version);
		}
	}
	Suite(const Suite&) = delete;
	Suite& operator=(const Suite&) = delete;

	explicit operator bool() const noexcept { return suite_ != nullptr; }
	const T* operator->() const noexcept { return suite_; }
	/*! The suite, or an error that names it. */
	const T& required() const
	{
		if (suite_ == nullptr) {
			throw AEGripException(Error::make(ErrorCode::MissingHostFeature, "This application lacks a function the effect needs.", "a suite is missing").with("suite", kSuiteName<T>.name));
		}
		return *suite_;
	}

private:
	SPBasicSuite* basic_;
	const T* suite_{nullptr};
};

// ---- handles ----------------------------------------------------------------------------------------

/*! The memory of a host's handle, locked while the object lives. */
class LockedHandle {
public:
	LockedHandle(const PF_InData& in, PF_Handle handle) noexcept : utils_(*in.utils), handle_(handle)
	{
		if (handle_ != nullptr) {
			memory_ = utils_.host_lock_handle(handle_);
			size_ = memory_ == nullptr ? 0 : static_cast<std::size_t>(utils_.host_get_handle_size(handle_));
		}
	}
	~LockedHandle()
	{
		if (handle_ != nullptr) {
			utils_.host_unlock_handle(handle_);
		}
	}
	LockedHandle(const LockedHandle&) = delete;
	LockedHandle& operator=(const LockedHandle&) = delete;

	void* data() const noexcept { return memory_; }
	std::size_t size() const noexcept { return size_; }

private:
	const _PF_UtilCallbacks& utils_;
	PF_Handle handle_;
	void* memory_{nullptr};
	std::size_t size_{0};
};

/*! A new handle with a copy of some bytes. Throws when the host has no memory. */
PF_Handle newHandle(const PF_InData& in, const void* bytes, std::size_t size);
inline void disposeHandle(const PF_InData& in, PF_Handle handle) noexcept
{
	if (handle != nullptr) {
		in.utils->host_dispose_handle(handle);
	}
}

/*! Copies a text into a fixed array of the host and cuts it at the start of a character. */
void copyText(std::string_view text, char* out, std::size_t capacity) noexcept;

/*! The text as Drawbot and the dialogs take it: UTF-16 with a zero at the end. A broken character gives
    U+FFFD. */
std::vector<A_UTF16Char> toUtf16(std::string_view utf8);

}  // namespace bridge

AEGRIP_NAMESPACE_END
