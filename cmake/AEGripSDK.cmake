# The After Effects SDK, which Adobe gives out and AEGrip does not hold.
#
# AEGRIP_AE_SDK names the SDK's folder, the one that holds Examples/. The bridge, the plug-ins, and the
# mini host need it. Without one, the build leaves them out and builds everything else.

set(_aegrip_ae_sdk_default "")
if(APPLE AND EXISTS "${CMAKE_CURRENT_LIST_DIR}/../local/AfterEffectsSDK-2/Examples/Headers/AE_Effect.h")
  get_filename_component(_aegrip_ae_sdk_default "${CMAKE_CURRENT_LIST_DIR}/../local/AfterEffectsSDK-2" ABSOLUTE)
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

add_library(aegrip_ae_sdk INTERFACE)
add_library(AEGrip::ae_sdk ALIAS aegrip_ae_sdk)
target_include_directories(aegrip_ae_sdk SYSTEM INTERFACE
  "${AEGRIP_AE_SDK_EXAMPLES}/Headers" "${AEGRIP_AE_SDK_EXAMPLES}/Headers/SP" "${AEGRIP_AE_SDK_EXAMPLES}/Util")
