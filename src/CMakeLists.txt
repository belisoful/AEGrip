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
  core/CompressedImage.cpp
  core/Curve.cpp
  core/CurveEditor.cpp
  core/CurveSetEditor.cpp
  core/CustomInterpolation.cpp
  core/Digest.cpp
  core/Dialogs.cpp
  core/Divider.cpp
  core/Error.cpp
  core/FlatType.cpp
  core/Fmm.cpp
  core/FolderWatcher.cpp
  core/FontCatalog.cpp
  core/FrameData.cpp
  core/Gradient.cpp
  core/GradientEditor.cpp
  core/Histogram.cpp
  core/HistogramEditor.cpp
  core/Image.cpp
  core/ImageCompression.cpp
  core/ImageIOCodecs.cpp
  core/Inference.cpp
  core/InferenceDiskCache.cpp
  core/InstanceChannel.cpp
  core/InstanceWindow.cpp
  core/InteractionField.cpp
  core/JsonValue.cpp
  core/KernelCatalog.cpp
  core/KernelGeometry.cpp
  core/KernelLayout.cpp
  core/KernelMetadata.cpp
  core/KernelTile.cpp
  core/KernelValues.cpp
  core/LicensingProviders.cpp
  core/LicensingSeam.cpp
  core/LinuxCompression.cpp
  core/LiveImage.cpp
  core/MacClassNames.cpp
  core/MediaView.cpp
  core/NativeWindow.cpp
  core/Number.cpp
  core/ObjectTracker.cpp
  core/ObjectTrackerData.cpp
  core/Overlay.cpp
  core/OverlayPath.cpp
  core/OverlayPoint.cpp
  core/ParameterType.cpp
  core/ParticleEmitter.cpp
  core/ParticleInteraction.cpp
  core/ParticleSystem.cpp
  core/Path.cpp
  core/Plist.cpp
  core/Rules.cpp
  core/Scene.cpp
  core/SceneEngine.cpp
  core/SharedCache.cpp
  core/PathText.cpp
  core/SharedFile.cpp
  core/SimulationStore.cpp
  core/SpaceMath.cpp
  core/SpaceMotion.cpp
  core/StringTable.cpp
  core/TextImage.cpp
  core/Timecode.cpp
  core/TrackerOptionsEditor.cpp
  core/Transform2D.cpp
  core/Types.cpp
  core/UrlWhitelist.cpp
  core/Uuid.cpp
  core/Value.cpp
  core/ValueDictionary.cpp
  core/ViewContent.cpp
  core/Watermark.cpp
  core/WicCodecs.cpp
  core/fmm/FmmExpansion.cpp
  core/fmm/FmmKernels.cpp
  core/fmm/FmmTree.cpp)
add_library(AEGrip::tools ALIAS aegrip_tools)
add_dependencies(aegrip_tools aegrip_layers)
target_include_directories(aegrip_tools PUBLIC "${PROJECT_SOURCE_DIR}/include")
target_link_libraries(aegrip_tools PUBLIC AEGrip::options PRIVATE nlohmann_json::nlohmann_json)
target_compile_features(aegrip_tools PUBLIC cxx_std_20)
find_package(Threads REQUIRED)
target_link_libraries(aegrip_tools PUBLIC Threads::Threads)
# The physics core computes the same bits on every platform only without a fused multiply-add.
set_source_files_properties(core/SpaceMotion.cpp core/ParticleSystem.cpp core/InteractionField.cpp core/Fmm.cpp core/fmm/FmmTree.cpp core/fmm/FmmExpansion.cpp core/fmm/FmmKernels.cpp
  PROPERTIES COMPILE_OPTIONS "$<IF:$<CXX_COMPILER_ID:MSVC>,/fp:precise,-ffp-contract=off>")
