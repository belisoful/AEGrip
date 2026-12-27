include(FetchContent)

FetchContent_Declare(nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(JSON_BuildTests OFF CACHE INTERNAL "")
set(JSON_Install OFF CACHE INTERNAL "")
FetchContent_MakeAvailable(nlohmann_json)

# The layers of Docs/Layering.md. An include that points up fails the build.
file(GLOB_RECURSE _layered_files CONFIGURE_DEPENDS
  "${PROJECT_SOURCE_DIR}/include/aegrip/*.hpp" "${PROJECT_SOURCE_DIR}/src/*.hpp"
  "${PROJECT_SOURCE_DIR}/src/*.cpp" "${PROJECT_SOURCE_DIR}/src/*.mm")
set(_layers_stamp "${CMAKE_CURRENT_BINARY_DIR}/layers.stamp")
add_custom_command(OUTPUT "${_layers_stamp}"
  COMMAND ${CMAKE_COMMAND} "-DAEGRIP_ROOT=${PROJECT_SOURCE_DIR}" "-DAEGRIP_STAMP=${_layers_stamp}" -P "${PROJECT_SOURCE_DIR}/cmake/AEGripCheckLayers.cmake"
  DEPENDS ${_layered_files} "${PROJECT_SOURCE_DIR}/cmake/AEGripCheckLayers.cmake" "${PROJECT_SOURCE_DIR}/cmake/AEGripLayers.cmake"
  COMMENT "Checking the layers of Docs/Layering.md"
  VERBATIM)
add_custom_target(aegrip_layers DEPENDS "${_layers_stamp}")

# ---- aegrip_tools: no host model, no effect model, no Adobe include ----------------------------------

add_library(aegrip_tools STATIC
  core/Codec.cpp
  core/ColorGamut.cpp
  core/Curve.cpp
  core/Digest.cpp
  core/Error.cpp
  core/FlatType.cpp
  core/Gradient.cpp
  core/Image.cpp
  core/JsonValue.cpp
  core/KernelCatalog.cpp
  core/KernelGeometry.cpp
  core/KernelLayout.cpp
  core/KernelMetadata.cpp
  core/KernelTile.cpp
  core/KernelValues.cpp
  core/Overlay.cpp
  core/OverlayPath.cpp
  core/OverlayPoint.cpp
  core/ParameterType.cpp
  core/Path.cpp
  core/Plist.cpp
  core/Rules.cpp
  core/SharedCache.cpp
  core/StringTable.cpp
  core/Timecode.cpp
  core/Transform2D.cpp
  core/Types.cpp
  core/Uuid.cpp
  core/Value.cpp)
add_library(AEGrip::tools ALIAS aegrip_tools)
add_dependencies(aegrip_tools aegrip_layers)
target_include_directories(aegrip_tools PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(aegrip_tools PUBLIC AEGrip::options PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(aegrip_tools PUBLIC cxx_std_20)
find_package(Threads REQUIRED)
target_link_libraries(aegrip_tools PUBLIC Threads::Threads)
if(APPLE)
  target_link_libraries(aegrip_tools PUBLIC "-framework CoreFoundation")
endif()

# ---- aegrip_kernels: the kernel engine and the CPU backend over the Slang C++ prelude ---------------

add_library(aegrip_kernels STATIC
  gpu/CpuKernelBackend.cpp
  gpu/KernelBuilds.cpp
  gpu/KernelColor.cpp
  gpu/KernelCpu.cpp
  gpu/KernelEngine.cpp)
add_library(AEGrip::kernels ALIAS aegrip_kernels)
target_link_libraries(aegrip_kernels PUBLIC AEGrip::tools)
target_include_directories(aegrip_kernels SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/slang-prelude")
# The conversion of color and channel order that the engine runs around a kernel.
aegrip_add_kernels(TARGET aegrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripColorConvert.slang" ENTRY gripColorConvert)

# ---- aegrip_gpu_metal: the Metal backend over metal-cpp ----------------------------------------------
# One static library holds metal-cpp's implementation, so a binary links it once.

if(APPLE)
  add_library(aegrip_metal_cpp INTERFACE)
  add_library(AEGrip::metal_cpp ALIAS aegrip_metal_cpp)
  target_include_directories(aegrip_metal_cpp SYSTEM INTERFACE "${PROJECT_SOURCE_DIR}/external/metal-cpp")
  target_link_libraries(aegrip_metal_cpp INTERFACE "-framework Metal" "-framework Foundation")

  add_library(aegrip_gpu_metal STATIC
    gpu/MetalBackend.cpp
    gpu/MetalCppImpl.cpp
    gpu/MetalKernelBackend.cpp)
  add_library(AEGrip::gpu_metal ALIAS aegrip_gpu_metal)
  target_link_libraries(aegrip_gpu_metal PUBLIC AEGrip::kernels PRIVATE AEGrip::metal_cpp)
  target_compile_definitions(aegrip_gpu_metal PUBLIC AEGRIP_HAS_METAL=1)
endif()

# ---- aegrip_ae: the native API. Only the bridge, a later target, includes Adobe's headers ------------

add_library(aegrip_ae STATIC
  ae/effect/Command.cpp
  ae/effect/Effect.cpp
  ae/effect/EffectDescriptor.cpp
  ae/effect/FrameKernel.cpp
  ae/effect/HostTime.cpp
  ae/effect/Instance.cpp
  ae/effect/ParamEdit.cpp
  ae/effect/Parameters.cpp
  ae/effect/PreRender.cpp
  ae/effect/RenderFrame.cpp
  ae/effect/RenderSnapshot.cpp
  ae/host/HostProfile.cpp
  ae/host/Quirks.cpp
  ae/ui/ControlSession.cpp
  ae/ui/EffectControl.cpp)
add_library(AEGrip::ae ALIAS aegrip_ae)
target_link_libraries(aegrip_ae PUBLIC AEGrip::kernels)

# ---- aegrip_bridge: Adobe's entry point. The one library that includes Adobe's headers ---------------

if(TARGET AEGrip::ae_sdk)
  add_library(aegrip_bridge STATIC
    ae/bridge/ArbitraryData.cpp
    ae/bridge/Drawbot.cpp
    ae/bridge/EntryPoint.cpp
    ae/bridge/Events.cpp
    ae/bridge/Flags.cpp
    ae/bridge/GpuFilter.cpp
    ae/bridge/Host.cpp
    ae/bridge/HostThreads.cpp
    ae/bridge/Params.cpp
    ae/bridge/SequenceData.cpp
    ae/bridge/SharedSequence.cpp
    ae/bridge/SmartRender.cpp
    ae/bridge/SoftwareRender.cpp)
  add_library(AEGrip::bridge ALIAS aegrip_bridge)
  target_link_libraries(aegrip_bridge PUBLIC AEGrip::ae AEGrip::ae_sdk)
  if(TARGET AEGrip::gpu_metal)
    target_link_libraries(aegrip_bridge PUBLIC AEGrip::gpu_metal)
  endif()
endif()
