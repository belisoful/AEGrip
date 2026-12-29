# AEGrip Port Matrix

Date: 2026-12-27, after plan step 9. OfxGrip at the pin of `scripts/tools.json`.

The matrix lists the parts of FxGrip and OfxGrip and what AEGrip does with each. Plan step 9 closed it. A new part
of either library gets a row when it is found. OfxGrip's `Docs/Parity.md` maps FxGrip's classes to OfxGrip's names, so
a row here uses OfxGrip's name and adds FxGrip's where the two differ.

The rows come from the file lists and OfxGrip's matrix. They are not an audit of behavior.

| Status | Meaning |
| --- | --- |
| Done | The part exists in AEGrip and has unit tests. No Adobe host has run it. "Against the mini host" names the parts that AEGrip's own test host drives. |
| Replaced | Adobe's API or an AEGrip part answers the need another way. |
| Impossible | Adobe hosts offer no way to do it. The row states why. |
| After 0.1 | The part is not in the contents of 0.1 (`Plan.md`, section 3). The row states why, and what serves until then. |

## 1. Tools

| Part | Status | Note |
| --- | --- | --- |
| Codec, Color gamut, Digest, Error, Image, JSON value, Services, String table, Timecode, Transform2D, Types, UUID, Value | Done | Step 1, taken from OfxGrip |
| Kernel layout, tile, geometry, metadata, catalog, values, builds, and engine | Done | Step 3. Channel order, row direction, and 16-bit range are new |
| Kernel manifest | Done | Step 7. Part of the FxGrip adapter |
| CPU and Metal kernel backends | Done | Step 3 |
| CUDA backend | After 0.1 | It serves Windows, as DirectX 12 does. The Mac has Metal |
| Vulkan and OpenCL backends | Impossible | Neither Adobe host gives an effect such frames |
| Overlay model, overlay point and path | Done | Step 6. Drawn with Drawbot, against the mini host |
| Curve, gradient, parameter type, property list, rules | Done | Step 3. The kernel metadata uses them |
| Pixel stage, resample stage | Done | Step 8. The kernels of the blend and transform effects, on the CPU and Metal |
| Histogram, divider | Done | Step 7 |
| Banner and view data | Done | Step 9. A banner, a status, and a capsule are caption rows |
| Watermark, font catalog | Done | Step 7. The watermark is drawn on the CPU and with Metal |
| Text image, picture over a frame, live image | Done | Step 9. `gpu/FrameExtras`, on the CPU and Metal |
| Shared files, folder watching | Done | Step 7 |
| Image and frame compression | Done | Step 9. The Mac's and the Windows codecs are tested. The Linux files have not been compiled |
| Value dictionary, path data, interpolation of custom text | Done | Step 7 |
| Frame data | Done | Step 9. Used by analysis |
| Overlay canvas and views: `ViewContent`, dialogs, native window, media view, list of allowed sites | Done | Step 9. The Mac and the Windows part are tested, in test programs. The media view exists on the Mac only, in OfxGrip too |
| Object tracker with Apple's Vision | Done | Step 9. macOS only |
| Inference: requests, memory and disk caches, the InferKit backend | Done | Step 9. The tests use backends of their own, without a real model |
| Instance channel | Done | Step 9 |
| FMM, particles, interaction, simulation store, Space math, scene, scene kernel | Done | Step 9 |
| Class names per bundle | Done | Step 9. Two plug-ins in a host define different Objective-C classes |
| Fragment shader effects (`FxGripShaderEffect`) | Replaced | Kernel effects. OfxGrip has no port either |
| File log | Replaced | `systemLog` writes to the system's log |

## 2. Host and effect model

