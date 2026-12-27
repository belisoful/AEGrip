# AEGrip Port Matrix

Date: 2026-12-27, after plan step 8. OfxGrip at the pin of `scripts/tools.json`.

The matrix lists the parts of FxGrip and OfxGrip and what AEGrip does with each. Plan step 9 closes it:
no row then reads Planned or Open. OfxGrip's `Docs/Parity.md` maps FxGrip's classes to OfxGrip's names, so
a row here uses OfxGrip's name and adds FxGrip's where the two differ.

The rows come from the file lists and OfxGrip's matrix. They are not an audit of behavior.

| Status | Meaning |
| --- | --- |
| Done | The part exists in AEGrip and has unit tests. No Adobe host has run it. "Against the mini host" names the parts that AEGrip's own test host drives. |
| Planned | The part has a plan step. |
| Replaced | Adobe's API or an AEGrip part answers the need another way. |
| Impossible | Adobe hosts offer no way to do it. The row states why. |
| Open | No decision exists yet. |

## 1. Tools

| Part | Status | Note |
| --- | --- | --- |
| Codec, Color gamut, Digest, Error, Image, JSON value, Services, String table, Timecode, Transform2D, Types, UUID, Value | Done | Step 1, taken from OfxGrip |
| Kernel layout, tile, geometry, metadata, catalog, values, builds, and engine | Done | Step 3. Channel order, row direction, and 16-bit range are new |
| Kernel manifest | Done | Step 7. Part of the FxGrip adapter |
| CPU and Metal kernel backends | Done | Step 3 |
| CUDA, Vulkan, and OpenCL backends | Open | CUDA follows after 0.1. Neither Adobe host offers OpenCL or Vulkan frames |
| Overlay model, overlay point and path | Done | Step 6. Drawn with Drawbot, against the mini host |
| Curve, gradient, parameter type, property list, rules | Done | Step 3. The kernel metadata uses them |
| Pixel stage, resample stage | Done | Step 8. The kernels of the blend and transform effects, on the CPU and Metal |
| Histogram, divider | Done | Step 7 |
| Banner and view data | Planned, step 9 | A banner shows its title as a row that takes no input |
| Watermark, font catalog | Done | Step 7. The watermark is drawn on the CPU and with Metal |
| Text image, live image | Planned, step 9 | |
| Shared files, folder watching | Done | Step 7 |
| Image and frame compression | Planned, step 9 | |
| Value dictionary, path data, interpolation of custom text | Done | Step 7 |
| Frame data | Planned, step 9 | Used by analysis |
| FMM, particles, simulation store, Space math | Planned, step 9 | See the note on Space in section 4 |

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
| String, gradient, curve, histogram | Done as a value | Step 7. An arbitrary value that a preset, a target preset, or code sets. Its editor in the row follows in step 9 |
| Font menu, random number | Done against the mini host | Step 7. The font menu keeps the family's name in a hidden value |
| Image reference | Replaced | A layer parameter |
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
| Analysis, object tracking | Planned, step 9 | Q-AE-014 |
| Inference | Planned, step 9 | |
| Space, SceneKit, RealityKit, physics bake | Open | OfxGrip's own port is partial. Take FxGrip's code at `116da82` or later. Earlier code transposes the host's matrices, draws upside down, gives the layer plane the wrong size, and reverses RealityKit's depth. Check OfxGrip's port for the same faults first |
| Channel relay, native window | Planned, step 9 | |
| Editors for curve, gradient, histogram, and tracker options | Planned, step 9 | `EffectControl` in a parameter's row, or a native window |
| Web view, video view | Open | Drawbot draws no native view. A native window can |

## 5. Archetypes

| Part | Status | Note |
| --- | --- | --- |
| Filter, kernel effect | Done against the mini host | Step 7. `Effect` and `KernelEffect` of the FxGrip adapter, with declared frames, placements, draw areas, and computed values and images |
| Filter, transform, generator, transition, and their kernel forms, with OfxGrip's names | Done against the mini host | Step 8, in the OfxGrip adapter |
| Transform effect in the FxGrip adapter, inference effects | Planned, step 9 | |
| Generator | Planned, step 9 | An effect of the FxGrip adapter can declare the kind and read no input. Neither host has a generator type (Q-AE-015, Q-PPRO-021). An effect on a solid takes its place |
| Transition | Open | In the OfxGrip adapter it is a filter with a second layer and a slider. After Effects has none (Q-AE-015). Premiere's entry follows after 0.1 |
| Retimer, paint effect | Impossible | An effect cannot change a clip's length, and Adobe's own paint tools reach no effect |
| Multi-plane effect | Impossible | Neither host gives an effect the planes of an image |
| Components: transform parameters, mask mix, shutter, priority, channel select, unpremultiply, visibility, color space menu, font menu, generator extent | Done against the mini host | Step 8, in the OfxGrip adapter |

## 6. Parts of one host

| Part | Status | Note |
| --- | --- | --- |
| Final Cut Pro documents, workflow extension | Impossible | They reach Final Cut Pro only |
| Resolve, Nuke, and Natron extensions, OpenFX suites, property sets | Impossible | They reach OpenFX hosts only |
| C interface and Rust crate | Open | Not in the contents of 0.1 |
