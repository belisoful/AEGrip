# Adobe's SDKs, which Adobe gives out and AEGrip does not hold.
#
# AEGRIP_AE_SDK names the SDK's folder, the one that holds Examples/. The bridge, the plug-ins, and the
# mini host need it. Without one, the build leaves them out and builds everything else.

set(_aegrip_ae_sdk_default "")
if(APPLE)
  get_filename_component(_aegrip_ae_sdk_local "${CMAKE_CURRENT_LIST_DIR}/../local/AfterEffectsSDK-2" ABSOLUTE)
elseif(WIN32)
  get_filename_component(_aegrip_ae_sdk_local "${CMAKE_CURRENT_LIST_DIR}/../local/AfterEffectsSDK" ABSOLUTE)
endif()
if(_aegrip_ae_sdk_local AND EXISTS "${_aegrip_ae_sdk_local}/Examples/Headers/AE_Effect.h")
  set(_aegrip_ae_sdk_default "${_aegrip_ae_sdk_local}")
endif()
set(AEGRIP_AE_SDK "${_aegrip_ae_sdk_default}" CACHE PATH "The After Effects SDK's folder; empty leaves out the bridge, the plug-ins, and the mini host")

if(NOT AEGRIP_AE_SDK)
  message(STATUS "AEGRIP_AE_SDK is empty: the bridge, the plug-ins, and the mini host are left out")
  return()
endif()
set(AEGRIP_AE_SDK_EXAMPLES "${AEGRIP_AE_SDK}/Examples")
if(NOT EXISTS "${AEGRIP_AE_SDK_EXAMPLES}/Headers/AE_Effect.h")
  message(FATAL_ERROR "AEGRIP_AE_SDK holds no Examples/Headers/AE_Effect.h: ${AEGRIP_AE_SDK}")
endif()

# A project that adds AEGrip as a subdirectory builds plug-ins too, and it does not see this variable.
set_property(GLOBAL PROPERTY AEGRIP_AE_SDK_EXAMPLES "${AEGRIP_AE_SDK_EXAMPLES}")

add_library(aegrip_ae_sdk INTERFACE)
add_library(AEGrip::ae_sdk ALIAS aegrip_ae_sdk)
target_include_directories(aegrip_ae_sdk SYSTEM INTERFACE
  "${AEGRIP_AE_SDK_EXAMPLES}/Headers" "${AEGRIP_AE_SDK_EXAMPLES}/Headers/SP" "${AEGRIP_AE_SDK_EXAMPLES}/Util")

# AEGRIP_PPRO_SDK names the Premiere Pro C++ SDK's folder, the one that holds Examples/. Premiere Pro's
# GPU filter needs it, and so does the sequence data its render threads share. Without it, an effect
# renders in Premiere Pro in software. It needs the After Effects SDK too.
set(_aegrip_ppro_sdk_default "")
if(APPLE OR WIN32)
  file(GLOB _aegrip_ppro_sdks "${CMAKE_CURRENT_LIST_DIR}/../local/Premiere Pro * C++ SDK/Examples/Headers/PrSDKGPUFilter.h")
  if(_aegrip_ppro_sdks)
    list(SORT _aegrip_ppro_sdks COMPARE NATURAL ORDER DESCENDING)
    list(GET _aegrip_ppro_sdks 0 _aegrip_ppro_sdk_default)
    get_filename_component(_aegrip_ppro_sdk_default "${_aegrip_ppro_sdk_default}/../../.." ABSOLUTE)
  endif()
endif()
set(AEGRIP_PPRO_SDK "${_aegrip_ppro_sdk_default}" CACHE PATH "The Premiere Pro C++ SDK's folder; empty leaves out Premiere Pro's GPU filter")

if(NOT AEGRIP_PPRO_SDK)
  message(STATUS "AEGRIP_PPRO_SDK is empty: Premiere Pro's GPU filter is left out")
  return()
endif()
if(NOT EXISTS "${AEGRIP_PPRO_SDK}/Examples/Headers/PrSDKGPUFilter.h")
  message(FATAL_ERROR "AEGRIP_PPRO_SDK holds no Examples/Headers/PrSDKGPUFilter.h: ${AEGRIP_PPRO_SDK}")
endif()
# Both SDKs have headers of the same names. Those of the After Effects SDK come first.
target_include_directories(aegrip_ae_sdk SYSTEM INTERFACE "${AEGRIP_PPRO_SDK}/Examples/Headers")
target_compile_definitions(aegrip_ae_sdk INTERFACE AEGRIP_HAS_PPRO_SDK=1)
