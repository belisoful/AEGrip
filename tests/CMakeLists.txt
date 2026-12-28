include(FetchContent)
FetchContent_Declare(googletest
  URL https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz
  URL_HASH SHA256=65fab701d9829d38cb77c14acdc431d2108bfdbf8979e40eb8ae567edf10b27c
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
set(INSTALL_GTEST OFF CACHE INTERNAL "")
set(BUILD_GMOCK OFF CACHE INTERNAL "")
set(gtest_force_shared_crt ON CACHE INTERNAL "")
FetchContent_MakeAvailable(googletest)
include(GoogleTest)

# The `main` of every test program points the log, support, and cache folders into the build tree.
add_library(aegrip_test_main STATIC TestMain.cpp)
target_link_libraries(aegrip_test_main PUBLIC GTest::gtest)
target_compile_definitions(aegrip_test_main PUBLIC AEGRIP_TEST_ROOT="${CMAKE_BINARY_DIR}")

add_executable(aegrip_core_tests
  core/ChannelOrderTests.cpp
  core/CodecTests.cpp
  core/ColorGamutTests.cpp
  core/CompressedImageTests.cpp
  core/CurveEditorTests.cpp
  core/CurveSetEditorTests.cpp
  core/CurveTests.cpp
  core/CustomInterpolationTests.cpp
  core/DigestTests.cpp
  core/DividerTests.cpp
  core/ErrorTests.cpp
  core/FlatTypeTests.cpp
  core/FolderWatcherTests.cpp
  core/FontCatalogTests.cpp
  core/FrameDataTests.cpp
  core/FxFactoryLicensingTests.cpp
  core/GradientEditorTests.cpp
  core/GradientTests.cpp
  core/HistogramEditorTests.cpp
  core/HistogramTests.cpp
  core/ImageCompressionTests.cpp
  core/ImageTests.cpp
  core/InferenceDiskCacheTests.cpp
  core/InferenceTests.cpp
  core/JsonValueTests.cpp
  core/KernelTests.cpp
  core/LiveImageTests.cpp
  core/LicensingProvidersTests.cpp
  core/MacClassNamesTests.cpp
  core/MediaViewTests.cpp
  core/MutationTests.cpp
  core/NativeWindowTests.cpp
  core/NumberTests.cpp
  core/ObjectTrackerDataTests.cpp
  core/ObjectTrackerTests.cpp
  core/OverlayPathTests.cpp
  core/OverlayPointTests.cpp
  core/OverlayTests.cpp
  core/PathTests.cpp
  core/PathTextTests.cpp
  core/PlistTests.cpp
  core/RulesTests.cpp
  core/ServicesTests.cpp
  core/SharedCacheTests.cpp
  core/SharedFileTests.cpp
  core/StoreKitLicensingTests.cpp
  core/StoreKitTransactionTests.cpp
  core/StringTableTests.cpp
  core/TextImageTests.cpp
  core/TimecodeTests.cpp
  core/TrackerOptionsEditorTests.cpp
  core/Transform2DTests.cpp
  core/TypesTests.cpp
  core/UrlWhitelistTests.cpp
  core/UuidTests.cpp
  core/ValueDictionaryTests.cpp
  core/ValueTests.cpp
  core/WatermarkTests.cpp)
target_link_libraries(aegrip_core_tests PRIVATE AEGrip::stores AEGrip::tools aegrip_test_main nlohmann_json::nlohmann_json)
if(APPLE)
  # The framework's view classes under their own names: a test program is no bundle and has no prefix.
  file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/classes/AEGripClassNames.h" CONTENT "")
  get_property(_class_sources GLOBAL PROPERTY AEGRIP_MAC_CLASS_SOURCES)
  set(_mac_tests core/ContentViewTests.mm core/MediaViewMacTests.mm core/PanelWindowTests.mm)
  target_sources(aegrip_core_tests PRIVATE ${_mac_tests} ${_class_sources})
  target_include_directories(aegrip_core_tests PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/classes")
  set_source_files_properties(${_mac_tests} ${_class_sources} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(aegrip_core_tests PRIVATE "-framework AVFoundation" "-framework AVKit" "-framework WebKit")
elseif(WIN32)
  target_sources(aegrip_core_tests PRIVATE core/ContentViewWinTests.cpp core/DialogsWinTests.cpp core/ToolWindowTests.cpp)
  target_include_directories(aegrip_core_tests PRIVATE "${PROJECT_SOURCE_DIR}/src/win")
endif()
target_include_directories(aegrip_core_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(aegrip_core_tests PRIVATE AEGRIP_KERNEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kernels")
gtest_discover_tests(aegrip_core_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

# Scenes, particles, and simulations.
add_executable(aegrip_space_tests
  core/FmmExpansionTests.cpp
  core/FmmKernelsTests.cpp
  core/FmmTests.cpp
  core/FmmTreeTests.cpp
  core/InteractionFieldTests.cpp
  core/ParticleEmitterTests.cpp
  core/ParticleSystemTests.cpp
  core/SceneEngineTests.cpp
  core/SceneKitEngineTests.cpp
  core/SceneTests.cpp
  core/SimulationStoreTests.cpp
  core/SpaceMotionTests.cpp)
target_link_libraries(aegrip_space_tests PRIVATE AEGrip::tools aegrip_test_main)
target_include_directories(aegrip_space_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
if(APPLE)
  target_sources(aegrip_space_tests PRIVATE core/SceneKitInteractionTests.mm core/SceneKitPhysicsTests.mm)
  set_source_files_properties(core/SceneKitInteractionTests.mm core/SceneKitPhysicsTests.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
gtest_discover_tests(aegrip_space_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

# The InferKit backend against a stand-in library that exports InferKit's C interface.
add_library(aegrip_fake_inferkit MODULE fixtures/inferkit/FakeInferKit.cpp)
target_link_libraries(aegrip_fake_inferkit PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(aegrip_fake_inferkit PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden)
add_executable(aegrip_inference_tests inference/InferKitBackendTests.cpp)
target_link_libraries(aegrip_inference_tests PRIVATE AEGrip::inference aegrip_test_main)
target_compile_definitions(aegrip_inference_tests PRIVATE AEGRIP_FAKE_INFERKIT="$<TARGET_FILE:aegrip_fake_inferkit>")
add_dependencies(aegrip_inference_tests aegrip_fake_inferkit)
gtest_discover_tests(aegrip_inference_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

# FxGrip's model without a host: the parts of the adapter that come from OfxGrip.
add_executable(aegrip_fxgrip_tests
  core/EventsTests.cpp
  core/ExtensionTests.cpp
  core/FlagsTests.cpp
  core/InstanceChannelTests.cpp
  core/ManifestJsonTests.cpp
  core/ManifestTests.cpp
  core/MetaManagerTests.cpp
  core/ParameterExtensionTests.cpp
  core/ParametersTests.cpp
  core/PresetTests.cpp
  core/PresetsTests.cpp
  core/TelemetryTests.cpp)
target_link_libraries(aegrip_fxgrip_tests PRIVATE AEGrip::fxgrip aegrip_test_main nlohmann_json::nlohmann_json)
target_include_directories(aegrip_fxgrip_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
gtest_discover_tests(aegrip_fxgrip_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

add_executable(aegrip_kernel_tests
  gpu/AlphaConversionTests.cpp
  gpu/FrameExtrasTests.cpp
  gpu/KernelColorTests.cpp
  gpu/KernelEngineTests.cpp
  gpu/KernelFormatTests.cpp
  gpu/KernelSceneTests.cpp
  gpu/PixelStageTests.cpp
  gpu/ResampleStageTests.cpp)
target_link_libraries(aegrip_kernel_tests PRIVATE AEGrip::kernels aegrip_test_main)
if(APPLE)
  target_sources(aegrip_kernel_tests PRIVATE gpu/MetalBackendTests.cpp gpu/MetalLiveImageTests.cpp)
  target_link_libraries(aegrip_kernel_tests PRIVATE AEGrip::gpu_metal)
endif()
target_compile_definitions(aegrip_kernel_tests PRIVATE AEGRIP_KERNEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kernels")
aegrip_add_kernels(TARGET aegrip_kernel_tests KERNELS fixtures/kernels/GripBlur.slang fixtures/kernels/GripInspect.slang fixtures/kernels/GripShapes.slang)
gtest_discover_tests(aegrip_kernel_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

add_executable(aegrip_ae_tests
  ae/ControlSessionTests.cpp
  ae/DeclarationTests.cpp
  ae/HostProfileTests.cpp
  ae/HostTimeTests.cpp
  ae/InstanceTests.cpp
  ae/ParamEditTests.cpp
  ae/PixelRectTests.cpp
  ae/PreRenderTests.cpp
  ae/RenderFrameTests.cpp
  ae/RowControlTests.cpp)
target_link_libraries(aegrip_ae_tests PRIVATE AEGrip::ae aegrip_test_main)
aegrip_add_kernels(TARGET aegrip_ae_tests KERNELS fixtures/kernels/GripInspect.slang)
if(APPLE)
  target_link_libraries(aegrip_ae_tests PRIVATE AEGrip::gpu_metal)
endif()
gtest_discover_tests(aegrip_ae_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

add_executable(aegrip_features_tests
  features/AnalysisTests.cpp
  features/FeatureTests.cpp
  features/InferenceTests.cpp
  features/InstanceFeatureTests.cpp
  features/SpaceTests.cpp
  features/SystemServicesTests.cpp)
target_link_libraries(aegrip_features_tests PRIVATE AEGrip::features aegrip_test_main)
gtest_discover_tests(aegrip_features_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

# The mini host sends a plug-in the commands of After Effects. It needs Adobe's headers.
if(TARGET Soften)
  add_library(aegrip_minihost STATIC
    minihost/AfterEffects.cpp
    minihost/Memory.cpp
    minihost/Panels.cpp
    minihost/Pipl.cpp
    minihost/Premiere.cpp)
  target_link_libraries(aegrip_minihost PUBLIC AEGrip::ae AEGrip::ae_sdk)
  if(TARGET AEGrip::gpu_metal)
    target_link_libraries(aegrip_minihost PUBLIC AEGrip::gpu_metal)
  endif()

  add_executable(aegrip_bridge_tests
    bridge/BridgeTests.cpp
    bridge/FeatureTests.cpp
    bridge/PanelTests.cpp
    bridge/PremiereTests.cpp
    bridge/SoftenTests.cpp
    bridge/SpotlightTests.cpp
    bridge/CompositionTests.cpp
    bridge/InferenceEffectTests.cpp
    bridge/InstanceDataTests.cpp
    bridge/FxGripAnalysisTests.cpp
    bridge/FxGripEffectTests.cpp
    bridge/FxGripKernelTests.cpp
    bridge/FxGripPanelTests.cpp
    bridge/OfxGripComponentTests.cpp
    bridge/OfxGripEffectTests.cpp
    bridge/OfxGripPanelTests.cpp
    bridge/OfxGripParamSetTests.cpp
    bridge/SpaceEffectTests.cpp
    bridge/VignetteTests.cpp)
  target_link_libraries(aegrip_bridge_tests PRIVATE AEGrip::bridge AEGrip::fxgrip AEGrip::ofxgrip AEGrip::features aegrip_minihost aegrip_test_main)
  aegrip_add_kernels(TARGET aegrip_bridge_tests KERNELS fixtures/kernels/GripInspect.slang fixtures/kernels/GripTrail.slang)
  target_include_directories(aegrip_bridge_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  add_dependencies(aegrip_bridge_tests Soften Spotlight Vignette)
  if(APPLE)
    target_compile_definitions(aegrip_bridge_tests PRIVATE AEGRIP_SOFTEN_BUNDLE="$<TARGET_BUNDLE_DIR:Soften>" AEGRIP_SPOTLIGHT_BUNDLE="$<TARGET_BUNDLE_DIR:Spotlight>" AEGRIP_VIGNETTE_BUNDLE="$<TARGET_BUNDLE_DIR:Vignette>")
    target_compile_definitions(aegrip_bridge_tests PRIVATE AEGRIP_SOFTEN_WINDOWS_PIPL="${CMAKE_BINARY_DIR}/pipl/Soften.pipl")
  else()
    target_compile_definitions(aegrip_bridge_tests PRIVATE AEGRIP_SOFTEN_BUNDLE="$<TARGET_FILE:Soften>" AEGRIP_SPOTLIGHT_BUNDLE="$<TARGET_FILE:Spotlight>" AEGRIP_VIGNETTE_BUNDLE="$<TARGET_FILE:Vignette>")
  endif()
  gtest_discover_tests(aegrip_bridge_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

  if(AEGRIP_BUILD_PROBES)
    add_executable(aegrip_probe_tests bridge/ProbeTests.cpp)
    target_link_libraries(aegrip_probe_tests PRIVATE AEGrip::bridge aegrip_minihost aegrip_test_main nlohmann_json::nlohmann_json)
    get_property(_probes GLOBAL PROPERTY AEGRIP_PROBES)
    add_dependencies(aegrip_probe_tests ${_probes})
    target_compile_definitions(aegrip_probe_tests PRIVATE AEGRIP_PROBE_FOLDER="${PROJECT_BINARY_DIR}/probes")
    gtest_discover_tests(aegrip_probe_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)
  endif()
endif()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME scripts.import_tools COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_import_tools.py")
  add_test(NAME scripts.check_layers COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_check_layers.py" "${CMAKE_COMMAND}")
  add_test(NAME scripts.kernel_files COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_kernel_files.py" "${CMAKE_COMMAND}" "${CMAKE_GENERATOR}" "${CMAKE_MAKE_PROGRAM}" "${CMAKE_CXX_COMPILER}")
  add_test(NAME scripts.probes COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_probes.py")
  add_test(NAME tools.unchanged COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/import-tools.py" check)
endif()
