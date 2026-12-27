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
  core/CurveTests.cpp
  core/DigestTests.cpp
  core/ErrorTests.cpp
  core/FlatTypeTests.cpp
  core/GradientTests.cpp
  core/ImageTests.cpp
  core/JsonValueTests.cpp
  core/KernelTests.cpp
  core/OverlayPathTests.cpp
  core/OverlayPointTests.cpp
  core/OverlayTests.cpp
  core/PathTests.cpp
  core/PlistTests.cpp
  core/RulesTests.cpp
  core/ServicesTests.cpp
  core/SharedCacheTests.cpp
  core/StringTableTests.cpp
  core/TimecodeTests.cpp
  core/Transform2DTests.cpp
  core/TypesTests.cpp
  core/UuidTests.cpp
  core/ValueTests.cpp)
target_link_libraries(aegrip_core_tests PRIVATE AEGrip::tools aegrip_test_main nlohmann_json::nlohmann_json)
target_include_directories(aegrip_core_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
target_compile_definitions(aegrip_core_tests PRIVATE AEGRIP_KERNEL_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures/kernels")
gtest_discover_tests(aegrip_core_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

add_executable(aegrip_kernel_tests
  gpu/KernelColorTests.cpp
  gpu/KernelEngineTests.cpp
  gpu/KernelFormatTests.cpp)
target_link_libraries(aegrip_kernel_tests PRIVATE aegrip_test_main)
if(APPLE)
  target_sources(aegrip_kernel_tests PRIVATE gpu/MetalBackendTests.cpp)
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
  ae/RenderFrameTests.cpp)
target_link_libraries(aegrip_ae_tests PRIVATE AEGrip::ae aegrip_test_main)
aegrip_add_kernels(TARGET aegrip_ae_tests KERNELS fixtures/kernels/GripInspect.slang)
if(APPLE)
  target_link_libraries(aegrip_ae_tests PRIVATE AEGrip::gpu_metal)
endif()
gtest_discover_tests(aegrip_ae_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)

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
    bridge/PanelTests.cpp
    bridge/PremiereTests.cpp
    bridge/SoftenTests.cpp)
  target_link_libraries(aegrip_bridge_tests PRIVATE AEGrip::bridge aegrip_minihost aegrip_test_main)
  target_include_directories(aegrip_bridge_tests PRIVATE "${PROJECT_SOURCE_DIR}/src")
  add_dependencies(aegrip_bridge_tests Soften)
  target_compile_definitions(aegrip_bridge_tests PRIVATE AEGRIP_SOFTEN_BUNDLE="$<TARGET_BUNDLE_DIR:Soften>")
  gtest_discover_tests(aegrip_bridge_tests DISCOVERY_MODE PRE_TEST DISCOVERY_TIMEOUT 120)
endif()

find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
  add_test(NAME scripts.import_tools COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_import_tools.py")
  add_test(NAME scripts.check_layers COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/scripts/test_check_layers.py" "${CMAKE_COMMAND}")
  add_test(NAME tools.unchanged COMMAND Python3::Interpreter "${PROJECT_SOURCE_DIR}/scripts/import-tools.py" check)
endif()
