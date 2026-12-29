# AEGrip Plan

Date: 2026-12-28. Status: steps 1 to 12 are done. The Windows build passes its tests on x64, with the plug-ins, the probes, and the mini host, and compiles for ARM. The live phase follows (section 5). `Layering.md` holds the design.

## 1. Goal

AEGrip 0.1 is a public C++20 API for After Effects and Premiere Pro effects, tuned to Adobe's own
concepts, on the Mac and on Windows. The Mac came first. Windows on x64 and ARM follows before the live phase.

Two adapters are part of 0.1: one for FxGrip's model and one for OfxGrip's. They are built after the
native API, because they use nothing else.

OfxGrip's own adapter for AEGrip (its step 7) uses the native API of steps 2 to 6. It is on OfxGrip's main branch
since 2026-12-27.

## 2. Limits today

- After Effects and Premiere Pro are not installed. Live tests start after the code audit (section 5). Until then every
  result is "checked in the headless mini host". No behavior of a real Adobe application is confirmed.
- The After Effects SDK is on this Mac since 2026-12-26, in `local/AfterEffectsSDK-2` (Mac) and
  `local/AfterEffectsSDK` (Windows). Both hold the same files with other line endings. The effect API is
  13.29. The package holds no license file. `AE_Effect.h` is marked confidential, and the samples refer to
  a license agreement that accompanies them. So no Adobe file enters this repository.
- The Premiere Pro 26.0 SDK is on this Mac, in `local/`.
- The disk is nearly full. The build folders use small debug information.

## 3. Contents of 0.1

| Area | In 0.1 | After 0.1 |
| --- | --- | --- |
| Build | CMake, warnings as errors, Address, Undefined Behavior, and Thread Sanitizer, layer check, PiPL step, Windows | Linux for the SDK-free part |
| Tools | Base, kernels, overlay, and what the features and adapters use | Tools found later, in either direction |
| Selectors | All of `Layering.md`, section 3.2 | Audio is out of scope |
| Parameters | All types of section 3.4 | — |
| State | Sequence data, arbitrary data, shared state | Compute cache |
| After Effects render | SmartFX, multi-frame rendering, 8, 16, and 32 bits, Metal | DirectX 12, CUDA |
| Premiere render | Software in BGRA 8 and 32 float, GPU filter on Metal | YUV frames, DirectX 12, CUDA |
| User interface | Events, Drawbot kit, overlay parts, editors in a parameter's row, a window per effect | — |
| Host modules | Hidden streams, clip and sequence facts, the composition's camera and lights | Premiere's list of transitions, scripts |
| Archetypes, features | Those that the adapters need: the kernel effect, licensing, versioning, visibility, About, debug menu, localization, instance tracker, analysis, inference, channel, window, Space, physics bake | A RealityKit engine |
| Languages | C++ | A C interface and a Rust crate, if the developer wants them |
| Adapters | FxGrip and OfxGrip | — |
| Mini host | After Effects and Premiere profiles | DirectX 12 and CUDA frames |
| Samples | One native effect, and one for each adapter | `AEGrip-Examples` |

The native sample, Soften, is a blur with a matte layer. It covers layer requests, a grown rectangle, a kernel on four
render paths, an arbitrary value, and an overlay part. Spotlight is the FxGrip adapter's sample: a manifest, a kernel, a menu with
target presets, a rule, and a placed image.

## 4. Steps to 0.1