| Part | Status | AEGrip's counterpart |
| --- | --- | --- |
| Quirks registry, host profile | Done | `Quirk`, `HostProfile`, `Capability` |
| Host probe | Done against the mini host | The bridge fills `HostProfile` at global setup |
| Effect descriptor | Done | `EffectDescriptor`, `deriveFlags` |
| Plug-in registry, registration | Done against the mini host | `AEGRIP_EFFECT`, `aegrip_add_plugin`, and the PiPL step. One effect per binary |
| Effect base class (`ImageEffect`, `FxGripTileableEffect`) | Done against the mini host | `Effect` |
| One object per instance | Replaced | `Instance` as an argument. The OfxGrip adapter supplies one object per applied effect, against the mini host |
| Parameter declaration and set | Done | `ParamDeclarations`, `ParamTable` |
| Parameter reading and writing | Done against the mini host | `ParamReader`, `ParamWriter`, `ParamAppearance` |
| Writing and removing keyframes, preset animations | Done against the mini host | `setKeys` and `editKeys`, and the calls of both adapters. After Effects only |
| Moving the playhead, the instances beside this one | Done against the mini host | `movePlayhead` and `effectStarts`. After Effects only. Adobe gives the times of the other layers, and no way to reach their objects |
| A view of the effect's own among the controls | Done against the mini host | `createCustomView` of the FxGrip adapter. The content draws with Drawbot, because an Adobe panel hosts no native view |
| The entries of a menu at run time | Done against the mini host | `ParamAppearance::setEntries`. After Effects only, and no more rows than the declaration has |
| Custom and interpolated values | Done | `ArbitraryType` |
| Instance state codec, plug-in state coder | Done | `Instance`, `FlatType` |
| Render snapshot | Done | `RenderSnapshot`, without a codec because it is never saved |
| Render frame, input images | Done against the mini host | `RenderFrame`, `FrameImage`, `FrameKernel`, on the CPU and Metal in After Effects and in Premiere Pro |
| Context and clip descriptors, parameter builders, components | Done against the mini host | Step 8, in the OfxGrip adapter |
| Action hooks (region of definition, regions of interest, frames needed, identity, changes) | Done against the mini host | Step 8, in the OfxGrip adapter |
| `describeToHost`, `hostAction`, `syncPrivateData`, `purgeCaches`, edit and sequence hooks | Replaced | Adobe has no such action. The descriptor, the commands, and the host's own cache take their place |
| Clip preferences | Replaced | The descriptor's flags and Premiere's pixel formats |
| Host threading | Done against the mini host | `ThreadingService` on After Effects' iterate suite, and on threads of its own in Premiere Pro (Q-PPRO-008) |
| Effect lock | Replaced | Hooks are `const`, and an `Instance` belongs to one command. `lockMembers` works in the OfxGrip adapter |
| Versioning, upgrade hook | Done against the mini host | `Versioning`. A render of an old project migrates its values in memory, and the first edit stores them |
| Data shared among instances' renders | Done | `SharedCache`, new in AEGrip |

## 3. Parameter types

| Type | Status | Note |
| --- | --- | --- |
| Float, integer, percent, angle, toggle, menu, color, point, group, push button | Done | |
| 3D point | Done | After Effects only |
| Color with alpha | Done against the mini host | Step 7, in the FxGrip adapter. A color and a slider, as in FxGrip's linked form (Q-ADOBE-ANY-008) |
| String, gradient, curve, histogram | Done against the mini host | Step 7. An arbitrary value that a preset, a target preset, or code sets. Step 9 adds its editor in the row, against the mini host. In Premiere Pro the row stays empty until a live run shows that custom controls work (Q-PPRO-006) |
| Font menu, random number | Done against the mini host | Step 7. The font menu keeps the family's name in a hidden value |
| Image reference | Replaced | A layer parameter |
| Section, divider, status, capsule, progress, tracking opacity | Done against the mini host | Step 9. Rows that take no input |
| Object tracker | Done against the mini host | Step 9. An arbitrary value with an editor in its row |
| Web view, video view, live image | Done against the mini host | Step 9. A button opens the view in a window. An Adobe panel hosts no native view |
| Path | Done against the mini host | A render reads the mask as `PathData` |
| Hidden parameter mirror, flag cache | Replaced | The host answers for its parameters |

## 4. Features

