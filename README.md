# AEGrip

AEGrip is a C++20 framework for After Effects and Premiere Pro effects. It is the Adobe counterpart of
FxGrip (FxPlug) and OfxGrip (OpenFX).

Status: early work on 0.1. The build, the base and kernel tools, and the effect API up to the render exist. The connection to Adobe's hosts does not, so no effect can be built yet.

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

## License

MIT. See [LICENSE](LICENSE). The headers under [external](external/README.md) have their own licenses.