| Step | Work | Needs the SDK | Done when |
| --- | --- | --- | --- |
| 1 | Build foundation and the import script. Base tools with their tests | No | Tests pass under each sanitizer |
| 2 | Descriptor, parameters, state codec, snapshot, host profile, and quirks | No | Tests pass. A wrong declaration fails with a clear message |
| 3 | Kernel tools with channel order, row direction, and 16-bit range, and the render frame. Done 2026-12-26 | No | CPU and Metal results agree within a stated tolerance: 1e-5 for 32-bit frames, 1e-3 for 16-bit float frames and through a transfer curve |
| 4 | The bridge and the After Effects profile of the mini host. PiPL step. Done 2026-12-26 | After Effects | The sample renders through its real entry point, on several threads |
| 5 | Premiere's software path and GPU filter, and the Premiere profile. Done 2026-12-26 | Both | The sample's four paths agree within a stated tolerance: 1e-4 for 32-bit float frames, 2e-3 for 16-bit float frames, 0.01 for 8-bit frames |
| 6 | User interface. Done 2026-12-26 | After Effects | Events and drawing pass in the mini host |
| 7 | Features the adapters need, and the FxGrip adapter. Done 2026-12-27 | For the mini host tests | An effect written in FxGrip's model passes in the mini host |
| 8 | The OfxGrip adapter. Done 2026-12-27 | For the mini host tests | An effect written in OfxGrip's model passes in the mini host |
| 9 | The port matrix, with the parts that steps 7 and 8 left to it. Done 2026-12-27. Every FxGrip and OfxGrip part is ported, replaced, or marked as impossible on Adobe hosts with the reason. A part outside the contents of 0.1 is marked After 0.1 | For the mini host tests | No row is open |
| 10 | Documentation and the code audit. Done 2026-12-27 | For the mini host tests | Every finding is fixed or accepted by the developer |
| 11 | The Windows build: a preset, a plug-in as `.aex` with its resource, the Windows forms of the system services, windows, dialogs, and views, and the Windows image codecs. Done 2026-12-28 | Both, for Windows | The tests and the mini host pass on Windows x64 without a GPU. The ARM build compiles. No machine is there to run it |
| 12 | Preparation of the live phase: installed bundles, probes, and the run list for both platforms | Both | Section 5 lists what must be ready |

Steps 1 to 3 need no SDK. `AEGRIP_AE_SDK` names the After Effects SDK's folder from step 4 on. Without
one the build leaves out the bridge, the plug-ins, and the mini host. `AEGRIP_PPRO_SDK` names the Premiere Pro
SDK's folder from step 5 on. Without one the build leaves out the GPU filter and the shared sequence data.

After step 5 the sample blurs with its matte on After Effects' CPU and Metal paths, in Premiere's software
path, and in Premiere's GPU filter on Metal. This is checked in the mini host.

After step 6 a circle over the layer sets the sample's radius, and a curve in the Effect Controls panel sets
its falloff. Events and drawing are checked in the mini host. Nothing has drawn on a real screen yet.

After step 7 an effect written in FxGrip's model renders on After Effects' CPU and Metal paths and in Premiere's
software path. Its presets, tags, meta, labels, migrations, licensing, and buttons work. This is checked in the
mini host. A render reads the mask of a path parameter.

After step 8 an effect written in OfxGrip's model renders on After Effects' CPU and Metal paths, in Premiere's software
path, and in Premiere's GPU filter on Metal. Its components, its overlay, its changes, and its archetypes for filters,
transforms, generators, and transitions work. This is checked in the mini host.

After step 9 no row of the port matrix is open. An effect reads a layer frame by frame at a click, tracks an object, runs a
model, draws a 3D scene with particles, and links with a companion application. Text, curves, gradients, histograms, and
tracker options have editors in their rows. This is checked in the mini host. Four parts are left for after 0.1, each with
its reason in `Parity.md`: the CUDA backend, a RealityKit engine, an entry in Premiere's list of transitions, and the C
interface with the Rust crate. A retimer, a paint effect, and a multi-plane effect have no form in Adobe's hosts.

The matrix is `Parity.md`.

Step 11 is written on the Mac: the presets `windows`, `windows-release`, and `windows-arm64`, the `.aex` with its resource,
the windows and views from OfxGrip, the dialogs, and the mini host's loading of an `.aex`. The bytes of the resource are
checked on the Mac.

