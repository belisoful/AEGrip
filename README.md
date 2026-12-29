# AEGrip

AEGrip is a C++20 framework for After Effects and Premiere Pro effects. It is the Adobe counterpart of
FxGrip (FxPlug) and OfxGrip (OpenFX).

Status: early work on 0.1. An effect builds as one plug-in for After Effects and Premiere Pro on the Mac. It
passes in AEGrip's own test host for both, on the CPU and with Metal. No Adobe application has run it yet. An
effect draws controls over the layer and in the Effect Controls panel of After Effects. The adapters for
FxGrip's and OfxGrip's models work in the test host. The [port matrix](Docs/Parity.md) has no open row.

- [Plan](Docs/Plan.md)
- [Layering](Docs/Layering.md)
- [Port matrix](Docs/Parity.md)
- [Live run list](Docs/Live.md)
- [Tools](Docs/Tools.md)

AEGrip contains no file of Adobe's SDKs. The parts that call After Effects or Premiere Pro need the SDK,
which each developer downloads from Adobe.

## Build

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

CMake 3.24, Ninja, and a C++20 compiler are required.

A plug-in also needs Xcode and the After Effects SDK. `AEGRIP_AE_SDK` names the SDK's folder, the one that
holds `Examples`:

```bash
cmake --preset debug -DAEGRIP_AE_SDK=/path/to/AfterEffectsSDK
```

Without it, CMake leaves out the plug-ins and the tests that need Adobe's headers. `AEGRIP_PPRO_SDK` names the
Premiere Pro C++ SDK's folder in the same way. Without that one, an effect renders in Premiere Pro in software,
and its render copies start with default sequence data. The sample
[Soften](plugins/Soften/SoftenEffect.cpp) shows a complete effect. [Spotlight](plugins/Spotlight/SpotlightEffect.cpp)
shows one in FxGrip's model, and [Vignette](plugins/Vignette/VignetteEffect.cpp) one in OfxGrip's. `aegrip_add_plugin`
([AEGripPlugin.cmake](cmake/AEGripPlugin.cmake)) builds one.

A project of its own takes AEGrip in with `add_subdirectory`, and calls `aegrip_add_plugin` after
`include(AEGripPlugin)`. `AEGRIP_BUILD_PLUGINS=OFF`, `AEGRIP_BUILD_PROBES=OFF`, and `AEGRIP_BUILD_TESTS=OFF` leave out
AEGrip's own samples, probes, and tests. With `AEGRIP_BUILD_MINIHOST=ON` the project's tests can link
`AEGrip::minihost`, the host that AEGrip's tests render in.

## License

MIT. See [LICENSE](LICENSE). The headers under [external](external/README.md) have their own licenses.