| Part | Status | Note |
| --- | --- | --- |
| Visibility rules, localization | Done against the mini host | Step 7. Native features, also in the FxGrip adapter |
| Meta and tags, presets | Done against the mini host | Step 7, in the FxGrip adapter. A preset saved in FxGrip opens. A menu shows a new preset after the host starts again |
| Licensing, providers, StoreKit, FxFactory | Done against the mini host | Step 7. The tests use the static provider and recorded StoreKit data. No store has answered an Adobe host |
| About, debug menu, instance tracker | Done against the mini host | Step 7 |
| Regression, telemetry | Done | Step 7, in the FxGrip adapter |
| Analysis | Done against the mini host | Step 9. `Analysis`, in both adapters. After Effects only. It may get frames of preview resolution (Q-AE-014). Premiere Pro gives an effect no frames outside a render |
| Object tracking | Done against the mini host | Step 9, in the FxGrip adapter. The analysis pass is tested with a tracker of the test's own, and Vision in unit tests |
| Inference: images, generated movies | Done against the mini host | Step 9. `Inference`, in both adapters, on the CPU. As in OfxGrip, no decoder of the movie is included: a subclass reads the frame |
| Space with particles, physics bake | Done against the mini host | Step 9. `Space` and `PhysicsBake`, in both adapters. The scene kernel draws on the CPU and Metal. The camera and the lights come from the composition or from parameters |
| SceneKit engine | Done | Step 9. macOS only. It draws CPU frames |
| RealityKit engine | After 0.1 | OfxGrip has no port to take. The scene kernel and SceneKit draw meanwhile, and `SceneEngine` takes another engine |
| Channel relay, native window | Done against the mini host | Step 9. `Channel` and `EffectWindow`. A message waits for the user's next change of the effect, because Adobe takes a value at no other time |
| Editors for curve, gradient, histogram, text, and tracker options | Done against the mini host | Step 9. `ContentControl` in a parameter's row, drawn with Drawbot |
| Overlay parts named by a manifest | Replaced | The manifest states `overlay`, and the author's `createOverlay` makes the parts, as in OfxGrip |

## 5. Archetypes

| Part | Status | Note |
| --- | --- | --- |
| Filter, kernel effect | Done against the mini host | Step 7. `Effect` and `KernelEffect` of the FxGrip adapter, with declared frames, placements, draw areas, and computed values and images |
| Filter, transform, generator, transition, and their kernel forms, with OfxGrip's names | Done against the mini host | Step 8, in the OfxGrip adapter |
| Transform effect in the FxGrip adapter | Replaced | FxGrip's model has no such base. The resample stage is a tool any effect can run |
| Component parameters in the FxGrip adapter | Replaced | They belong to OfxGrip's model. The manifest and the native features answer the need |
| Inference effects, Space effects | Done against the mini host | Step 9, in both adapters |
| Generator | Replaced | An effect that reads no input, in both adapters. Neither host has a generator type (Q-AE-015, Q-PPRO-021). An effect on a solid takes its place |
| Transition | Replaced | A filter with a second layer and a slider. After Effects has no transition type (Q-AE-015) |
| An entry in Premiere Pro's list of transitions | After 0.1 | It needs Premiere's own registration, which only a live host can check |
| Retimer | Replaced | `RetimerEffect` of the OfxGrip adapter is a filter that shows its layer at another time, against the mini host. An effect cannot change a clip's length |
| Paint effect | Impossible | Adobe's own paint tools reach no effect |
| Multi-plane effect | Impossible | Neither host gives an effect the planes of an image |
| Components: transform parameters, mask mix, shutter, priority, channel select, unpremultiply, visibility, color space menu, font menu, generator extent | Done against the mini host | Step 8, in the OfxGrip adapter |

## 6. Parts of one host

| Part | Status | Note |
| --- | --- | --- |
| Final Cut Pro documents, workflow extension | Impossible | They reach Final Cut Pro only |
| Resolve, Nuke, and Natron extensions, OpenFX suites, property sets | Impossible | They reach OpenFX hosts only |
| Premiere Pro's clip and sequence facts | Done against the mini host | `PreRender::clip` and `ParamEdit::clip`: name, file, speed, place, timecode, and sequence time |
| C interface and Rust crate | After 0.1 | Not in the contents of 0.1. The C++ API is the only one until the developer asks for another |
| Final Cut Pro's document capture (`FxGripFCPXMLAPI`) | Replaced | A preset with keyframes. Premiere Pro takes no keyframes from an effect, so such a preset applies its values there |