The first build on Windows x64 ran on 2026-12-27 with Visual Studio 2022, without Adobe's SDKs, at `b84dd55`. The sources of
the framework compiled without a warning. One test file needed a change, and so did two tests. The windows, views, dialogs, and
image codecs pass their tests there. Without the SDKs all tests pass at `e319018`.

The first build with Adobe's SDKs ran on 2026-12-28. The three sample plug-ins and the mini host build after a cast in
`Params.cpp` and in two tests. Of 1260 tests, 1233 passed, 25 were skipped, and 2 failed. The two showed that an
effect offered GPU renders in a build without a GPU backend. The flags now leave that out.

Adobe's `PiPLtool.exe` gave the same resource for the three samples, except for the length of `eINF`. AEGrip now writes
Adobe's length, and all three are the same byte for byte. After Effects has not read one yet.

At `2293f91` no test fails on x64 and no compiler warns. With the SDKs 1234 of 1261 tests pass. 11 are skipped because
Windows has no GPU backend yet, and 16 because they need a part of the Mac or FxFactory.

The same commit compiles for ARM without an error or a warning, with and without the SDKs. The three plug-ins are ARM
binaries with the entry points and the resource of the x64 ones. No ARM program has run, because there is no machine for it.

Step 12 adds twelve probe effects in `probes/`, the run list `Live.md`, and three scripts. `scripts/probes.py` installs the
samples and the probes and removes them. `scripts/probe-report.py` prints what the logs say about a question.
`scripts/live-media.swift` makes the test clips. The probes pass in the mini host on the Mac and on Windows, and nothing
is installed yet. A test compares the questions, the quirks, the run list, and the scripts.

The audit of step 10 covered the bridge, the adapters and features, the render path, the tools that read foreign data,
and the documentation. It proved 84 findings, each with a case that shows it. All of them are fixed, and the fixes of the
code have tests. The fixes that OfxGrip or FxGrip needs are in `Tools.md`. These points stay open:

- A Metal context for a host's queue ends at `PF_Cmd_GLOBAL_SETDOWN`, not at `PF_Cmd_GPU_DEVICE_SETDOWN`.
- `SharedCache` never trims an entry of 0 bytes. A thread that waits for an entry does not look at the host's cancel.
  Two makers that ask for each other's entry wait forever.
- The first render at a late time runs every particle step before it, without a look at the host's cancel.
- The image codecs for Linux are changed by reading only. No build has compiled them. There, `xz` data still
  states how much memory it takes.
- An author names what a physics simulation follows from. Without a name, a changed simulation keeps its old steps.
- A font menu can show another row than the font that renders, when the project comes from a machine with other fonts.

A review on 2026-12-29 covered the code written after the audit: the bridge, both adapters, the Windows code, and the
probes. It proved 24 findings. The fixes of the code and the probes have tests. These points stay as they are:

- Two keyframes of a parameter that are closer than a thousandth of a frame count as one.
- Each part of a pair of values opens an undo group of its own. The live phase shows whether one Undo takes both back.

## 5. The live phase

The live phase starts when the port is complete, the code audit is closed, and the Windows build passes its tests. The
developer then uses
Adobe's free trial of two weeks, followed by one paid month of Creative Cloud. That gives about six weeks.

- The trial starts only when these are ready: the installed bundles, a probe effect for each question in
  section 7, one probe for each After Effects and Premiere quirk, and a written run list.
- The run list is `Live.md`. It puts the questions that can change the design first.
- After Effects and Premiere Pro runs on the Mac come first. The runs on Windows follow in the same paid period.
- 0.1 is published after the live phase corrects what the mini host got wrong.

Later: more archetypes, the compute cache, YUV frames in Premiere, CUDA, DirectX 12, and Linux for the
SDK-free part.

## 6. Decisions for the developer

The developer answered on 2026-12-26. Decisions 3 and 4 are changed as stated below. The developer named
no objection to the others, so the work follows their recommendations until told otherwise. The local
repository of decision 7 exists. Publishing it waits for a yes.

