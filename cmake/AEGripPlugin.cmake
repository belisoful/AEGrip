# aegrip_add_plugin: builds an effect as a plug-in for After Effects and Premiere Pro.
#
#   aegrip_add_plugin(NAME <name> BUNDLE_ID <identifier> SOURCES <file> ... [KERNELS <kernel>.slang ...]
#                     [KERNEL_ENTRY <name>] [LIBRARIES <target> ...] [VERSION <version>]
#                     [COPYRIGHT <text>] [MAC_CLASSES <class> ...] [RESOURCES <file or folder> ...])
#
# MAC_CLASSES names the Objective-C classes that SOURCES define. A source that defines one includes
# AEGripClassNames.h first.
#
# KERNEL_ENTRY names the kernels' entry point where it is not fxGripKernel.
#
# RESOURCES names what the effect reads from its bundle, such as the folder en.lproj of a string table. It
# goes to Contents/Resources of the bundle. On Windows it goes to the same place in a folder <name>.plugin
# beside <name>.aex, which an installer keeps there.
#
# One source states AEGRIP_EFFECT(<class>). The function makes these targets:
#
#   <name>_effect  the effect's objects. A test program can link them.
#   <name>_pipl    a program that runs once in the build and writes the PiPL resource from the effect's
#                  declaration, so the resource and the running effect state the same flags.
#   <name>         the bundle <name>.plugin, signed for this machine only. On Windows the file <name>.aex.
#
# The function needs AEGRIP_AE_SDK and, for the Mac's resource, Apple's Rez from Xcode.
#
# AEGRIP_PIPL_DIR is for a build that cannot run its own programs, such as Windows on ARM from an x64 machine.
# It names the folder pipl/ of a finished native build of the same sources. Both processors share the
# resource.

set(AEGRIP_PLUGIN_DIR "${CMAKE_CURRENT_LIST_DIR}")
file(READ "${CMAKE_CURRENT_LIST_DIR}/../version.txt" AEGRIP_VERSION_TEXT)
string(STRIP "${AEGRIP_VERSION_TEXT}" AEGRIP_VERSION_TEXT)
set(AEGRIP_PIPL_DIR "" CACHE PATH "The folder pipl/ of a native build, for a build that cannot run its own programs")

# Makes the target <name>_resource, which writes <name>.r and <name>.pipl. Sets _source and _pipl for the caller.
function(_aegrip_write_pipl name)
  set(_source "${CMAKE_CURRENT_BINARY_DIR}/${name}.r")
  if(CMAKE_CROSSCOMPILING AND NOT CMAKE_CROSSCOMPILING_EMULATOR)
    set(_pipl "${AEGRIP_PIPL_DIR}/${name}.pipl")
    if(NOT AEGRIP_PIPL_DIR OR NOT EXISTS "${_pipl}")
      message(FATAL_ERROR "This build cannot run ${name}_pipl. Build the same sources for this machine first, and set AEGRIP_PIPL_DIR to its folder pipl/")
    endif()
  else()
    set(_pipl "${CMAKE_BINARY_DIR}/pipl/${name}.pipl")
    file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/pipl")
    add_executable(${name}_pipl "${AEGRIP_PLUGIN_DIR}/../src/ae/bridge/PiplMain.cpp")
    target_link_libraries(${name}_pipl PRIVATE ${name}_effect)
    add_custom_command(OUTPUT "${_source}" "${_pipl}"
      # The file name keeps a coverage build's profile of this program out of the tests' profiles.
      COMMAND "${CMAKE_COMMAND}" -E env "LLVM_PROFILE_FILE=${CMAKE_CURRENT_BINARY_DIR}/${name}_pipl.profraw" "$<TARGET_FILE:${name}_pipl>" "${_source}" "${_pipl}"
      DEPENDS ${name}_pipl
      COMMENT "Writing the resource of ${name}"
      VERBATIM)
  endif()
  set(_source "${_source}" PARENT_SCOPE)
  set(_pipl "${_pipl}" PARENT_SCOPE)
endfunction()

# Copies files and folders into a folder of a built plug-in. A changed one builds the plug-in again.
function(_aegrip_copy_resources name folder)
  foreach(_item IN LISTS ARGN)
    if(IS_DIRECTORY "${_item}")
      get_filename_component(_leaf "${_item}" NAME)
      add_custom_command(TARGET ${name} POST_BUILD COMMAND "${CMAKE_COMMAND}" -E copy_directory "${_item}" "${folder}/${_leaf}" VERBATIM)
      file(GLOB_RECURSE _files CONFIGURE_DEPENDS "${_item}/*")
    else()
      add_custom_command(TARGET ${name} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${folder}"
        COMMAND "${CMAKE_COMMAND}" -E copy "${_item}" "${folder}" VERBATIM)
      set(_files "${_item}")
    endif()
    set_property(TARGET ${name} APPEND PROPERTY LINK_DEPENDS ${_files})
  endforeach()
endfunction()

