# AEGrip Plan

Date: 2026-12-27. Status: in work. Steps 1 to 8 are done. `Layering.md` holds the design.

## 1. Goal

AEGrip 0.1 is a public C++20 API for After Effects and Premiere Pro effects, tuned to Adobe's own
concepts. The Mac comes first, then Windows on x64 and ARM.

Two adapters are part of 0.1: one for FxGrip's model and one for OfxGrip's. They are built after the
native API, because they use nothing else.

OfxGrip's step 7 is paused until 0.1 exists. It needs the native API of steps 2 to 6
and one sample.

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
| Build | CMake, warnings as errors, Address, Undefined Behavior, and Thread Sanitizer, layer check, PiPL step | Windows, Linux for the SDK-free part |
| Tools | Base, kernels, overlay, and what the features and adapters use | Tools found later, in either direction |
| Selectors | All of `Layering.md`, section 3.2 | Audio is out of scope |
| Parameters | All types of section 3.4 | — |
| State | Sequence data, arbitrary data, shared state | Compute cache |
| After Effects render | SmartFX, multi-frame rendering, 8, 16, and 32 bits, Metal | DirectX 12, CUDA |
| Premiere render | Software in BGRA 8 and 32 float, GPU filter on Metal | YUV frames, DirectX 12, CUDA |
| User interface | Events, Drawbot kit, one overlay part, one effect control | More parts |
| Host modules | Hidden streams, clip and sequence facts | Transitions, camera, lights, scripts |
| Archetypes, features | Those that the adapters need: the kernel effect, licensing, versioning, visibility, About, debug menu, localization, instance tracker | Others |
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
| 9 | The port matrix, with the parts that step 7 left to it (below). Every FxGrip and OfxGrip part is ported, replaced, or marked as impossible on Adobe hosts with the reason | No | No row is open |
| 10 | Documentation and the code audit | — | Every finding is fixed or accepted by the developer |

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

Step 8 leaves these parts of OfxGrip's model to step 9: the editors for curves and text, the archetypes for inference
and Space, analysis, and a transition that Premiere lists as one. A retimer, a paint effect, and a multi-plane effect
have no form in Adobe's hosts.

Step 7 leaves these parts of FxGrip's model to step 9. Step 7's goal needs none of them, and each has a row in `Parity.md`:

- Analysis and object tracking. An analyzer button reports a click, and nothing hands it frames yet.
- Channel relay, native windows, and inference.
- The editors for gradients, curves, histograms, and trackers, and overlay parts named by a manifest. A
  subclass of `ManifestEffect` can add native controls meanwhile.
- Transform, generator, and transition archetypes, and the component parameters.
- Space, particles, and simulations.

The matrix of step 9 is `Parity.md`. It grows with each step.

## 5. The live phase

The live phase starts when the port is complete and the code audit is closed. The developer then uses
Adobe's free trial of two weeks, followed by one paid month of Creative Cloud. That gives about six weeks.

- The trial starts only when these are ready: the installed bundles, a probe effect for each question in
  section 7, one probe for each After Effects and Premiere quirk, and a written run list.
- The run list puts the questions that can change the design first.
- After Effects and Premiere Pro runs on the Mac come first. Windows runs need the Windows build by then.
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
3. **Contents of 0.1.** *Decided 2026-12-26: both adapters are in 0.1.* Live tests start when the repository
   is fully ported and audited in code.
4. **Tools.** Copy them from a pinned OfxGrip commit with a script and a drift check. *Decided
   2026-12-26: the port of tools is ongoing.* A tool found in FxGrip or OfxGrip comes to AEGrip, and a tool
   first made in AEGrip goes to FxGrip and OfxGrip.
5. **Oldest hosts.** *Recommended: After Effects 22.0, Premiere Pro 22.0, macOS 13.5.* Multi-frame
   rendering is public from After Effects 22.0. macOS 13.5 is OfxGrip's minimum.
6. **One effect per binary.** *Recommended: yes.* Premiere does not support several PiPLs in one
   binary.
