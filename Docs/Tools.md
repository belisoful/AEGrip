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

The Windows views, the tool window, and the window thread are the units under `win/`. `src/win/Dialogs.cpp` is
AEGrip's own.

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
| `FlatType`: an author's value type as versioned, checked bytes | `core/FlatType` | Open | Done, in `core/FlatType` |
| `SharedCache`: one computation for several render threads, within a memory budget | `core/SharedCache` | Open | Open |
| `ChannelOrder` (RGBA, ARGB, BGRA) and `BitDepth::UInt15`, a 16-bit depth with white at 32768 | Patches of `Types`, `Image`, `KernelPixels`, `LiveImage`, `MetalLiveImage` | Open | Open |
| `KernelDispatch::rowsAscend`: the row direction as a value of the dispatch | Patches of `KernelEngine`, the CPU and Metal backends, and `KernelScene` | — | Declined. Its hosts count rows upward |
| BGRA GPU frames, with the reorder joined to the color conversion | Patch of `KernelEngine` | — | Open |
| Fix: `writeComponent` stores a NaN as 0 in an integer depth. The result was undefined | Patch of `Image` | — | In work |
| Fix: the Metal backend refuses a row length that is no whole number of pixels. Metal copied such a frame with wrong pixels and no error | Patch of `MetalKernelBackend` | To be checked | In work, in the two copy functions of `MetalBackend`. AEGrip's patch needs a review at the next pin |
| `AlphaConversion`: straight frames to premultiplied 32-bit float and back, on the CPU and on a GPU | `gpu/AlphaConversion`, `kernels/GripAlphaConvert.slang` | Open | Open |
| Fix: a watermark reads the channel order of the frame. It colored BGRA and ARGB frames wrongly | Patches of `Watermark` and `MetalWatermark` | — | Open |
| A watermark on GPU frames whose first row is the top one | Patch of `MetalWatermark` | — | Declined with `rowsAscend` |
| `PixelStage` and `ResampleStage` on GPU frames whose first row is the top one | Patches of `PixelStage`, `ResampleStage` | — | Declined with `rowsAscend` |
| A live image of GPU frames whose first row is the top one | Patch of `MetalLiveImage` | — | Declined with `rowsAscend` |
| Fix: the Metal backend releases a short string without a C++ call through its tagged pointer, which is undefined | Patch of `MetalBackend` | — | In work |
| `Dialogs`: a line of text and a menu, asked by a view | `core/Dialogs`, `mac/Dialogs` | Open | Open |
| `FrameExtras`: a picture, a text, and a live image on any frame, without an effect type | `gpu/FrameExtras` | — | Open. OfxGrip has the functions in its render layer |
| The events of `OverlayControl` are virtual, so a control can stand in for another one | Patch of `Overlay` | — | Done, `fe74469` |
| `PerInstance`: an object for each applied effect, found by its identifier | `ae/features/PerInstance` | — | Not needed. OfxGrip has an object per instance |
| `PathText`: a path as UTF-8 text and back. On Windows `path.string()` uses the system's code page, which changes or refuses other characters | `core/PathText`, with patches of `Preset`, `Presets`, `InferenceDiskCache`, `InstanceChannel`, `LicensingProviders`, `SharedFile`, `StoreKitLicensing`, `StringTable`, `FxFactoryLicensing`, `InferKitBackend` | — | Done, `e3ffbda`. `pathFromText` for presets, license folders, and InferKit is open there |
| Fix: `pathFromText` takes text that is no UTF-8. A path made from a `u8string` throws for it on Windows | `core/PathText` | — | Open. The form is agreed |
| Tests of `Digest`, `Uuid`, `JsonValue`, `StringTable` on their own | `tests/core/` | — | Open. Its tests reach these tools through others |

### Found by the code audit of step 10

The audit read AEGrip. The columns state what a reading of the other repository shows. Nothing was run there.

