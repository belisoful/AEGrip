# aegrip_add_plugin: builds an effect as a plug-in for After Effects and Premiere Pro.
#
#   aegrip_add_plugin(NAME <name> BUNDLE_ID <identifier> SOURCES <file> ... [KERNELS <kernel>.slang ...]
#                     [KERNEL_ENTRY <name>] [LIBRARIES <target> ...] [VERSION <version>]
#                     [COPYRIGHT <text>] [MAC_CLASSES <class> ...])
#
# MAC_CLASSES names the Objective-C classes that SOURCES define. A source that defines one includes
# AEGripClassNames.h first.
#
# KERNEL_ENTRY names the kernels' entry point where it is not fxGripKernel.
#
# One source states AEGRIP_EFFECT(<class>). The function makes these targets:
#
#   <name>_effect  the effect's objects. A test program can link them.
#   <name>_pipl    a program that runs once in the build and writes the PiPL resource's source from the
#                  effect's declaration, so the resource and the running effect state the same flags.
#   <name>         the bundle <name>.plugin, signed for this machine only.
#
# The function needs AEGRIP_AE_SDK and, for the resource, Apple's Rez from Xcode.

set(AEGRIP_PLUGIN_DIR "${CMAKE_CURRENT_LIST_DIR}")

function(aegrip_add_plugin)
  cmake_parse_arguments(AGP "" "NAME;BUNDLE_ID;VERSION;COPYRIGHT;KERNEL_ENTRY" "SOURCES;KERNELS;LIBRARIES;MAC_CLASSES" ${ARGN})
  if(NOT AGP_NAME OR NOT AGP_BUNDLE_ID OR NOT AGP_SOURCES)
    message(FATAL_ERROR "aegrip_add_plugin needs NAME, BUNDLE_ID, and SOURCES")
  endif()
  if(NOT TARGET AEGrip::bridge)
    message(FATAL_ERROR "aegrip_add_plugin needs the After Effects SDK; set AEGRIP_AE_SDK")
  endif()
  if(NOT APPLE)
    message(FATAL_ERROR "aegrip_add_plugin builds for macOS only so far")
  endif()
  if(NOT AGP_VERSION)
    set(AGP_VERSION "1.0.0")
  endif()

  add_library(${AGP_NAME}_effect OBJECT ${AGP_SOURCES})
  target_link_libraries(${AGP_NAME}_effect PUBLIC AEGrip::bridge ${AGP_LIBRARIES})
  if(AGP_KERNELS)
    aegrip_add_kernels(TARGET ${AGP_NAME}_effect KERNELS ${AGP_KERNELS} ENTRY "${AGP_KERNEL_ENTRY}")
  endif()

  add_executable(${AGP_NAME}_pipl "${AEGRIP_PLUGIN_DIR}/../src/ae/bridge/PiplMain.cpp")
  target_link_libraries(${AGP_NAME}_pipl PRIVATE ${AGP_NAME}_effect)
  find_program(AEGRIP_REZ Rez HINTS "/Library/Developer/CommandLineTools/usr/bin" "/Applications/Xcode.app/Contents/Developer/usr/bin" REQUIRED)
  set(_source "${CMAKE_CURRENT_BINARY_DIR}/${AGP_NAME}.r")
  set(_resource "${CMAKE_CURRENT_BINARY_DIR}/${AGP_NAME}.rsrc")
  add_custom_command(OUTPUT "${_resource}"
    # The file name keeps a coverage build's profile of this program out of the tests' profiles.
    COMMAND "${CMAKE_COMMAND}" -E env "LLVM_PROFILE_FILE=${CMAKE_CURRENT_BINARY_DIR}/${AGP_NAME}_pipl.profraw" "$<TARGET_FILE:${AGP_NAME}_pipl>" "${_source}"
    COMMAND "${AEGRIP_REZ}" -useDF -i "${AEGRIP_AE_SDK_EXAMPLES}/Resources" -i "${AEGRIP_AE_SDK_EXAMPLES}/Headers" -o "${_resource}" "${_source}"
    DEPENDS ${AGP_NAME}_pipl
    BYPRODUCTS "${_source}"
    COMMENT "Writing the resource of ${AGP_NAME}"
    VERBATIM)
  add_custom_target(${AGP_NAME}_resource DEPENDS "${_resource}")

  add_library(${AGP_NAME} MODULE)
  add_dependencies(${AGP_NAME} ${AGP_NAME}_resource)
  target_link_libraries(${AGP_NAME} PRIVATE ${AGP_NAME}_effect)
  set(AEGRIP_PLUGIN_NAME "${AGP_NAME}")
  set(AEGRIP_PLUGIN_BUNDLE_ID "${AGP_BUNDLE_ID}")
  set(AEGRIP_PLUGIN_VERSION "${AGP_VERSION}")
  set(AEGRIP_PLUGIN_COPYRIGHT "${AGP_COPYRIGHT}")
  set(_info "${CMAKE_CURRENT_BINARY_DIR}/${AGP_NAME}-Info.plist")
  configure_file("${AEGRIP_PLUGIN_DIR}/PluginInfo.plist.in" "${_info}" @ONLY)
  # Every plug-in of a host shares one table of Objective-C classes. The classes of a bundle (the
  # framework's AEGRIP_MAC_CLASSES and the plug-in's MAC_CLASSES) compile under a prefix made of the
  # identifier and AEGrip's version, through the renames in AEGripClassNames.h.
  set(OGP_IDENTIFIER "${AGP_BUNDLE_ID}")
  set(AEGRIP_VERSION "${AEGRIP_VERSION_TEXT}")
  string(REGEX REPLACE "[^A-Za-z0-9]" "_" _class_id "${AGP_BUNDLE_ID}_${AEGRIP_VERSION}")
  set(_ogp_class_prefix "AG_${_class_id}_")
  get_property(_framework_classes GLOBAL PROPERTY AEGRIP_MAC_CLASSES)
  get_property(_framework_class_sources GLOBAL PROPERTY AEGRIP_MAC_CLASS_SOURCES)
  set(_ogp_class_renames "")
  foreach(_class IN LISTS _framework_classes AGP_MAC_CLASSES)
    string(APPEND _ogp_class_renames "#define ${_class} ${_ogp_class_prefix}${_class}\n")
  endforeach()
  set(_class_dir "${CMAKE_CURRENT_BINARY_DIR}/${AGP_NAME}.classes")
  configure_file("${AEGRIP_PLUGIN_DIR}/AEGripClassNames.h.in" "${_class_dir}/AEGripClassNames.h" @ONLY)
  configure_file("${AEGRIP_PLUGIN_DIR}/AEGripClassPrefix.cpp.in" "${_class_dir}/AEGripClassPrefix.cpp" @ONLY)
  target_sources(${AGP_NAME} PRIVATE "${_class_dir}/AEGripClassPrefix.cpp" ${_framework_class_sources})
  target_include_directories(${AGP_NAME} PRIVATE "${_class_dir}")
  target_include_directories(${AGP_NAME}_effect PRIVATE "${_class_dir}")
  set_source_files_properties(${_framework_class_sources} PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
  target_link_libraries(${AGP_NAME} PRIVATE "-framework AppKit" "-framework AVFoundation" "-framework AVKit" "-framework WebKit")
  set_target_properties(${AGP_NAME} PROPERTIES AEGRIP_CLASS_PREFIX "${_ogp_class_prefix}")

  set(_exports "${AEGRIP_PLUGIN_DIR}/PluginExports.txt")
  set_target_properties(${AGP_NAME} PROPERTIES
    PREFIX ""
    BUNDLE TRUE
    BUNDLE_EXTENSION plugin
    MACOSX_BUNDLE_INFO_PLIST "${_info}"
    LINKER_LANGUAGE CXX
    LINK_DEPENDS "${_exports};${_resource}")
  target_link_options(${AGP_NAME} PRIVATE "LINKER:-exported_symbols_list,${_exports}")
  # The signature comes last. It seals every file of the bundle.
  set(_contents "$<TARGET_BUNDLE_CONTENT_DIR:${AGP_NAME}>")
  add_custom_command(TARGET ${AGP_NAME} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_contents}/Resources"
    COMMAND "${CMAKE_COMMAND}" -E copy "${_resource}" "${_contents}/Resources/${AGP_NAME}.rsrc"
    COMMAND "${CMAKE_COMMAND}" -E copy "${AEGRIP_PLUGIN_DIR}/PluginPkgInfo" "${_contents}/PkgInfo"
    COMMAND codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:${AGP_NAME}>"
    VERBATIM)
endfunction()
