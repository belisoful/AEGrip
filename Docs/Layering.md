# AEGrip Layering

Date: 2026-12-27. Status: in work. `Plan.md` holds the scope of 0.1, the steps, and the decisions.

## 1. Purpose

AEGrip is a C++20 framework for After Effects and Premiere Pro effects. It is tuned to Adobe's effect
API the way FxGrip is tuned to FxPlug and OfxGrip to OpenFX (D-008). Its public API uses Adobe's
concepts and Adobe's names for them. Two adapters sit on top of it. One offers FxGrip's model, and the
other offers OfxGrip's.

### Sources and their weight

| Mark | Source |
| --- | --- |
| Guide | Adobe's After Effects C++ SDK guide, ae-plugins.docsforadobe.dev, read 2026-12-26 |
| Premiere SDK | The Premiere Pro 26.0 C++ SDK and its guide, in `local/` |
| Q-… | The host quirks registry. Every After Effects and Premiere entry there is `reported`: it comes from other projects, and no host has confirmed it |

No Adobe host is installed on the development Mac. Every statement here about a host's behavior
waits for a live test.

## 2. Layers

```
  adapters/fxgrip                     adapters/ofxgrip
  FxGrip's vocabulary on Adobe        OfxGrip's vocabulary on Adobe
 ─────────────────────────────────────────────────────────────────────
  ae/   the native framework, and what an After Effects author uses
    features     licensing, versioning, visibility, menus, ...
    effect       descriptor, parameters, sequence data,
                 pre-render, render, arbitrary data
     ui          events, Drawbot, effect controls
    host         profile, quirks
 ─ ─ ─ ─ ─ ─ ─ ─ ─ everything above compiles without the SDK ─ ─ ─ ─ ─
    bridge       entry points, selectors, suites     (Adobe's headers)
 ─────────────────────────────────────────────────────────────────────
  tools   core/ · gpu/ · mac/                 stores
```

Rules:

- A layer includes only the layers below it. A build check enforces it, as in OfxGrip.
- The tools and the stores hold no Adobe, FxGrip, or OpenFX type.
- Only `src/ae/bridge/`, `include/aegrip/raw/`, and the mini host include an Adobe header. The bridge
  implements interfaces that `effect`, `ui`, and `host` declare, so those parts never call it by name.
- An adapter uses only the public `ae/` API. A need for a private path shows a gap in `ae/`, and the
  gap is fixed there.
- The two adapters never include each other. Code that both need lies in `adapters/shared`.

### 2.1 Why Adobe's headers stay in one place

Adobe's Developer Terms (18 June 2024) allow a developer to use and reproduce the SDK for developing
and testing plug-ins, and to distribute it only inside a plug-in in object code form (section 4.1).
They forbid repackaging its parts (6.3) and passing on rights in it (6.8). So no Adobe header enters a
public repository. This is a reading of the terms, not legal advice, and the SDK download may carry
its own license file.

The split has three effects:

- The public headers compile without the SDK. An author's effect declares and renders without
  including an Adobe header.
- The tools, the parameter model, the snapshot, and the state codec build and run their tests on a
  machine without the SDK, including public CI and Linux.
- An author who needs Adobe's own structures includes `aegrip/raw/…`, which requires the SDK.

## 3. The native layer

### 3.1 Objects and lifetimes

After Effects gives an effect no stable instance object. It keeps sequence data for each applied
effect, copies that data for render threads, and calls one entry point with a selector. AEGrip follows
that shape:

| Object | One per | Written when | Read when |
| --- | --- | --- | --- |
| `Effect` (the author's class) | Effect and process | `GLOBAL_SETUP` and `PARAMS_SETUP`, on the main thread | Every selector. All other hooks are `const` |
| Sequence data (the author's struct) | Applied effect, copied per render | Sequence setup and resetup, user changes, events | Render reads it through a `const` reference |
| Shared state | Instance ID, in a process registry | Any thread, under its own lock | Any thread |
| `RenderSnapshot` | Render request | Built once in pre-render | Render |

An `Effect` holds no per-instance data. Its hooks receive the instance as an argument. The compiler
then enforces most of D-003: a render hook that writes a member does not compile.

This differs from OfxGrip, where the author's object is one instance. OpenFX gives a plug-in an
instance handle that lives as long as the instance. Adobe does not.

### 3.2 Selectors

| Selector | Hook | Thread (Guide) | May write |
| --- | --- | --- | --- |
| `GLOBAL_SETUP`, `GLOBAL_SETDOWN` | `setup`, `teardown` | Main, never beside another selector | The effect |
| `PARAMS_SETUP` | `declareParams` | Main | The effect's handles |
| `SEQUENCE_SETUP`, `RESETUP`, `SETDOWN` | `sequenceCreated`, `sequenceRestored`, `sequenceDestroyed` | Any | Sequence data |
| `SEQUENCE_FLATTEN`, `GET_FLATTENED_SEQUENCE_DATA` | The framework's codec | Any | Nothing of the author's |
| `USER_CHANGED_PARAM` | `paramChanged` | Main | Parameters, sequence data |
| `UPDATE_PARAMS_UI` | `updateParamsUI` | Main | Appearance only. The guide forbids sequence data writes here |
| `EVENT` | The `ui` part | Main | Parameters, in click, drag, and key events |
| `ARBITRARY_CALLBACK` | The parameter's value type | Any | The value |
| `SMART_PRE_RENDER` | `preRender` | Any, concurrent | The snapshot |
| `SMART_RENDER`, `SMART_RENDER_GPU` | `render` | Any, concurrent | The output |
| `RENDER` | `render` | Any, concurrent | The output. Premiere only |
| `GPU_DEVICE_SETUP`, `SETDOWN` | The kernel engine | Unknown | The device state |
| `ABOUT`, `DO_DIALOG` | `about`, `options` | Main | Sequence data |
| `GET_EXTERNAL_DEPENDENCIES`, `COMPLETELY_GENERAL`, `QUERY_DYNAMIC_FLAGS` | A hook each | Main | — |
| Audio selectors | None | — | Out of scope |

- The bridge decodes a selector into a closed `Command` enum. `aegrip/raw/EntryArguments.hpp` gives an
  author Adobe's own arguments.
- Each entry point has one catch boundary. It turns an exception into an error code and a message for
  the host. A cancelled render returns the host's interrupt code and shows no message.
- An unknown selector returns success without an action.
- An author can see each command before the framework acts on it, through `Effect::command`.
- A failure keeps the host's own error code where the host reported it. The message names the effect.

### 3.3 One declaration, and the PiPL

After Effects reads the effect's name, match name, version, and out-flags from a PiPL resource before
it runs any code. The flags that `GLOBAL_SETUP` returns must match it (Guide, Q-AE-006).

- `EffectDescriptor` is the only declaration. The author states intent, such as "renders 32-bit float"
  or "reads layers at other times". The framework derives the flags.
- The build runs the declaration once in a small tool, which writes the resource in two forms. On the Mac, Apple's
  `Rez` compiles the source with Adobe's own template. On Windows the resource script takes the finished bytes from a
  file, because the resource compiler changes bytes from 0x80 on in a string (Q-ADOBE-ANY-003). Adobe's PiPL tool
  is not used. Its output for the samples was compared on Windows on 2026-12-28, and AEGrip writes the same bytes.
  A test compares both of AEGrip's forms, property by property.
- One Windows resource serves x64 and ARM. The ARM build cannot run its own tools on an x64 machine, so it takes the
  bytes from the finished x64 build (`AEGRIP_PIPL_DIR`).
- The same declaration answers `GLOBAL_SETUP` and Premiere's registration function
  (`PluginDataEntryFunction2`).
- A build test decodes the finished resource and compares it with the runtime flags.

Flags that depend on each other are set together:

- Multi-frame rendering is on for every effect, with the flattened sequence data flags it requires.
  An effect can turn it off.
- SmartFX is on for every effect in After Effects. The plain render selector serves Premiere, which
  has no SmartFX.

On Windows a plug-in is the single file `<name>.aex`. An effect that needs files of its own, such as presets or string
tables, looks for them in the folder `<name>.plugin` beside it, with the layout of a Mac bundle.

A binary holds one effect. The guide calls several PiPLs in one binary possible and not recommended,
and says Premiere does not support them. The registry of effects is a table, so more than one is a
packaging change later.

### 3.4 Parameters

**Identity.** Adobe identifies a parameter by its index at run time and by its disk ID in a project.

- The author declares a disk ID for every parameter. It lies between 1 and 9999 (Guide).
- 9991 to 9999 belong to the framework, the range FxGrip and OfxGrip reserve.
- A duplicate ID, or one in the reserved range, fails the build's declaration step.
- The author never handles an index. A typed handle carries the disk ID, and the framework maps it to
  the index of the running host.
- A retired ID stays in the declaration as `retired(id)`, so it cannot be used again.

**Types.** Each has its Adobe name:

| Type | Value | Notes |
| --- | --- | --- |
| `FloatSlider` | `double` | Valid and slider ranges, precision, percent display |
| `Angle` | Degrees | |
| `Checkbox` | `bool` | |
| `Popup` | 1-based index, or the entry's key | Entries have stable keys. The host stores the index, so entries are only appended. A stored index without an entry reads as the default entry |
| `Color` | Float RGB | The control has no alpha |
| `Point` | Layer pixels, y down | |
| `Point3D` | Layer pixels, y down | After Effects only |
| `Layer` | A layer reference | Premiere shows a track menu (Q-PPRO-022) |
| `Path` | A mask reference | Premiere's support is unknown |
| `Arbitrary<T>` | The author's value type | Section 3.6 |
| `Topic` | — | A start and an end, each with a disk ID |
| `Button` | — | Reports a click in `paramChanged` |

- The two old slider types have no counterpart. The guide marks one unused and the other deprecated.
- Adobe has no integer, string, or curve type. `integerSlider` declares a float slider that shows no
  decimals and rounds on read. A string or a curve is an `Arbitrary` value.
- A name holds at most 31 bytes. A longer one fails the declaration step.
- A type that Premiere lacks keeps its place as a hidden parameter, so the indexes agree
  (Q-ADOBE-ANY-010).

**Writes.** The host accepts a new value in `USER_CHANGED_PARAM` and in click, drag, and key events
(Guide). A write object exists only in those hooks, so a write elsewhere does not compile. Whether
Premiere applies such a write is disputed (Q-PPRO-001). `HostProfile` holds the answer, and the
write returns an error where the host ignores it. `ParamChange` is that object, a `ParamWriter`.

**Appearance.** Hiding differs by host. After Effects needs a dynamic stream flag from the AEGP suites,
and Premiere takes the invisible flag (Q-AE-007, Q-PPRO-004). `ParamAppearance::hidden` covers both.
`ParamAppearance::setEntries` shows other labels in a menu, for a choice that depends on another one. A
project stores the row, so the declaration has as many rows as the longest list. Premiere Pro ignores new
labels, and the call returns an error there (Q-PPRO-003).

### 3.5 State

| State | Where it lives | Saved | Undo |
| --- | --- | --- | --- |
| Values the user edits | Parameters, including `Arbitrary` | Yes | Yes |
| Framework state that must follow undo | `InstanceState`: keyed bytes in a hidden `Arbitrary` parameter, disk ID 9998 | Yes | Yes |
| The author's sequence data | Sequence data, flat and versioned | Yes | No (Q-AE-011) |
| Results that can be computed again | Shared state, later the compute cache | No | — |

- **Flat bytes only.** Sequence data in a host handle is a header and encoded bytes. The host may move
  or copy it at any time (Q-ADOBE-ANY-011). The framework decodes it into the author's struct at each
  command. A hook that changes the struct gets a new handle and a new render, because After Effects
  copies the data to its render threads for that flag only.
- **Versions.** The struct has a version, and `Instance::storedVersion` states the stored one.
- **Unreadable data.** The effect starts with the default. The stored bytes stay until the author's code
  edits the data, so an older release does not destroy the data of a newer one. That holds for the
  author's part and for all of the bytes when AEGrip cannot read their form.
- **Render copies.** After Effects hands render a read-only copy. The framework reads it through the
  const sequence data suite. Premiere's render clones start without data. The opaque effect data
  suite shares one copy of the encoded bytes among the clones and the GPU filter. A change replaces the
  bytes for all of them, and so does data that the host brings back in `SEQUENCE_RESETUP`. A clone never
  registers data. One that comes before its effect has the default data until the effect registers its own.
  `sequenceDestroyed` runs when the last copy goes. The suite needs the Premiere Pro SDK. A build without
  it gives a clone the default data.
- **A save.** The host flattens the data of an effect that lives on, and sets it up again. No hook runs, and
  the clones keep the shared data in between. Each `sequenceCreated` and `sequenceRestored` has one
  `sequenceDestroyed`.
- **Shared state.** The instance ID is part of the sequence data. A duplicated layer starts with the
  same ID. An entry's key therefore includes a hash of the inputs, and a shared entry is correct for both
  layers. The framework gives the duplicate its own ID at the first user change. A flag in
  the data records that, and every copy the host saves starts without it.

### 3.6 Arbitrary data

`Arbitrary<T>` takes a value type with these operations. The framework answers all of Adobe's callbacks
from them:

| The type supplies | The framework answers |
| --- | --- |
| A default value | New |
| Copy and destroy, from C++ | Copy, dispose |
| `encode` and `decode` with a version | Flat size, flatten, unflatten |
| `interpolate` | Interpolate. Without it the parameter does not interpolate |
| `==`, and `<` if the type has an order | Compare |
| `toText` and `fromText`, optional | Print and scan, for copy and paste as text |

The host's handle holds a pointer to a heap object that never changes after it is made. A decode
failure gives the default value and logs an error. The handle keeps the stored bytes and gives them back
to the host until an edit replaces the value, so an older release does not destroy the value of a newer
one. That includes `InstanceState`.

### 3.7 Render

One pair of hooks serves four paths:

| | After Effects, CPU | After Effects, GPU | Premiere, software | Premiere, GPU filter |
| --- | --- | --- | --- | --- |
| `preRender` runs in | `SMART_PRE_RENDER` | `SMART_PRE_RENDER` | The start of `RENDER` | The dependency call, and again before `render` |
| Snapshot travels in | Pre-render data | Pre-render data | The stack | The stack |
| Parameters read by | Checkout at a time | Checkout at a time | Checkout at a time | Video segment suite, by index and time |
| Layers at other times | Checkout in pre-render | Checkout in pre-render | Checkout | Frame dependencies |
| Area | The requested rectangle | The requested rectangle | The whole frame, or one field | The whole frame |
| Frame | ARGB 8, 16, 32 float | BGRA 32 float | BGRA 8, 32 float | BGRA 16, 32 float |

- **`render`** gets a `RenderFrame`. It is constant, and its functions are safe on several threads.
- **`preRender`** reads parameters, requests layers, and states the output's rectangles. A request names
  a layer, a time, and an area, and returns a token. `render` reads pixels with the token only. That is
  Adobe's own rule: a layer not requested in pre-render is not available in render.
- **The rectangles.** `result` is what this request yields. `largestResult` is the largest possible
  output and must not depend on the request (Guide). The mini host checks both rules.
- **The snapshot** holds the parameter values, the time, the downsample factors, the quality, the field,
  the pixel aspect ratio, the bit depth, and the decoded sequence data. `render` has no other way to
  read a parameter (D-002).
- **Extra dependencies.** State outside the parameters that changes the picture goes into the host's
  cache key through `PreRender::dependsOn`. The framework adds the sequence data for an effect that
  states `mixesDependencies`, because the host then compares the key alone.
- **Same code, both calls.** In the GPU filter `preRender` runs twice for a frame. It is `const` and
  depends only on its arguments, so both runs agree.

**D-002 needs one change.** It says Premiere's GPU path reads parameters from a shadow copy in sequence
data. A shadow copy holds one value per parameter. A keyframed parameter would render with the wrong
value. Premiere's video segment suite reads a parameter at a time, and the framework knows the index of
every disk ID. So the GPU path reads the host's parameters, and the shadow copy is dropped. The
sequence data still reaches the GPU path through the opaque effect data suite.

**The GPU filter refuses what it cannot serve.** Premiere renders in software after an error from
`CreateInstance`, so a refusal is safe. The filter refuses a device that is not Metal, a parameter count other
than the declared one, sequence data out of its reach, and a value whose form Adobe does not document. A color is
such a value, so an effect with a color parameter renders in software until a live run shows the form.

**Whole frames in Premiere.** Premiere shows the frame and nothing beside it. The framework cuts the result to
the frame and makes the rest of the frame transparent black. The GPU filter keeps the size of its input frame.

**Fields.** In a native format a field has half the frame's rows. The vertical downsample factor is then half as
large, so a kernel that scales a length by `tile.pixelScale` treats a field like any other frame.

**Pixels.** AEGrip presents Adobe's pixels as they are and offers conversions:

- After Effects frames and Premiere's GPU frames start at the top row. Points and rectangles are y down.
- A 16-bit After Effects channel runs from 0 to 32768, not 65535. The tools name this depth
  `BitDepth::UInt15`.
- `PixelFormat` names the channel order and depth. `frame.forEachPixel` hands the author float RGBA, a
  `PixelF`. Rows run on the host's threads and stop when the host cancels.
- Color is straight, not multiplied by alpha. Adobe's samples and macros call the host's own transforms
  with straight alpha. `FrameImage::sample` weights by alpha. A live probe confirms it.
- Premiere also offers YUV frames. 0.1 declares BGRA only, and the host converts. YUV avoids that
  conversion and comes later.
- The Premiere guide says uncompressed frames start at the lower left. It does not say whether that holds
  for the frames an After Effects style effect receives. `HostProfile` holds the row order, the mini host
  tests both, and a live probe decides.

**Time.** `HostTime` is a value over a scale, as Adobe states it. Premiere's GPU filter counts ticks.
Conversions are exact, and the frame number is derived.

**GPU.** The kernel engine and the D-009 contract come from OfxGrip:

- An effect that has a Slang kernel gets the CPU path, the After Effects GPU path, and the Premiere GPU
  filter. The author states `rendersOnGpu`. `FrameKernel` runs the kernel's build for the frame's device,
  and fails with a clear message where the kernel has none.
- `KernelAlpha::Premultiplied` gives a kernel the color times its alpha, which it needs to filter or to blend. The
  frame stays straight: a pass converts the inputs before the kernel and the result after it, on the frame's own
  device. A `KernelRun` hands a kernel layers, pictures the effect drew, and places for them.
- `drawTransformed` and `drawDissolve` draw a layer through a matrix and blend two layers, on both devices. An effect
  needs no kernel of its own for them.
- Metal serves both hosts on the Mac. CUDA and DirectX 12 follow on Windows. Until then a Windows build has no
  backend: `bridge::outFlags` leaves the GPU flag out of the resource and of the running effect, and frames render on
  the CPU.
- A frame or an input over 16384 pixels on a side is too large for a texture. The pre-render then does not offer
  the GPU, and After Effects renders the frame on the CPU.
- GPU frames start at the top row, so the tile's `kGripTileRowsAscend` flag stays clear, as in FxGrip.
- Metal has no 32-bit float texture format with BGRA order, and a kernel writes a texture. An embedded
  pass changes the order before and after the kernel. It joins the color conversion pass where both run.
  The pass swaps red and blue by component, so a channel that is not finite leaves the others as they are.
- The engine reads GPU frames in RGBA and BGRA order. An ARGB GPU frame fails, and no Adobe host has one.
- `RenderFrame::bind` fills a dispatch from the frame. A kernel works with y up. Every image shares one
  space whose origin is the lower left corner of the effect's layer.
- Work goes onto the host's queue. The engine's scratch memory comes from its own pool, not from the host's
  device suite. A live run shows whether that matters (`Plan.md`, section 7).
- After Effects allows its abort call on the render's own thread, and in its loop on the thread with index
  0 (Guide). `RenderFrame::aborted` is safe everywhere: the other threads read the last answer.

### 3.8 User interface

- Adobe sends events: context, click, drag, draw, cursor, key, and mouse exit. The bridge turns them into
  the calls of the overlay model that comes from OfxGrip.
- An `EffectControl` holds the parts. `Effect::createOverlay` makes the one over the layer, for the
  Composition and Layer panels. `Effect::createControl` makes the one in a parameter's row of the Effect
  Controls panel. The descriptor states `drawsOverlay`, and the parameter states `control(width, height)`.
  The flags and the PiPL follow from both.
- Each open panel has its own control objects. They live on the main thread until the panel closes. The host's
  context stores a number for the panel and never a pointer.
- The canvas is y up. An overlay's canvas is the layer at full resolution in square pixels. A row's canvas is
  the row, in the panel's pixels. `CanvasMap` converts, so an overlay part works in every library.
- `UiParameters` is what the control reads and writes. The parts see canvas points and radians. `value` and
  `set` use layer pixels and degrees. A write outside a click, a drag, or a key returns an error, because the
  host accepts none there (Guide).
- After Effects draws a handle for each point parameter. A part for a point stands down over the layer.
- Drawing goes through a Drawbot kit, and only in the draw event (Guide). The kit converts every point, so a
  shape follows a layer that is turned or in perspective. An overlay gets the shadow of the host's theme. A
  row is cut at its edge.
- A `ContentControl` shows a view content in a parameter's row, such as the editors for text, curves, gradients,
  and histograms. A window shows the same content.
- Drawbot gives no measure of a text. The kit estimates one from the font size.
- A failed click, drag, or key shows a message. A failed drawing goes to the log once for each panel, because
  the host draws again and again.
- A change of the sequence data from a control has no undo step (Q-AE-011). `editInstance` stores the data and
  renders again. Reading does neither.
- Premiere: the registry reports version 1 of the custom UI suite and no custom control on a standard
  parameter (Q-PPRO-005, Q-PPRO-006). The guide says nothing about Drawbot there. `Capability::CustomUI`
  is off for Premiere until a probe answers. An arbitrary parameter then shows no control.

### 3.9 Host modules

A capability that a host lacks reads as unavailable. `Effect` has no virtual function for one host.

| Host | Contents | Where |
| --- | --- | --- |
| After Effects | Hidden streams. The guide allows the AEGP suites on the main thread only, so only main-thread hooks offer this | `ParamEdit` |
| After Effects | The composition's camera and lights. Adobe offers them for rendering | `PreRender::camera`, `PreRender::lights` |
| Premiere Pro | The clip's name, file, speed, start, length, and place in the sequence, the media's timecode and frame rate, and the sequence time | `PreRender::clip`, `ParamEdit::clip` |

An effect that reads its clip in a render states `readsClip`. The host then counts its picture as one that varies from
frame to frame, because a timecode changes without a parameter. The host also learns that the picture depends on the
clip's name. Premiere's GPU filter has no function for the timecode, so it refuses such an effect, and Premiere renders
the effect in software. `clip` gives nothing in After Effects, in a build without the Premiere Pro SDK, and in a host
that lacks one of the functions. The bridge states the pixel formats itself.

`HostProfile` holds the host, its version, the suites that were found, and the active quirks. Code asks
for a quirk or a capability, never for a host name (D-005).

### 3.10 Shape for an author

```cpp
class Soften final : public aegrip::Effect {
	void setup(EffectDescriptor& effect) override
	{
		effect.name = "Soften";
		effect.matchName = "BELI Soften";
		effect.category = "Examples";
		effect.version = {1, 0, 0};
	}
	void declareParams(ParamDeclarations& params) override
	{
		radius_ = params.floatSlider(1, "Radius").range(0, 1000).slider(0, 100).defaultValue(10);
		matte_ = params.layer(2, "Matte");
	}
	Error preRender(PreRender& pre) const override
	{
		const double radius = pre.value(radius_);
		pre.request(kSource, pre.requested().grownBy(radius));
		pre.request(kMatte, matte_, pre.requested());
		pre.resultFrom(kSource, radius);
		return Error::none();
	}
	Error render(const RenderFrame& frame) const override;  // reads frame.layer(kSource) and frame.value(radius_)

	static constexpr LayerRequest kSource{1}, kMatte{2};
	FloatSliderParam radius_;
	LayerParam matte_;
};

AEGRIP_EFFECT(Soften)
```

`plugins/Soften` holds the complete effect. `aegrip_add_plugin` builds the bundle:

```cmake
aegrip_add_plugin(NAME Soften
  BUNDLE_ID org.belisoful.aegrip.soften
  SOURCES SoftenEffect.cpp
  KERNELS Soften.slang)
```

`RESOURCES` lists files and folders for the bundle, such as `Resources/de.lproj` with a string table. A folder keeps its
name.

A kernel's generated files stand beside it, among them `Soften.cpp`. An effect's source therefore takes
another name than its kernel.

### 3.11 The mini host

`tests/minihost` is a small host for tests. It loads a built bundle, reads its resource, and sends the
commands through the exported entry point. It implements the callbacks and suites that the bridge uses,
and it records each broken rule:

- a handle that leaks, is freed twice, or is read after its lock ends. Memory moves when a lock ends
- a parameter, a layer, an AEGP reference, or a suite that is not given back
- a callback on a wrong thread
- a write to a layer, to the padding of a row, or outside the result
- a result that leaves the request or the largest result
- sequence data that changes without a new render

It follows Adobe's documentation. It cannot prove how After Effects behaves.

### 3.12 Features

A feature is a class derived from `EffectFeature` that takes part in an effect's commands. `EffectDescriptor::add`
adds one. A feature uses the public API only, declares parameters from the framework's range, and keeps what it
saves in `InstanceState`.

| Command | Order |
| --- | --- |
| Setup, parameters | The effect, then the features |
| Change of a parameter | The features, then the effect |
| Refresh of the panel | The effect, then the features |
| Pre-render | A feature's preparation, the effect, the features |
| Render | The effect, then the features' marks on the frame |
| End of an instance | The effect, then the features in reverse |

| Feature | What it does |
| --- | --- |
| `Versioning` | Migrates the values of an older release |
| `Licensing` | Asks the provider, adds the status to the cache key, marks an unlicensed frame, shows a menu |
| `Visibility` | Evaluates rules over the parameters |
| `Localization` | Renames parameters from a string table |
| `About`, `Debug` | Menus |
| `InstanceTracker` | Lists the identifiers of the live effects |
| `InstanceObjects` | Keeps objects of the author's types for each applied effect |
| `Analysis` | Reads a layer frame by frame at a click, and saves a record for each frame. After Effects only |
| `Inference` | Renders a frame through a model, or has a model make a movie |
| `Channel` | Exchanges messages with a companion application |
| `FontMenu` | Lists the fonts, and keeps the name of the chosen one |
| `EffectWindow` | Gives each applied effect a window |
| `Space` | Gives the effect a camera, lights, its layer as a plane, and particles |
| `PhysicsBake` | Saves the steps of a simulation |

**Objects per applied effect.** Adobe has none, so a feature keeps what must last between two commands in a
`PerInstance` table under the instance's identifier. The object ends with the last copy of the effect.

**Results a render makes.** A render writes nothing into a project. A generated movie and the steps of a simulation stay
in the process until the user's next change saves them.

**What a change can do beside its own values.** A `ParamChange` also writes and removes keyframes (`setKeys`,
`editKeys`), moves the time marker (`movePlayhead`), finds the layers with the effect (`effectStarts`), and opens the
host's color picker (`pickColor`). They go through the suites for general plug-ins and the App suite. In Premiere Pro
each of them returns `Unsupported`.

**The composition's camera.** An effect works on its layer before After Effects places the layer. A 3D scene therefore
shows the layer as if it filled the composition.

**Old projects.** A render writes no parameter. `Versioning` therefore migrates the values that a render of an old
project reads, in memory, each time. The first change by the user stores them, also a change through a control of the
effect. While a parameter that the author's function uses has keyframes, nothing is stored and the renders go on
migrating. A migration sees the value at one time, so it must work on each keyframe alone. It is `const` and depends on the values it reads.

A project that lacks a parameter gets the declared default. `oldProjectValue` states another one, and a state without
a version record marks the project as old.

## 4. What an adapter is

An adapter is a set of C++ headers in this repository. It lets an author who knows a sibling library
write an Adobe effect with that library's concepts and names. Both adapters are part of 0.1.

- An adapter is implemented on the public `ae/` API.
- It never includes or links the sibling library.
- It promises the sibling's concepts and saved formats. It does not promise that a sibling's source
  file compiles unchanged. This is the rule accepted for OfxGrip on 2026-12-24.
- One effect source for every host is OpenGrip's job.

## 5. The FxGrip adapter

`adapters/fxgrip`, namespace `aegrip::fxgrip`.

| FxGrip | On Adobe |
| --- | --- |
| The manifest | One `EffectDescriptor` and one `declareParams`. The PiPL step reads the manifest too |
| Parameter IDs | Disk IDs. An ID above 9999 is rejected |
| Groups | A topic pair. The end takes the group's ID plus 5000, or the one the meta value `adobe.companionId` states |
| Color with alpha, font menu | Two parameters. The second one gets its ID like a group's end |
| Points | y up in full-size pixels. A default is a fraction of the layer, because Adobe takes a percentage |
| Percent | A slider that shows 100 for 1 |
| Angle | An angle with the sign turned, because FxPlug counts counterclockwise |
| Strings, gradients, curves, histograms, paths | An `Arbitrary` value that holds the text FxGrip saves |
| Image reference | A layer parameter, and a clip with the parameter's key |
| Other clips | A layer parameter. The property `adobe.layerId.<clip>` states its ID |
| Plug-in state | `fxgrip::RenderSnapshot`. The bytes an effect adds go into the host's cache key |
| Extension bus and its events | The native hooks, posted in FxGrip's order |
| Tags, meta, flags, labels | Entries of `InstanceState`, so they are saved and follow undo |
| `.fxpreset` presets | A file states the framework that wrote it. AEGrip's own files hold full-size pixels, y up, and degrees. A file of FxGrip or FxFactory holds fractions of the image and radians, and one of OfxGrip square pixels. Those convert when they apply |
| Rules | Evaluated in the manifest's terms at each refresh of the panel |
| Migrations | `Versioning`. `onMigrate` runs after the renames |
| Per-host records | `aftereffects`, `premiere`, or `adobe`. A host that excludes a parameter hides it, because both hosts read one declaration |
| Kernel effects | `KernelEffect`, on the CPU and on Metal |
| On-screen control parts | `Effect::createOverlay` of a subclass of `ManifestEffect` |
| Custom inspector views | An editor drawn with Drawbot in the row. A web page, a video, or a live image opens in a window from a button, because Adobe hosts no native view |
| Generators | An effect that ignores its input |
| Analysis | Frames read from a button. After Effects may supply preview resolution only (Q-AE-014). Premiere Pro supplies none |
| Object tracker | An arbitrary value, and `ObjectTrackerAnalysis` in the analysis pass |
| `FxGripMLImageEffect`, `FxGripMLVideoEffect`, and their generators | `InferenceEffect`, `InferenceVideoEffect`, `InferenceGenerator`, `InferenceVideoGenerator`. They render on the CPU |
| `FxGripSpaceEffect`, `FxGripSceneKitEffect` | `SpaceEffect`, with an engine for SceneKit. The property `scene` adds the camera and the lights |
| Workflow relay | `Channel`. A preset in a message applies at the user's next change |

**The object.** Adobe has no instance object. `ManifestEffect` is the native effect, and it makes one object of the
author's class for each command and each render. A member keeps nothing from one command to the next. What must last
goes into a parameter, or into `services().persistence()`. Renders on several threads therefore share no object.

**The render.** A render sees premultiplied 32-bit float RGBA, y up, whatever the frame's form is. The adapter converts
each input before it and the output after it, with an embedded kernel on a GPU. The author's code is then the same as
in FxGrip. An identity copies the frame as it is, without that conversion.

**Limits that follow from Adobe's API.** The adapter returns an error or states them at setup:

- A parameter takes values while the host reports a change or a click, and at no other time.
- The host reports no change for a value the effect writes, and none when the time moves.
- A keyframed parameter takes a value at another time as a keyframe, and an effect can remove keyframes, in After
  Effects only. Premiere Pro takes a value at the current time. A color with an alpha and a font take no keyframes.
- `effectStarts` gives the times of the other layers with the effect in place of FxGrip's sibling objects.
- The entries of a menu, a range, and a hint are fixed when the effect loads.
- A render that reads a parameter at another time states `temporalClipAccess`, as for frames.
- Other layers share the top left corner with the effect's layer.
- Color management has no part, because the hosts convert the colors themselves.
- An effect with a color parameter renders in Premiere in software (section 3.7).
- `sequenceDestroyed` also runs for a render's copy, and the adapter posts `DestroyInstance` for each.

OfxGrip's own FxGrip adapter is C++ and the developer's code, so it is the source for this one. Its
extension, preset, and tag headers include nothing of the OpenFX layer. Its manifest and event headers
include a few feature types from it, and its effect class is built on it. That class is written new here.

`plugins/Spotlight` is the sample. `aegrip_add_plugin` links the adapter with `LIBRARIES AEGrip::fxgrip`.

## 6. The OfxGrip adapter

`adapters/ofxgrip`, namespace `aegrip::ofxgrip`. It offers OfxGrip's native layer: `ImageEffect`, the
descriptors, the parameter types, the components, and the archetypes. An author includes
`adapters/ofxgrip/` headers, and registers the effect with `ImageEffectPlugin` and `AEGRIP_EFFECT`.

| OfxGrip | On Adobe |
| --- | --- |
| One `ImageEffect` object per instance | One per applied effect. A table finds it by the identifier in the sequence data |
| Contexts | The first the effect has of Filter, General, Generator, and Transition. An effect of Retimer or Paint alone is refused |
| `RetimerEffect` | A filter that shows its layer at another time. The layer keeps its length |
| Keyframes | Written and removed in After Effects |
| Clips | The first is the effect's own layer. Each other clip is a layer parameter |
| Transition | A filter. `SourceFrom` is the effect's layer, `SourceTo` a layer parameter, and `Transition` a slider in percent |
| Parameter names | Names stay the key. The disk ID is the declared one, from 1 to 4999, or a hash of the name from 5000 to 9990 |
| Parts of a parameter | A second number, an alpha, a group's end, and a clip have names of their own (`size.y`, `tint.a`, `Shape.end`, `clip.Mask`) and get IDs the same way |
| Double, Integer | A slider |
| Double of the type Angle without a hard range | An angle, with the sign turned, because OpenFX counts counterclockwise |
| Boolean, Choice, RGB | Checkbox, popup, color |
| RGBA | A color and an alpha slider |
| Double2D, Double3D of the type XYAbsolute | A point, or a 3D point. A default is a fraction of the layer |
| Other pairs and triples | Two or three sliders |
| StrChoice | A popup. The project saves the entry's place |
| String, Bytes, Custom, Parametric | An arbitrary value that holds text. String and Parametric have an editor in their row |
| Page | Left out |
| Region of definition | `PreRender::setResult`. The default is OpenFX's: what the connected clips cover |
| Regions of interest, frames needed | Layer requests |
| Identity | The input is copied. Adobe has no such answer |
| Snapshot values an effect adds | Part of the host's cache key |
| Change of a parameter | `paramChanged`. All writes of one change are one undo step |
| Overlay | `EffectControl`. An imported `OverlayControl` runs inside it |
| Kernel effects | The same kernels on the CPU and on Metal |
| Watermark, license state | The native features |
| `Analysis`, `PhysicsBake`, `EffectWindow`, `SceneCapture` | Components over the native features |
| Inference and Space effects | `InferenceImageEffect`, `SpaceImageEffect` |
| `compositeOver`, `drawText`, `LiveImagePublisher` | The same names, on the CPU and Metal |

**The object.** A command finds the object of its applied effect, or makes one from the current values. Two threads
can each make one, and the first one kept is used by both. No lock is held meanwhile, because making an object reads
parameters. An object ends with the last copy of its effect's sequence data and the last command that uses it. The table keeps
256 objects at most. A member of the object is a cache: the host can end the object at any time, and a value that
must last goes into a parameter. `created` reads parameters and cannot write them.

**The call.** Adobe hands the parameters to a command and to no object. Each command puts what it received into a
`Call` of its thread, and the objects behind `params()`, `clip()`, and `host()` read it. A render's call holds the
snapshot alone.

**Coordinates.** Canonical coordinates are full-size square pixels, y up, as in OpenFX. One pixel of a layer with a
pixel aspect ratio of 2 is two units wide. Points, regions, and overlays use the same space.

**Undo.** Adobe reports no undo and no move of the time. At the next refresh of the panel the adapter compares the
values with the last ones and reports each difference as `ChangeReason::TimeChanged`. The effect cannot write then.

**Limits.** The limits of section 5 that follow from Adobe's API apply. In addition:

- Every render states `temporalClipAccess`, because an OpenFX effect does not declare that it reads a parameter at
  another time.
- Planes, views, OpenGL and OpenCL renders, clip preferences, and sequence hooks have no form here.
- A description that asks for something Adobe lacks is written to the log, and `ImageEffectPlugin::omissions` lists it.
- A font menu's saved family needs a parameter write. In Premiere the menu's entry counts instead (Q-PPRO-001).
- A project saved in an OpenFX host does not open in After Effects.

`plugins/Vignette` is the sample. Its class is the one of OfxGrip's example `Native/Vignette`.

The reverse direction, AEGrip's vocabulary on OpenFX, is step 7 of OfxGrip and lives there.

### 6.1 What the adapters share

`adapters/shared` holds the code that both adapters need and that names neither model. It includes the public `ae/`
API and the tools only, and no public header shows it.

- `NativeValues`: one interface over the parameters of a render, a change, a refresh of the panel, and an overlay event.
- The conversion between Adobe's pixels and a space with y up.
- The form of a parameter's text as an `Arbitrary` value.

## 7. Tools taken over from OfxGrip

The OfxGrip tools name no host, and the developer owns them. AEGrip 1.x stays self-contained, so it
copies what it uses (host libraries plan, decision 14). OfxGrip has 71 tools in `core/`, and AEGrip
does not take them all at once:

| Set | Contents | Files' lines | When |
| --- | --- | --- | --- |
| Base | Types, errors, values, codec, digest, UUID, JSON, services, images, transforms, timecode, color gamut, string table (13 units) | about 3,600 | 0.1 |
| Kernels | Kernel contract, engine, CPU and Metal backends, color pass, and the curve, parameter type, and property list tools they include (17 units) | about 6,400 | 0.1 |
| Overlay | Parts, paths, points (4 units) | about 3,200 | 0.1 |
| Licensing | Provider interface, built-in providers, StoreKit and FxFactory, watermark | about 2,200 | 0.1, with the feature |
| FxGrip's model | Manifest, events, extensions, tags and meta, presets, parameters | about 6,000 | 0.1, with the adapter |
| OfxGrip's model | Descriptors, components, archetypes, kernel programs, and the pixel and resample stages | about 5,900 | 0.1, with the adapter |
| Others | Editors, windows, media views, compression, inference, tracking, channel, Space, particles, simulations | about 17,000 | 0.1, with the feature or adapter that needs them |

The unit counts are the include closure at OfxGrip commit `80fc85a`. `scripts/tools.json`
states the current pin.

**How.** `scripts/import-tools.py` copies a listed unit and its tests from a pinned OfxGrip commit,
renames the namespace and the prefixes, and applies AEGrip's patch for that unit if one exists. The kernel
contract, compiled kernels, and vendored headers keep every byte. A check
fails when an imported file differs from what the script writes.

**The port is ongoing, in both directions** (decided 2026-12-26).

- A tool found in FxGrip or OfxGrip joins the import list. A tool that exists only in FxGrip's
  Objective-C is written in C++ here from FxGrip's behavior and tests.
- A tool first made in AEGrip holds no Adobe type, so FxGrip and OfxGrip can take it. `Docs/Tools.md`
  lists each one with the state of its port. The sessions that own those repositories make the change
  there.
- GripTruck can later take one version of each.

**Changes the tools need.** Each is an addition that keeps OfxGrip's behavior, and each is offered to
OfxGrip:

| Tool | Change |
| --- | --- |
| `Types`, `Image` | Done: a channel order (RGBA, ARGB, BGRA), and a 16-bit depth whose white is 32768. The tracker, the compressed image, and the inference tools read both |
| `KernelPixels`, CPU backend | Done: read and write the channel order and both row directions |
| `KernelEngine`, Metal backend | Done: the order pass for BGRA frames, and the row direction as a value of the dispatch. OfxGrip sets the rows-ascend flag on every one |
| `Services` | Done: OpenFX's action phases are left out. The phases of Adobe's selectors belong to `ae/` |

The build scripts for warnings, sanitizers, coverage, kernels, and the layer check follow OfxGrip's.

## 8. The mini host

The mini host loads a built `.plugin` and drives its real entry points with fake suites (D-004). It needs
Adobe's headers, because the entry point's structures are Adobe's. Tests of the SDK-free part run
without it.

It does what a real host does and checks what a real host does not report:

- **Setup.** Reads the PiPL, compares it with the runtime flags, and rejects a mismatch.
- **Sequence data.** Flattens, copies, moves, and restores handles between calls. Writes through the
  render copy fail the test.
- **SmartFX.** Requests partial, empty, and offset rectangles. Checks the rectangle rules and the
  pairing of requests and checkouts.
- **Multi-frame rendering.** Renders frames on several threads beside user interface selectors, under
  ThreadSanitizer.
- **Frames.** Every depth, padded rows, downsampled sizes, fields, and non-square pixels.
- **Arbitrary data.** Every callback, including damaged bytes.
- **Checkouts.** Reports a parameter or a layer that is not checked in.
- **Panels.** `minihost/Panels` opens the Composition, Layer, and Effect Controls panels with a zoom, a turned
  layer, and pixels that are not square. It sends the events and records what Drawbot gets. It reports a drawing
  outside the draw event, an object that is not released, a surface state that is not restored, and a value that
  changes in the wrong event.
- **GPU.** Metal frames for the After Effects GPU path and for Premiere's GPU filter.
- **Premiere Pro.** `minihost/Premiere` has suites and an API version of its own. It renders whole frames and
  fields in BGRA 8 and 32 float and in ARGB 8, with rows in either direction, and with render clones that share their sequence
  data. Its GPU filter host checks that each frame and each block of memory is freed. A test can weaken the
  device, hide the effect's number, or withhold a frame.

The mini host shows that AEGrip follows the documented contract. It does not show that After Effects or
Premiere behaves as documented.

## 9. Rules for in-process code

Adobe loads plug-ins into the host's process. OfxGrip's rules apply:

- Static linking, hidden symbols, and a versioned inline namespace.
- Metal goes through metal-cpp. The windows, dialogs, and views need Objective-C classes, and `aegrip_add_plugin`
  gives each bundle a class prefix of its own (`core/MacClassNames`).
- No static destructor calls a GPU driver.
- No lock is held across a call into the host. The guide asks for the same.
- No environment variable is read at render time.

## 10. Relation to the other repositories

- **OfxGrip** has an adapter of its own on AEGrip's public API, and names the AEGrip commit it follows.
- **FxGrip** gets its own AEGrip vocabulary in its own repository, if the developer wants one.
- **AEGrip-Examples** holds the samples. The samples of 0.1 are in `plugins/`, because the integration tests
  load them.
- **GripTruck** is extracted once the tools have two users.
- **OpenGrip** builds its Adobe adapter on the native `ae/` API.