| Fix | Files | FxGrip | OfxGrip |
| --- | --- | --- | --- |
| A step of a physics bake belongs to the simulation it was made for. A changed simulation showed old steps, and clearing them deleted the files of a duplicate | `SimulationStore`, `SceneEngine.hpp`, `SceneKitEngine.mm` | To be checked | Open |
| A SceneKit scene whose stored steps cannot bring it back is simulated every time. A replay put a body without a name back at its start | `SceneKitEngine.mm`, `SceneEngine.hpp` | Fixed there, `f1d4a47` | Done, `97f7442`. AEGrip took it over |
| A SceneKit simulation takes exactly the steps since its start. The first update moved the bodies already, and by several steps for a start other than zero | `SceneKitEngine.mm` | Found there first | Done, `fede742`. AEGrip took it over without `simulationStart` |
| The signature of an inference tells every two values apart. Two close numbers shared one cached result | `src/ofx/archetypes/InferencePass.cpp` there | To be checked | Open |
| A frame over 16384 pixels on a side gives an error. Metal ended the process | `MetalBackend`, `MetalKernelBackend`, `SceneKitEngine.mm` | To be checked | Open |
| The Metal buffer pool has a limit, and its contexts end before the process does | `MetalBackend` | To be checked | Open |
| A short buffer is copied without a read past its end | `MetalBackend` | To be checked | Open |
| A failed or stopped loop of the host fails the render. A sample coordinate that is not a number reads the edge | `CpuKernelBackend`, `PixelStage` | — | Open |
| A blend at weight 0 keeps the first image where the second one is infinite | `PixelStage` | — | Open |
| A particle far outside the frame stays inside the memory of the frame | `SceneEngine.cpp` | — | Open |
| A trial, an offline grace, and a license with an end are asked again while the effect runs | `src/ofx/features/Licensing.cpp` there | To be checked | Open |
| A manifest member of another type gives an error with its path. It threw | `ManifestJson` | — | Open |
| A preset is saved whole or not at all | `Preset` | To be checked | Open |
| A preset's points and angles are read in the units of the framework that wrote the file | `Presets` | Open. It reads files of AEGrip and OfxGrip in its own units | Open, with its own units |
| A tag of the manifest that the user removed stays removed after the project opens again | `MetaExtension` | To be checked | Open |

| Numbers of a text read the same in every locale, and a number out of range is clamped | New `Number`, with `Curve`, `Gradient`, and `Histogram` editors, `Plist`, `Rules`, `Value`, `KernelValues`, `StoreKitTransaction`, `Timecode` | To be checked | Open |
| A file that several processes read is written whole or not at all | `SharedFile`, with `FrameData`, `InstanceChannel`, `LicensingProviders`, `StoreKitLicensing` | To be checked | Open |
| An identifier stored in a project names no file outside the spill folder | `FrameData` | To be checked | Open |
| A property list, a rule, and a dictionary have a limit for their nesting. Deep nesting ended the process | `Plist`, `Rules`, `ValueDictionary` | — | Open |
| Text of a property list is valid XML and UTF-8 in both directions | `Plist` | — | Open |
| A tracker's smoothing of any size stays inside its samples | `ObjectTrackerData` | To be checked | Open |
| An image's byte count and the stated length of compressed data are checked before memory is reserved. Two components keep their values in a lossy codec | `ImageCompression`, `CompressedImage`, `ImageIOCodecs`, `LinuxCompression`, `WicCodecs` | To be checked | Open |
| A license key that unlocks nothing leaves the license that works. No license is valid without a secret, and a line break in a field is refused. The license entry shows its folder | `LicensingProviders` | To be checked | Open. Its licensing feature calls the new `setReveal` |
| Dates read their time zone, and an unreadable expiry is an error | `LicensingSeam`, `StoreKitLicensing` | To be checked | Open |
| The test of a failed preset save has a folder of its own in each build. Tests that run at once removed each other's files | `tests/core/PresetTests.cpp` | — | Done, `e3ffbda` |
| JSON of another type gives an error. It threw | `JsonValue`, `KernelMetadata`, `LicensingSeam`, `inference/InferKitBackend` | — | Open |
| A kernel's layout is checked against its own sizes. Its comments are read in linear time | `KernelLayout`, `KernelMetadata` | To be checked | Open |
| A stale record of the channel is the file that goes. A time far in the future counts as stale | `InstanceChannel` | To be checked | Open |
| Every value that a type encodes decodes again | `FrameData`, `Curve`, `Gradient`, `Path`, `UrlWhitelist`, `ValueDictionary` | — | Open |
| A comparison with a NaN is false | `Rules` | To be checked | Open |
| `floatToHalf` keeps a NaN. It gave infinity | `Image` | — | Open |
| A text keeps a key while one has it. A circular curve is finite at a tiny negative place | `StringTable`, `Curve` | To be checked | Open |
| A retimer's output covers both frames that it blends. A frame without pixels in the area counts as transparent. It was replaced by the other frame | `RetimerEffect` | — | Open |
| The layer check finds a forbidden relative include whatever the root's spelling is. On Windows a short name such as `RUNNER~1` can hide one | `cmake/AEGripCheckLayers.cmake` | — | Open |

`FrameData` and `InferenceDiskCache` store another form since these fixes. AEGrip writes version 2 of both and refuses version 1.

`SceneEngine` and `SceneKitEngine` read and write the channel order of a frame. That fix belongs to `ChannelOrder` above.

## Found in FxGrip only

None. The port matrix (`Parity.md`) lists every part.