1. **The effect object.** *Decided 2026-12-26: one object per effect.* One `const` object for each effect, with the instance's data passed as an
   argument. The alternative is one object per instance, as in OfxGrip. Adobe has no instance object, and the compiler then rejects most unsafe render code. The
   OfxGrip adapter supplies the per-instance form.
2. **Premiere's GPU parameters, a change to D-002.** Read them from the host at the frame's time, and
   drop the shadow copy. *Recommended: yes.* A shadow copy holds no keyframes.
3. **Contents of 0.1.** *Decided 2026-12-26: both adapters are in 0.1. Decided 2026-12-27: Windows is in 0.1.* Live tests start when the repository
   is fully ported and audited in code.
4. **Tools.** Copy them from a pinned OfxGrip commit with a script and a drift check. *Decided
   2026-12-26: the port of tools is ongoing.* A tool found in FxGrip or OfxGrip comes to AEGrip, and a tool
   first made in AEGrip goes to FxGrip and OfxGrip.
5. **Oldest hosts.** *Recommended: After Effects 22.0, Premiere Pro 22.0, macOS 13.5.* Multi-frame
   rendering is public from After Effects 22.0. macOS 13.5 is OfxGrip's minimum.
6. **One effect per binary.** *Recommended: yes.* Premiere does not support several PiPLs in one
   binary.
7. **Repository and CI.** *Decided 2026-12-26: a local repository.* `belisoful/AEGrip` exists on GitHub, public
   and empty. *Recommended: a push after a separate approval.* Public CI builds the SDK-free part. Full CI needs a private repository with Adobe's SDK, as
   `FxPlug-SDK` does for FxGrip. The terms allow reproduction for development and testing, and they do
   not mention private repositories, so the SDK's own license file is checked first.

## 7. Open questions for a live host