7. **Repository and CI.** `belisoful/AEGrip` exists on GitHub, public and empty. This folder is not a git
   repository. *Recommended: a local repository when step 1 starts, and a push after a separate
   approval.* Public CI builds the SDK-free part. Full CI needs a private repository with Adobe's SDK, as
   `FxPlug-SDK` does for FxGrip. The terms allow reproduction for development and testing, and they do
   not mention private repositories, so the SDK's own license file is checked first.

## 7. Open questions for a live host

| Question | Until then |
| --- | --- |
| Does each applied effect get its own context in a panel? | Controls belong to the context. Two effects in one context would share a control |
| Does After Effects draw the handle of a point parameter that is hidden? | An overlay part for a point stands down |
| Does a drag make one undo step or many? | One is assumed |
| Do drag and key events in the Effect Controls panel name the row? | The bridge uses the row of the last click |
| Are the colors of Drawbot images right in both pixel layouts, and are texts at their estimated heights? | The mini host checks the bytes and the places only |
| Does Premiere apply a parameter write from an effect? (Q-PPRO-001) | The write returns an error in the Premiere profile |
| Does Premiere support Drawbot and overlays in its monitor? (Q-PPRO-005, Q-PPRO-006) | Treated as unavailable |
| Which row comes first in Premiere's software frames? | `HostProfile` holds the order, and the mini host tests both |
| Does Premiere's registration call replace the PiPL? | Both are supplied |
| Which threads does Premiere call the selectors on? The guide answers this for After Effects | Every hook except setup is treated as concurrent |
| Does After Effects 22 load an effect whose resource and registration state API 13.27 while it is built with newer headers? | The mini host states 13.27 |
| Is a world's origin the place of its first pixel in the layer, also for the output? | The bridge reads it so |
| How does After Effects round the size of a downsampled layer? | Rounded up |
| Does `checkout_output` work for an effect that requests no layer, or whose layers are all empty? The guide asks for a layer first | The bridge calls it |
| Does a render copy of the sequence data arrive flat or set up again? | Both read the same |
| Does After Effects show one dialog or two when a render fails with a message? | One is assumed |
| Is color straight in every world, and on the GPU? | Read as straight |
| Does Metal scratch memory outside the host's device suite cause a memory problem? | The kernel engine keeps its own pool |
| In which form does Premiere's GPU filter get a color parameter? The headers do not say | The filter refuses an effect with a color parameter, and Premiere renders it in software |
| In which form does the filter get an arbitrary value, and who frees its memory? | Read as the effect's own flat bytes, and never freed |
| Does a popup count from 1 in the filter, and is a point a part of the frame's size? | Read so |
| Does a layer parameter in the filter hold a track number, 0 for None, and -1 for the effect's own layer? | Read so |
| Does the filter's parameter count equal the number of declared parameters, topics and hidden ones included? | The filter refuses another count |
| Does the filter's downsample factor mean 0.5 or 2 for half? Do its width and height state the downsampled size? | Both factors mean half. The size is read as downsampled |
| Do the filter's clip time and sequence time run at the same speed in a clip with a changed speed? | Assumed |
| Does Premiere call the filter's entry point before the effect's global setup? | Either order works |
| Has a field in a native format half the frame's height, and in which pixels are its points? | Half the height. Points are read in whole-frame pixels |
| Do Premiere's render copies start with empty sequence data, as the SDK's notes say? | They join the shared data |
| Does Premiere send the command that asks for a flat copy of the sequence data? | It is answered |
| Does the host save an arbitrary value that equals its default? | The mini host saves every value |
| Who owns the handle of an arbitrary parameter that an old project lacks? | The parameter's own default, made by the effect |
| Are the vertices of a mask in full-size layer pixels? | Read so, and scaled by the downsample factors |
| Does a 3D point follow the downsample factors as a point does? | Assumed |
| Does a message without the error flag show as plain information after a click? | Assumed |
| Does every After Effects and Premiere quirk in the registry hold? | Each stays `reported` |
