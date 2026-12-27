# AEGrip Tools

A tool holds no Adobe, FxGrip, or OpenFX type. The port of tools is ongoing and goes in both directions
(`Layering.md`, section 7).

## Taken from OfxGrip

`scripts/tools.json` lists the units and the OfxGrip commit they come from. `scripts/patches/` holds
AEGrip's changes, one patch per file.

```bash
scripts/import-tools.py status    # what changed in OfxGrip since the pin, and tools not taken yet
scripts/import-tools.py import    # write the files after a change of the pin or the list
scripts/import-tools.py record    # store edits made to imported files
scripts/import-tools.py check     # fail on an edit that is not recorded. ctest runs it
```

To take a new tool: add it and its tests to `tools.json`, run `import`, add it to `cmake/AEGripLayers.cmake`,
`src/CMakeLists.txt`, and `tests/CMakeLists.txt`.

`tools.json` has two lists beside the units and the tests. `files` names single files that are renamed like
a unit, such as the CMake function for kernels. `verbatim` names files and folders that keep every byte:
the kernel contract, the compiled kernels, and the vendored headers under `external/`.

`tests/gpu/KernelEngineTests.cpp` and `KernelColorTests.cpp` are AEGrip's own files. They hold the CPU and
Metal cases of OfxGrip's tests of the same names.

`src/core/Services.cpp` is not taken. It holds only the names of OpenFX's action phases.

The parts of the FxGrip adapter that name no host are units of the same list: the manifest, its JSON form, the
events, the extensions, tags and meta, presets, and parameters. Their patches replace OpenFX's phases, clips, and
documentation with Adobe's.

The parts of OfxGrip's native layer that name no OpenFX type are listed under `adapter`: the descriptors, the
components, and the archetypes. `import` writes them to `adapters/ofxgrip`, in a namespace of their own. The files that
call the host are AEGrip's own.

## Offered to FxGrip and OfxGrip

The sessions that own those repositories make the change there.

| What | From | FxGrip | OfxGrip |
| --- | --- | --- | --- |
| `FlatType`: an author's value type as versioned, checked bytes | `core/FlatType` | Open | Open |
| `SharedCache`: one computation for several render threads, within a memory budget | `core/SharedCache` | Open | Open |
| `ChannelOrder` (RGBA, ARGB, BGRA) and `BitDepth::UInt15`, a 16-bit depth with white at 32768 | Patches of `Types`, `Image`, `KernelPixels` | Open | Open |
| `KernelDispatch::rowsAscend`: the row direction as a value of the dispatch | Patches of `KernelEngine` and the CPU and Metal backends | — | Open |
| BGRA GPU frames, with the reorder joined to the color conversion | Patch of `KernelEngine` | — | Open |
| Fix: `writeComponent` stores a NaN as 0 in an integer depth. The result was undefined | Patch of `Image` | — | Open |
| Fix: the Metal backend refuses a row length that is no whole number of pixels. Metal copied such a frame with wrong pixels and no error | Patch of `MetalKernelBackend` | To be checked | Open |
| `AlphaConversion`: straight frames to premultiplied 32-bit float and back, on the CPU and on a GPU | `gpu/AlphaConversion`, `kernels/GripAlphaConvert.slang` | Open | Open |
| Fix: a watermark reads the channel order of the frame. It colored BGRA and ARGB frames wrongly | Patches of `Watermark` and `MetalWatermark` | — | Open |
| A watermark on GPU frames whose first row is the top one | Patch of `MetalWatermark` | — | Open |
| `PixelStage` and `ResampleStage` on GPU frames whose first row is the top one | Patches of `PixelStage`, `ResampleStage` | — | Open |
| The events of `OverlayControl` are virtual, so a control can stand in for another one | Patch of `Overlay` | — | Open |
| Tests of `Digest`, `Uuid`, `JsonValue`, `StringTable` on their own | `tests/core/` | — | Open. Its tests reach these tools through others |

## Found in FxGrip only

None yet. The port matrix (`Parity.md`) lists them.