| No. | Question | Until then |
| --- | --- | --- |
| L-01 | Does each applied effect get its own context in a panel? | Controls belong to the context. Two effects in one context would share a control |
| L-02 | Does After Effects draw the handle of a point parameter that is hidden? | An overlay part for a point stands down |
| L-03 | Does a drag make one undo step or many? | One is assumed |
| L-04 | Do drag and key events in the Effect Controls panel name the row? | The bridge uses the row of the last click |
| L-05 | Are the colors of Drawbot images right in both pixel layouts, and are texts at their estimated heights? | The mini host checks the bytes and the places only |
| L-06 | Does Premiere apply a parameter write from an effect? (Q-PPRO-001) | The write returns an error in the Premiere profile |
| L-07 | Does Premiere support Drawbot and overlays in its monitor? (Q-PPRO-005, Q-PPRO-006) | Treated as unavailable |
| L-08 | Which row comes first in Premiere's software frames? | `HostProfile` holds the order, and the mini host tests both |
| L-09 | Does Premiere's registration call replace the PiPL? | Both are supplied |
| L-10 | Which threads does Premiere call the selectors on? The guide answers this for After Effects | Every hook except setup is treated as concurrent |
| L-11 | Does After Effects 22 load an effect whose resource and registration state API 13.27 while it is built with newer headers? | The mini host states 13.27 |
| L-12 | Is a world's origin the place of its first pixel in the layer, also for the output? | The bridge reads it so |
| L-13 | How does After Effects round the size of a downsampled layer? | Rounded up |
| L-14 | Does `checkout_output` work for an effect that requests no layer, or whose layers are all empty? The guide asks for a layer first | The bridge calls it |
| L-15 | Does a render copy of the sequence data arrive flat or set up again? | Both read the same |
| L-16 | Does After Effects show one dialog or two when a render fails with a message? | One is assumed |
| L-17 | Is color straight in every world, and on the GPU? | Read as straight |
| L-18 | Does Metal scratch memory outside the host's device suite cause a memory problem? | The kernel engine keeps its own pool |
| L-19 | In which form does Premiere's GPU filter get a color parameter? The headers do not say | The filter refuses an effect with a color parameter, and Premiere renders it in software |
| L-20 | In which form does the filter get an arbitrary value, and who frees its memory? | Read as the effect's own flat bytes, and never freed |
| L-21 | Does a popup count from 1 in the filter, and is a point a part of the frame's size? | Read so |
| L-22 | Does a layer parameter in the filter hold a track number, 0 for None, and -1 for the effect's own layer? | Read so |
| L-23 | Does the filter's parameter count equal the number of declared parameters, topics and hidden ones included? | The filter refuses another count |
| L-24 | Does the filter's downsample factor mean 0.5 or 2 for half? Do its width and height state the downsampled size? | Both factors mean half. The size is read as downsampled |
| L-25 | Do the filter's clip time and sequence time run at the same speed in a clip with a changed speed? | Assumed |
| L-26 | Does Premiere call the filter's entry point before the effect's global setup? | Either order works |
| L-27 | Has a field in a native format half the frame's height, and in which pixels are its points? | Half the height. Points are read in whole-frame pixels |
| L-28 | Has the GPU filter's frame half the rows for a field? | The effect gets the name of the field only |
| L-29 | Can After Effects bring other sequence data back after it flattened an effect's data? | The earlier data then gets no `sequenceDestroyed` |
| L-30 | Does the filter get a frame above 16384 pixels, the largest texture of Metal? | The render returns an error |
| L-31 | Does After Effects ask for such a frame on the GPU? | The pre-render does not offer the GPU, and the CPU renders |
| L-32 | In which order does Premiere call global setup, sequence setup, and the filter? | Any order works |
| L-33 | Does Premiere accept `EffectDependsOnClipName` at global setup, where no clip exists yet? Does a new name then render again? | A refusal is ignored. The effect counts as one that varies from frame to frame |
| L-34 | Does each clip function answer in a render and on a change, also for a color matte and an adjustment layer? | A clip without a file or a frame rate is accepted. Any other refusal gives no clip |
| L-35 | Do the clip's start and length count the sequence's frames or the media's, and does a changed speed scale them? | Passed on as the host states them |
| L-36 | Do Premiere's render copies start with empty sequence data, as the SDK's notes say? | They join the shared data |
| L-37 | Does Premiere send the command that asks for a flat copy of the sequence data? | It is answered |
| L-38 | Does the host save an arbitrary value that equals its default? | The mini host saves every value |
| L-39 | Who owns the handle of an arbitrary parameter that an old project lacks? | The parameter's own default, made by the effect |
| L-40 | Are the vertices of a mask in full-size layer pixels? | Read so, and scaled by the downsample factors |
| L-41 | Does a 3D point follow the downsample factors as a point does? | Assumed |
| L-42 | Does a message without the error flag show as plain information after a click? | Assumed |
| L-43 | Is the time of a layer's render options the layer's own time? | Read so. Analysis depends on it |
| L-44 | Does a layer rendered outside a render state its origin when an effect before this one grew it? | Read so |
| L-45 | Does a downsample factor of 1 give an analysis full resolution? (Q-AE-014) | It is asked for |
| L-46 | Does After Effects show its own progress dialog beside an effect's? | One is assumed |
| L-47 | Does Premiere hand an effect a layer's pixels in a change by the user? | No. An analysis returns `Unsupported` there |
| L-48 | Does After Effects show a generated movie when it finishes outside a command? | Only when the host asks for the frame again |
| L-49 | Do the camera and light functions work in the pre-render command on render threads? A header names three other commands | They are called there. A failure keeps the effect's own scene |
| L-50 | In which direction and unit is the effect camera's matrix? What does the function give without a camera? | Read as the camera's axes and place in the composition, in pixels. A composition without a camera is assumed to give an error or no camera |
| L-51 | Does the camera's image plane shrink at a reduced resolution, and does it follow a pixel aspect other than 1? | Full-size square pixels are assumed |
| L-52 | Is a light's cone feather a share of the cone? | Read so |
| L-53 | Does every After Effects and Premiere quirk in the registry hold? | Each stays `reported` |
