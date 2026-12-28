# The probes: effects for the live runs in After Effects and Premiere Pro. Docs/Live.md states which
# question each one answers. They are not samples, and no release contains them.

add_library(aegrip_probe STATIC common/GpuFilterWatch.cpp common/PremierePanel.cpp common/ProbeButton.cpp common/ProbeLog.cpp common/ProbeModule.cpp)
target_link_libraries(aegrip_probe PUBLIC AEGrip::bridge)

# aegrip_add_probe(<name> SOURCES <file> ... [KERNELS <kernel>.slang ...] [DEFINITIONS <definition> ...])
#
# Builds Probe<name>.plugin. The property AEGRIP_PROBES of the build lists every probe.
function(aegrip_add_probe name)
  cmake_parse_arguments(AGR "" "" "SOURCES;KERNELS;DEFINITIONS" ${ARGN})
  set(_target "Probe${name}")
  string(TOLOWER "${name}" _identifier)
  aegrip_add_plugin(NAME ${_target}
    BUNDLE_ID org.belisoful.aegrip.probe.${_identifier}
    VERSION 0.1.0
    COPYRIGHT "Copyright © 2026 Belisoful"
    SOURCES ${AGR_SOURCES}
    KERNELS ${AGR_KERNELS}
    LIBRARIES aegrip_probe)
  target_compile_definitions(${_target}_effect PRIVATE ${AGR_DEFINITIONS})
  set_property(GLOBAL APPEND PROPERTY AEGRIP_PROBES ${_target})
endfunction()

aegrip_add_probe(Calls SOURCES Calls/ProbeCalls.cpp)
aegrip_add_probe(Params SOURCES Params/ProbeParams.cpp KERNELS Pixels/ProbePixels.slang)
aegrip_add_probe(Pixels SOURCES Pixels/ProbePixelsEffect.cpp KERNELS Pixels/ProbePixels.slang)
aegrip_add_probe(Panels SOURCES Panels/ProbePanels.cpp)
aegrip_add_probe(Scene SOURCES Scene/ProbeScene.cpp)
aegrip_add_probe(Clip SOURCES Clip/ProbeClip.cpp)

aegrip_add_probe(Project SOURCES Project/ProbeProject.cpp)
aegrip_add_probe(ProjectOld SOURCES Project/ProbeProject.cpp DEFINITIONS PROBE_OLD_RELEASE)

# Each of these does one thing that an effect of AEGrip avoids.
aegrip_add_probe(Names SOURCES Registration/ProbeRegistration.cpp DEFINITIONS PROBE_VARIANT=1)
aegrip_add_probe(Refusal SOURCES Registration/ProbeRegistration.cpp DEFINITIONS PROBE_VARIANT=2)
aegrip_add_probe(Flags SOURCES Registration/ProbeRegistration.cpp DEFINITIONS PROBE_VARIANT=3)
aegrip_add_probe(FlatPlace SOURCES Registration/ProbeRegistration.cpp DEFINITIONS PROBE_VARIANT=4)
