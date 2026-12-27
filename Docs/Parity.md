# AEGrip Port Matrix

Date: 2026-12-26, after plan step 6. OfxGrip at the pin of `scripts/tools.json`.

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
| Kernel manifest | Planned, step 7 | Part of the FxGrip adapter |
| CPU and Metal kernel backends | Done | Step 3 |
| CUDA, Vulkan, and OpenCL backends | Open | CUDA follows after 0.1. Neither Adobe host offers OpenCL or Vulkan frames |
| Overlay model, overlay point and path | Done | Step 6. Drawn with Drawbot, against the mini host. A path parameter's mask follows in step 7 |
| Curve, gradient, parameter type, property list, rules | Done | Step 3. The kernel metadata uses them |
| Pixel stage, resample stage | Planned, step 7 | The kernels of the blend and transform effects |
| Histogram, divider, banner and view data | Planned, step 7 | |
| Text image, watermark, live image, font catalog | Planned, step 7 | |
| Image and frame compression, shared files, folder watching | Planned, step 7 | |
| Value dictionary, frame data, path data | Planned, step 7 | |
| FMM, particles, simulation store, Space math | Planned, step 7 | See the note on Space in section 4 |

## 2. Host and effect model

| Part | Status | AEGrip's counterpart |
| --- | --- | --- |
| Quirks registry, host profile | Done | `Quirk`, `HostProfile`, `Capability` |
| Host probe | Done against the mini host | The bridge fills `HostProfile` at global setup |
| Effect descriptor | Done | `EffectDescriptor`, `deriveFlags` |
| Plug-in registry, registration | Done against the mini host | `AEGRIP_EFFECT`, `aegrip_add_plugin`, and the PiPL step. One effect per binary |
| Effect base class (`ImageEffect`, `FxGripTileableEffect`) | Done against the mini host | `Effect` |
| One object per instance | Replaced | `Instance` as an argument. The adapters supply the per-instance form |
| Parameter declaration and set | Done | `ParamDeclarations`, `ParamTable` |
| Parameter reading and writing | Done against the mini host | `ParamReader`, `ParamWriter`, `ParamAppearance` |
| Custom and interpolated values | Done | `ArbitraryType` |
| Instance state codec, plug-in state coder | Done | `Instance`, `FlatType` |
| Render snapshot | Done | `RenderSnapshot`, without a codec because it is never saved |
| Render frame, input images | Done against the mini host | `RenderFrame`, `FrameImage`, `FrameKernel`, on the CPU and Metal in After Effects and in Premiere Pro |
| Clip preferences | Replaced | The descriptor's flags and Premiere's pixel formats |
| Host threading | Done against the mini host | `ThreadingService` on After Effects' iterate suite, and on threads of its own in Premiere Pro (Q-PPRO-008) |
| Effect lock | Replaced | Hooks are `const`, and an `Instance` belongs to one command |
| Versioning, upgrade hook | Planned, step 7 | `Instance::storedVersion` is its base |
| Data shared among instances' renders | Done | `SharedCache`, new in AEGrip |

## 3. Parameter types

| Type | Status | Note |
| --- | --- | --- |
| Float, integer, percent, angle, toggle, menu, color, point, group, push button | Done | |
| 3D point | Done | After Effects only |
| Color with alpha | Planned, step 7 | A color and a slider, as in FxGrip's linked form (Q-ADOBE-ANY-008) |
| String, font menu, gradient, curve, histogram | Planned, step 7 | An arbitrary value with an effect control |
| Image reference | Replaced | A layer parameter |
| Path | Done for the declaration | Reading a mask follows in step 7, with the path tools |
| Hidden parameter mirror, flag cache | Replaced | The host answers for its parameters |

## 4. Features

| Part | Status | Note |
| --- | --- | --- |
| Visibility rules, meta and tags, presets, localization | Planned, step 7 | |
| Licensing, providers, StoreKit, FxFactory | Planned, step 7 | |
| About, debug menu, instance tracker, regression, telemetry | Planned, step 7 | |
| Analysis, object tracking | Planned, step 7 | Q-AE-014 |
| Inference | Planned, step 7 | |
| Space, SceneKit, RealityKit, physics bake | Open | OfxGrip's own port is partial. Take FxGrip's code at `116da82` or later. Earlier code transposes the host's matrices, draws upside down, gives the layer plane the wrong size, and reverses RealityKit's depth. Check OfxGrip's port for the same faults first |
| Channel relay, native window | Planned, step 7 | |
| Editors for curve, gradient, histogram, and tracker options | Planned, step 7 | `EffectControl` in a parameter's row, or a native window |
| Web view, video view | Open | Drawbot draws no native view. A native window can |

## 5. Archetypes

| Part | Status | Note |
| --- | --- | --- |
| Filter, kernel, transform, inference effects | Planned, step 7 | |
| Generator | Planned, step 7 | Neither host has a generator type (Q-AE-015, Q-PPRO-021). An effect on a solid takes its place |
| Transition | Open | After Effects has none (Q-AE-015). Premiere's entry follows after 0.1 |
| Retimer | Open | An effect cannot change a clip's length |
| Multi-plane effect | Impossible | Neither host gives an effect the planes of an image |
| Components: transform parameters, mask mix, shutter, priority, channel select | Planned, step 7 | |

## 6. Parts of one host

| Part | Status | Note |
| --- | --- | --- |
| Final Cut Pro documents, workflow extension | Impossible | They reach Final Cut Pro only |
| Resolve, Nuke, and Natron extensions, OpenFX suites, property sets | Impossible | They reach OpenFX hosts only |
| C interface and Rust crate | Open | Not in the contents of 0.1 |