if(APPLE)
  target_link_libraries(aegrip_tools PUBLIC "-framework CoreFoundation" "-framework CoreServices" "-framework CoreText" "-framework CoreGraphics" "-framework ImageIO" compression)
  # A framework class compiles into each bundle under the bundle's prefix (cmake/AEGripPlugin.cmake).
  set_property(GLOBAL PROPERTY AEGRIP_MAC_CLASS_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/mac/ContentView.mm" "${CMAKE_CURRENT_SOURCE_DIR}/mac/MediaView.mm")
  set_property(GLOBAL PROPERTY AEGRIP_MAC_CLASSES OGContentView OGMediaView)
  # The Mac side of the tools, without a class definition. It reads the tools' headers and needs none
  # of their symbols.
  add_library(aegrip_mac STATIC mac/Dialogs.mm mac/PanelWindow.mm mac/SceneKitEngine.mm mac/SceneKitInteraction.mm mac/VisionTracker.mm)
  add_library(AEGrip::mac ALIAS aegrip_mac)
  target_include_directories(aegrip_mac PRIVATE "${PROJECT_SOURCE_DIR}/include")
  target_link_libraries(aegrip_mac PRIVATE AEGrip::options)
  target_compile_features(aegrip_mac PRIVATE cxx_std_20)
  target_compile_options(aegrip_mac PRIVATE -fobjc-arc)
  target_link_libraries(aegrip_mac PUBLIC "-framework Vision" "-framework Foundation" "-framework CoreGraphics" "-framework SceneKit" "-framework Metal" "-framework AppKit")
  target_link_libraries(aegrip_tools PUBLIC aegrip_mac)
elseif(WIN32)
  target_sources(aegrip_tools PRIVATE win/ContentView.cpp win/Dialogs.cpp win/ToolWindow.cpp win/ViewDrawKit.cpp win/WindowThread.cpp)
  target_link_libraries(aegrip_tools PUBLIC advapi32 comctl32 d2d1 dwmapi dwrite gdi32 ole32 oleaut32 shell32 user32 windowscodecs)
endif()

# ---- aegrip_inference: the InferKit backend. A plug-in links it to run models with InferKit ----------

add_library(aegrip_inference STATIC inference/InferKitBackend.cpp)
add_library(AEGrip::inference ALIAS aegrip_inference)
target_link_libraries(aegrip_inference PUBLIC AEGrip::tools PRIVATE nlohmann_json::nlohmann_json ${CMAKE_DL_LIBS})

# ---- aegrip_stores: the store providers and their registration (D-010) -------------------------------

add_library(aegrip_stores STATIC
  core/FxFactoryLicensing.cpp
  core/StoreKitLicensing.cpp
  core/StoreKitTransaction.cpp
  core/StoreProviders.cpp)
add_library(AEGrip::stores ALIAS aegrip_stores)
target_link_libraries(aegrip_stores PUBLIC AEGrip::tools PRIVATE nlohmann_json::nlohmann_json)
if(APPLE)
  set(_store_mac_sources mac/FxFactoryRuntime.mm mac/StoreKitLauncher.mm mac/StoreKitSignature.mm)
  target_sources(aegrip_stores PRIVATE ${_store_mac_sources})
  set_source_files_properties(${_store_mac_sources} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(aegrip_stores PUBLIC "-framework Foundation" "-framework AppKit" "-framework Security")
endif()

# ---- aegrip_kernels: the kernel engine and the CPU backend over the Slang C++ prelude ---------------

add_library(aegrip_kernels STATIC
  gpu/AlphaConversion.cpp
  gpu/CpuKernelBackend.cpp
  gpu/FrameExtras.cpp
  gpu/KernelBuilds.cpp
  gpu/KernelColor.cpp
  gpu/KernelCpu.cpp
  gpu/KernelEngine.cpp
  gpu/KernelScene.cpp
  gpu/PixelStage.cpp
  gpu/ResampleStage.cpp)
add_library(AEGrip::kernels ALIAS aegrip_kernels)
target_link_libraries(aegrip_kernels PUBLIC AEGrip::tools)
target_include_directories(aegrip_kernels SYSTEM PUBLIC "${PROJECT_SOURCE_DIR}/external/slang-prelude")
# The conversion of color and channel order that the engine runs around a kernel.
aegrip_add_kernels(TARGET aegrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripColorConvert.slang" ENTRY gripColorConvert)
# The change between straight and premultiplied color that an adapter runs around a render.
aegrip_add_kernels(TARGET aegrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripAlphaConvert.slang" ENTRY gripAlphaConvert)
# The blend, composite, and resampling stages that the parts of an effect run on a frame.
aegrip_add_kernels(TARGET aegrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripPixelStage.slang" ENTRY gripPixelStage)
aegrip_add_kernels(TARGET aegrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripResample.slang" ENTRY gripResample)
# The renderer of a scene of shapes and particles.
aegrip_add_kernels(TARGET aegrip_kernels KERNELS "${PROJECT_SOURCE_DIR}/kernels/GripScene.slang" ENTRY gripSceneKernel)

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
    gpu/MetalKernelBackend.cpp
    gpu/MetalLiveImage.cpp
    gpu/MetalWatermark.cpp)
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
  ae/effect/FrameStage.cpp
  ae/effect/HostTime.cpp
  ae/effect/Instance.cpp
  ae/effect/InstanceState.cpp
  ae/effect/ParamEdit.cpp
  ae/effect/Parameters.cpp
  ae/effect/PreRender.cpp
  ae/effect/RenderFrame.cpp
  ae/effect/RenderSnapshot.cpp
  ae/host/HostProfile.cpp
  ae/host/Quirks.cpp
  ae/host/SystemServices.cpp
  ae/ui/ContentControl.cpp
  ae/ui/ControlSession.cpp
  ae/ui/EffectControl.cpp
  ae/ui/RowContent.cpp
  ae/ui/ValueControls.cpp)
add_library(AEGrip::ae ALIAS aegrip_ae)
target_link_libraries(aegrip_ae PUBLIC AEGrip::kernels)

# ---- aegrip_features: the parts that work beside an effect --------------------------------------------

add_library(aegrip_features STATIC
  ae/features/About.cpp
  ae/features/Analysis.cpp
  ae/features/Channel.cpp
  ae/features/CompositionScene.cpp
  ae/features/Debug.cpp
  ae/features/EffectWindow.cpp
  ae/features/FontMenu.cpp
  ae/features/Inference.cpp
  ae/features/InferenceClip.cpp
  ae/features/InferencePass.cpp
  ae/features/InstanceTracker.cpp
  ae/features/Licensing.cpp
  ae/features/Localization.cpp
  ae/features/MenuFeature.cpp
  ae/features/SceneReading.cpp
  ae/features/SimulationBake.cpp
  ae/features/Space.cpp
  ae/features/SpaceStage.cpp
  ae/features/StoredFrames.cpp
  ae/features/Versioning.cpp
  ae/features/Visibility.cpp)
add_library(AEGrip::features ALIAS aegrip_features)
target_link_libraries(aegrip_features PUBLIC AEGrip::ae AEGrip::stores)

# ---- aegrip_bridge: Adobe's entry point. The one library that includes Adobe's headers ---------------

if(TARGET AEGrip::ae_sdk)
  add_library(aegrip_bridge STATIC
    ae/bridge/ArbitraryData.cpp
    ae/bridge/Clip.cpp
    ae/bridge/Composition.cpp
    ae/bridge/Drawbot.cpp
    ae/bridge/EntryPoint.cpp
    ae/bridge/Events.cpp
    ae/bridge/Flags.cpp
    ae/bridge/GpuFilter.cpp
    ae/bridge/Host.cpp
    ae/bridge/HostThreads.cpp
    ae/bridge/InputFrames.cpp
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

# ---- aegrip_adapters: what both adapters use to reach the native API ---------------------------------

add_library(aegrip_adapters STATIC
  adapters/shared/NativeForm.cpp
  adapters/shared/NativeValues.cpp)
add_library(AEGrip::adapters ALIAS aegrip_adapters)
target_link_libraries(aegrip_adapters PUBLIC AEGrip::features AEGrip::ae)

# ---- aegrip_fxgrip: FxGrip's model on the native API (Docs/Layering.md, section 5) ---------------------

add_library(aegrip_fxgrip STATIC
  adapters/fxgrip/AdobeServices.cpp
  adapters/fxgrip/ChannelPreset.cpp
  adapters/fxgrip/Controls.cpp
  adapters/fxgrip/Effect.cpp
  adapters/fxgrip/Events.cpp
  adapters/fxgrip/Extension.cpp
  adapters/fxgrip/Flags.cpp
  adapters/fxgrip/HostServices.cpp
  adapters/fxgrip/InferenceEffect.cpp
  adapters/fxgrip/InferenceVideoEffect.cpp
  adapters/fxgrip/KernelEffect.cpp
  adapters/fxgrip/KernelManifest.cpp
  adapters/fxgrip/Lowering.cpp
  adapters/fxgrip/Manifest.cpp
  adapters/fxgrip/ManifestJson.cpp
  adapters/fxgrip/MetaExtension.cpp
  adapters/fxgrip/MetaManager.cpp
  adapters/fxgrip/ObjectTrackerAnalysis.cpp
  adapters/fxgrip/ParameterExtension.cpp
  adapters/fxgrip/Parameters.cpp
  adapters/fxgrip/Preset.cpp
  adapters/fxgrip/Presets.cpp
  adapters/fxgrip/Regression.cpp
  adapters/fxgrip/RenderSnapshot.cpp
  adapters/fxgrip/SceneParameters.cpp
  adapters/fxgrip/SpaceEffect.cpp
  adapters/fxgrip/Telemetry.cpp
  adapters/fxgrip/Views.cpp)
add_library(AEGrip::fxgrip ALIAS aegrip_fxgrip)
target_link_libraries(aegrip_fxgrip PUBLIC AEGrip::adapters PRIVATE nlohmann_json::nlohmann_json)

# ---- aegrip_ofxgrip: OfxGrip's model on the native API (Docs/Layering.md, section 6) -------------------

add_library(aegrip_ofxgrip STATIC
  adapters/ofxgrip/Analysis.cpp
  adapters/ofxgrip/ChannelSelect.cpp
  adapters/ofxgrip/ColorSpaceMenu.cpp
  adapters/ofxgrip/Controls.cpp
  adapters/ofxgrip/EffectDescriptor.cpp
  adapters/ofxgrip/EffectLock.cpp
  adapters/ofxgrip/EffectWindow.cpp
  adapters/ofxgrip/FilterEffect.cpp
  adapters/ofxgrip/FontMenu.cpp
  adapters/ofxgrip/GeneratorEffect.cpp
  adapters/ofxgrip/GeneratorExtent.cpp
  adapters/ofxgrip/HostInstance.cpp
  adapters/ofxgrip/ImageEffect.cpp
  adapters/ofxgrip/InferenceImageEffect.cpp
  adapters/ofxgrip/InstanceActions.cpp
  adapters/ofxgrip/KernelBackends.cpp
  adapters/ofxgrip/KernelImageEffect.cpp
  adapters/ofxgrip/KernelProgram.cpp
  adapters/ofxgrip/Lowering.cpp
  adapters/ofxgrip/MaskMix.cpp
  adapters/ofxgrip/Objects.cpp
  adapters/ofxgrip/Overlay.cpp
  adapters/ofxgrip/ParamAccess.cpp
  adapters/ofxgrip/ParamDeclaration.cpp
  adapters/ofxgrip/ParamSet.cpp
  adapters/ofxgrip/ParamSetDescriptor.cpp
  adapters/ofxgrip/Planner.cpp
  adapters/ofxgrip/Registration.cpp
  adapters/ofxgrip/RenderFrame.cpp
  adapters/ofxgrip/RenderSnapshot.cpp
  adapters/ofxgrip/RenderStage.cpp
  adapters/ofxgrip/PhysicsBake.cpp
  adapters/ofxgrip/RenderExtras.cpp
  adapters/ofxgrip/RetimerEffect.cpp
  adapters/ofxgrip/SceneCapture.cpp
  adapters/ofxgrip/Shutter.cpp
  adapters/ofxgrip/SpaceImageEffect.cpp
  adapters/ofxgrip/TransformEffect.cpp
  adapters/ofxgrip/TransformParameters.cpp
  adapters/ofxgrip/TransitionEffect.cpp
  adapters/ofxgrip/Unpremultiply.cpp
  adapters/ofxgrip/Visibility.cpp)
add_library(AEGrip::ofxgrip ALIAS aegrip_ofxgrip)
target_link_libraries(aegrip_ofxgrip PUBLIC AEGrip::adapters)
if(TARGET AEGrip::gpu_metal)
  target_link_libraries(aegrip_ofxgrip PUBLIC AEGrip::gpu_metal)
endif()
