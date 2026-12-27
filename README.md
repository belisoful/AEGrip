# AEGrip

AEGrip is a C++20 framework for After Effects and Premiere Pro effects. It is the Adobe counterpart of
FxGrip (FxPlug) and OfxGrip (OpenFX).

Status: early work on 0.1. An effect builds as a plug-in for After Effects on the Mac and passes in AEGrip's
own test host, on the CPU and with Metal. No Adobe application has run it yet. Premiere Pro support, the
custom user interface, and the adapters are not written.

- [Plan](Docs/Plan.md)
- [Layering](Docs/Layering.md)
- [Port matrix](Docs/Parity.md)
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

Without it, CMake leaves out the plug-ins and the tests that need Adobe's headers. The sample
[Soften](plugins/Soften/SoftenEffect.cpp) shows a complete effect. `aegrip_add_plugin`
([AEGripPlugin.cmake](cmake/AEGripPlugin.cmake)) builds one.

## License

MIT. See [LICENSE](LICENSE). The headers under [external](external/README.md) have their own licenses.