function(aegrip_add_plugin)
  cmake_parse_arguments(AGP "" "NAME;BUNDLE_ID;VERSION;COPYRIGHT;KERNEL_ENTRY" "SOURCES;KERNELS;LIBRARIES;MAC_CLASSES;RESOURCES" ${ARGN})
  if(NOT AGP_NAME OR NOT AGP_BUNDLE_ID OR NOT AGP_SOURCES)
    message(FATAL_ERROR "aegrip_add_plugin needs NAME, BUNDLE_ID, and SOURCES")
  endif()
  if(NOT TARGET AEGrip::bridge)
    message(FATAL_ERROR "aegrip_add_plugin needs the After Effects SDK; set AEGRIP_AE_SDK")
  endif()
  if(NOT APPLE AND NOT WIN32)
    message(FATAL_ERROR "aegrip_add_plugin builds for macOS and Windows")
  endif()
  if(NOT AGP_VERSION)
    set(AGP_VERSION "1.0.0")
  endif()

  set(_resources)
  foreach(_item IN LISTS AGP_RESOURCES)
    get_filename_component(_item "${_item}" ABSOLUTE)
    if(NOT EXISTS "${_item}")
      message(FATAL_ERROR "aegrip_add_plugin finds no resource ${_item}")
    endif()
    list(APPEND _resources "${_item}")
  endforeach()

  add_library(${AGP_NAME}_effect OBJECT ${AGP_SOURCES})
  target_link_libraries(${AGP_NAME}_effect PUBLIC AEGrip::bridge ${AGP_LIBRARIES})
  if(AGP_KERNELS)
    aegrip_add_kernels(TARGET ${AGP_NAME}_effect KERNELS ${AGP_KERNELS} ENTRY "${AGP_KERNEL_ENTRY}")
  endif()

  _aegrip_write_pipl(${AGP_NAME})
  set(AEGRIP_PLUGIN_NAME "${AGP_NAME}")
  set(AEGRIP_PLUGIN_BUNDLE_ID "${AGP_BUNDLE_ID}")
  set(AEGRIP_PLUGIN_VERSION "${AGP_VERSION}")
  set(AEGRIP_PLUGIN_COPYRIGHT "${AGP_COPYRIGHT}")

  if(WIN32)
    set(AEGRIP_PLUGIN_PIPL "${_pipl}")
    string(REGEX MATCHALL "[0-9]+" _version_words "${AGP_VERSION}.0.0.0")
    list(SUBLIST _version_words 0 4 _version_words)
    list(JOIN _version_words "," AEGRIP_PLUGIN_VERSION_WORDS)
    set(_rc "${CMAKE_CURRENT_BINARY_DIR}/${AGP_NAME}.rc")
    configure_file("${AEGRIP_PLUGIN_DIR}/PluginInfo.rc.in" "${_rc}" @ONLY)
    # The resource compiler reads the bytes when it runs, so it waits for them. The page 65001 is UTF-8.
    set_source_files_properties("${_rc}" PROPERTIES OBJECT_DEPENDS "${_pipl}" COMPILE_OPTIONS "/c65001")
    # EffectMain and the two other functions are exported in the source, by AEGRIP_EFFECT.
    add_library(${AGP_NAME} MODULE "${_rc}" "${_pipl}")
    target_link_libraries(${AGP_NAME} PRIVATE ${AGP_NAME}_effect)
    set_target_properties(${AGP_NAME} PROPERTIES PREFIX "" SUFFIX ".aex" LINKER_LANGUAGE CXX)
    _aegrip_copy_resources(${AGP_NAME} "$<TARGET_FILE_DIR:${AGP_NAME}>/${AGP_NAME}.plugin/Contents/Resources" ${_resources})
    return()
  endif()

  get_property(AEGRIP_AE_SDK_EXAMPLES GLOBAL PROPERTY AEGRIP_AE_SDK_EXAMPLES)
  find_program(AEGRIP_REZ Rez HINTS "/Library/Developer/CommandLineTools/usr/bin" "/Applications/Xcode.app/Contents/Developer/usr/bin" REQUIRED)
  set(_resource "${CMAKE_CURRENT_BINARY_DIR}/${AGP_NAME}.rsrc")
  add_custom_command(OUTPUT "${_resource}"
    COMMAND "${AEGRIP_REZ}" -useDF -i "${AEGRIP_AE_SDK_EXAMPLES}/Resources" -i "${AEGRIP_AE_SDK_EXAMPLES}/Headers" -o "${_resource}" "${_source}"
    DEPENDS "${_source}"
    COMMENT "Compiling the resource of ${AGP_NAME}"
    VERBATIM)
  add_custom_target(${AGP_NAME}_resource DEPENDS "${_resource}" "${_pipl}")

  add_library(${AGP_NAME} MODULE)
  add_dependencies(${AGP_NAME} ${AGP_NAME}_resource)
  target_link_libraries(${AGP_NAME} PRIVATE ${AGP_NAME}_effect)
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
  set(_contents "$<TARGET_BUNDLE_CONTENT_DIR:${AGP_NAME}>")
  _aegrip_copy_resources(${AGP_NAME} "${_contents}/Resources" ${_resources})
  # The signature comes last. It seals every file of the bundle.
  add_custom_command(TARGET ${AGP_NAME} POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${_contents}/Resources"
    COMMAND "${CMAKE_COMMAND}" -E copy "${_resource}" "${_contents}/Resources/${AGP_NAME}.rsrc"
    COMMAND "${CMAKE_COMMAND}" -E copy "${AEGRIP_PLUGIN_DIR}/PluginPkgInfo" "${_contents}/PkgInfo"
    COMMAND codesign --force --sign - --timestamp=none "$<TARGET_BUNDLE_DIR:${AGP_NAME}>"
    VERBATIM)
endfunction()
