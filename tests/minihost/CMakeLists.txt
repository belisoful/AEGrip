# The mini host sends a plug-in the commands of After Effects and Premiere Pro. It needs Adobe's headers.
# A project that adds AEGrip as a subdirectory links AEGrip::minihost and includes <minihost/AfterEffects.hpp>.
add_library(aegrip_minihost STATIC
  AfterEffects.cpp
  Memory.cpp
  Panels.cpp
  Pipl.cpp
  Premiere.cpp)
add_library(AEGrip::minihost ALIAS aegrip_minihost)
target_include_directories(aegrip_minihost INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(aegrip_minihost PUBLIC AEGrip::ae AEGrip::ae_sdk)
if(TARGET AEGrip::gpu_metal)
  target_link_libraries(aegrip_minihost PUBLIC AEGrip::gpu_metal)
endif()
