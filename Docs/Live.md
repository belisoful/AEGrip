# AEGrip Live Run List

Date: 2026-12-28. It belongs to section 5 of `Plan.md`. Nothing here has run in an Adobe application yet.

A number such as L-12 is a question of section 7 in `Plan.md`. A quirk such as Q-AE-001 is in the registry
(`../Research/Host Quirks Registry.md`). Each step names what it answers. Part A holds the steps whose answers can
change the design, and it runs first. After Effects comes before Premiere Pro, and the Mac before Windows.

## 1. Before the trial starts

- [ ] The Full Check passes at the commit that is installed.
- [ ] The release build is there: `cmake --preset release-universal && cmake --build --preset release-universal`. On
  Windows the preset is `windows-release`.
- [ ] `scripts/probes.py install --to <an empty folder>` copies every bundle.
- [ ] The examples of the steps B31 to B36 are built in release from `AEGrip-Examples`: Title, FxDynamicBrightness,
  FxSimpleColorCorrector, ColorGrid, Supervisor, SmartyPants, and Checkout. The script does not install them, so they go
  into the same subfolder by hand.
- [ ] The files of section 2 are on the disk: `swift -suppress-warnings scripts/live-media.swift local/live-media` makes
  and checks them on the Mac.
- [ ] The Windows PC has the same commit and a copy of the same files.

The clock of the trial starts with the first sign-in, so everything above comes first.

## 2. Material

The script makes five files: `Main.mov`, `Long.mov`, `Anamorphic.mov`, `Fields.mov`, and `Fade.png`. Every frame of a
clip shows its number as text. The square in the middle repeats the number as a color, so a log can be compared with it:
red is the hundreds, green the tens, and blue the ones, each in tenths. Frame 247 is (0.2, 0.4, 0.7). In `Fields.mov`
each field has a number of its own, and the upper field comes first. The rest is made in the two applications.

| Name | What it is | For |
| --- | --- | --- |
| Main | A composition of 1920 × 1080 at 24 frames a second, 10 s, with `Main.mov` | Most steps |
| Fade | `Fade.png`: solid red whose alpha falls from 1 at the left to 0 at the right. Import it with straight alpha | L-17 |
| Wide | A composition of 20000 × 1000 with a solid | L-30, L-31 |
| Odd | A composition of 1921 × 1081 | L-13 |
| Anamorphic | `Anamorphic.mov`: 1440 × 1080 with a pixel aspect of 4:3 | Q-ADOBE-ANY-013, L-51 |
| Fields | `Fields.mov`: 25 interlaced frames a second of 1920 × 1080, in a sequence with the upper field first | L-27, L-28 |
| Camera | Main with a camera, a spot light with a feather of 25 percent, and a point light, each off the center | L-49 to L-52 |
| Subclip | A subclip of `Long.mov` that starts at 10 s, which is frame 240 | Q-PPRO-016 |
| Speeds | `Long.mov` at 200 percent, and again with time remapping from 50 to 200 percent | L-25, L-35 |

## 3. How to work

- Quit both applications before each install. A host reads its plug-ins when it starts.
- `scripts/probes.py install` puts the samples and the probes into the folder that both applications share, in the
  subfolder `AEGrip Live`. `status` lists them, and `remove` takes them away. That folder can ask for an administrator.
- The probes are in the menu under *AEGrip Probes*, and the samples under *AEGrip Samples* and *AEGrip Examples*.
- AEGrip hides buttons in Premiere Pro (Q-PPRO-013). There a probe shows a checkbox in place of each button, and each
  change of it counts as a click.
- Each probe writes a file for each start of the host, in `~/Library/Logs/AEGrip/Probes`. On Windows it is
  `%LOCALAPPDATA%\AEGrip\Logs\Probes`. `scripts/probe-report.py L-12` prints what the logs say about a question, and
  `--last` reads the newest files only.
- A pixel in a log is red, green, blue, and alpha, whatever the order of the host's memory is. `main` names the thread of
  global setup on Windows.
- The report prints at most 24 different rows for a look, from the first to the last at even distances.
- Move the logs to a folder of their own after each application and version. Name it after both.
- Write the answer into the table of section 8 at once, with the version of the host.
- A quirk that holds gets the status `verified` in the registry, with the version and the date. One that does not hold
  stays in the registry with what the host does.

A step says *Log* where the report shows the answer, and *See* where a person has to look at the screen.

## 4. Part A: the answers that can change the design

### After Effects

| Step | Do | Look for | Answers |
| --- | --- | --- | --- |
| A1 | Start After Effects with everything installed. Read the start-up messages and the Effects menu | See: no warning, and every effect is in the menu. Log: the application's identifier and its API version | L-11, Q-ADOBE-ANY-001 |
| A2 | Apply Soften to Main. Scrub, change the radius, drag the circle, bend the curve | See: the blur, the circle, and the curve follow. Nothing here needs a log | The basis of all later steps |
| A3 | Apply Probe Panels twice to one layer. Open both, and select each in turn | Log: each instance has a control address of its own for each row. The same address for two instances means a shared context | L-01 |
| A4 | Apply Probe Pixels. Choose *Test card*. Set the project to 8, 16, and 32 bits, each with GPU acceleration on and off | See: red at the top left, green at the top right, blue at the bottom left, a half transparent white at the bottom right, and a yellow line at every edge. Log: origins, sizes, and formats | L-12, Q-ADOBE-ANY-014, Q-AE-012 |
| A5 | Apply Probe Pixels to Fade. Choose *Color without alpha* | See: strong red up to the edge means straight color. Red that darkens with the alpha means premultiplied color. Do it on the CPU and on the GPU | L-17 |
| A6 | Choose *Test card, no layer read* | See: the card. Log: `output` without an error | L-14 |
| A7 | Apply Probe Calls. Set *Render time* to 200 ms, and preview 48 frames | Log: renders side by side on several threads, `sequence` null, and `const_sequence` set | Q-AE-001, Q-AE-002, Q-AE-003, L-15 |
| A8 | Apply Probe Scene to a layer of Camera. Preview | Log: camera, lights, and background on render threads without a line `no_camera` or `no_background` | L-49, Q-AE-009 |
| A9 | Move the camera to a known place and turn it by 90 degrees around y. Then turn the camera off | Log: the rows of the matrix against the values in the timeline, and what comes without a camera | L-50 |

### Premiere Pro

| Step | Do | Look for | Answers |
| --- | --- | --- | --- |
| A10 | Start Premiere Pro with everything installed | See: every effect is in the Effects panel. Log: the order of the registration, the filter's entry, and global setup | L-26, L-32, Q-ADOBE-ANY-001 |
| A11 | Read the name of Probe Names in the Effects panel | See: *AEGrip Probe Registered* means that the registration wins. *AEGrip Probe Names* means that the resource wins | L-09 |
| A12 | Apply Probe Pixels in software (*Project Settings*, *Software Only*). Choose *Test card* | See: the card stands upright. Log: the sign of `row_bytes`, and `first_quarter`, which is red when the memory starts at the top | L-08, Q-ADOBE-ANY-014, Q-PPRO-014 |
| A13 | Turn on Metal. Render the card again, at full, half, and quarter resolution | See: the card. Log: `filter_render` lines, the factors, and the size of the frames | L-24, Q-PPRO-018 |
| A14 | Apply Probe Params with Metal on | Log: the form and the value of each parameter against the Effect Controls panel. The color has the index 5. The effect refuses the filter after this, and Premiere Pro renders it in software | L-19, L-21, L-23, Q-PPRO-002 |
| A15 | Look at the arbitrary value of the same log, and at the one of Probe Pixels, whose index is 3 and which has 16 KB. Then play 1000 frames of Probe Pixels with Metal on | Log: `at` and `again` equal means that the host keeps the memory. Different addresses mean a copy for each question. The probe and AEGrip ask at least three times a frame, so copies that nobody frees add about 48 MB or more to the footprint | L-20 |
| A16 | Set *Layer or track* to None, to the clip's own track, and to a track above | Log: index 8 of the filter's parameters | L-22, Q-PPRO-022 |
| A17 | Click *Add 10 to Number*, then *Add 10 to Number raw*. Play, save, and open again | See and log: whether the raw write arrives in the panel, in the render, and in the project | L-06, Q-PPRO-001 |
| A18 | Apply Probe Panels. Look at the Effect Controls panel and at the monitor | See: four squares in red, green, blue, and white in a row or over the picture. Log: `register_ui`, the suites, and `paint_error` | L-07, Q-PPRO-005, Q-PPRO-006, Q-PPRO-007, Q-ADOBE-ANY-015 |
| A19 | Apply Probe Calls to two clips in software. Click *Count up* twice, and play | Log: the threads of each command, and the count that the renders read | L-10, L-36 |
| A20 | Play Probe Pixels with Metal on two clips over each other | Log: `beside` above 0 for one node or for two | Q-PPRO-020 |

## 5. Part B: After Effects

| Step | Do | Look for | Answers |
| --- | --- | --- | --- |
| B1 | Probe Panels: drag the overlay's line from left to right, then undo once | See: one undo brings the old value back, or many are needed | L-03 |
| B2 | Probe Panels: click the second row, hold, and drag over the first one. Press a key after a click in each row | Log: the row in click, drag, and key events | L-04 |
| B3 | Probe Panels: look at the image and the text in a row, on a normal and on a Retina screen | See: red at the lower left, green at the lower right, blue at the upper left. The text stands in its yellow box | L-05, Q-ADOBE-ANY-015 |
| B4 | Probe Panels: select the effect, and uncheck *Hide the other point* | See: whether the hidden point had a handle in the Composition panel | L-02 |
| B5 | Probe Pixels in Odd, at half, third, and quarter resolution | Log: the largest size of the layer against 1921 × 1081 | L-13 |
| B6 | Probe Pixels: set *Grow* to 50. Put Probe Scene behind it, and click *Read five frames* at full and at quarter resolution | See: the picture is not cut. Log: the bounds of the frames, with the origin at −50 | Q-AE-008, L-44, L-45, Q-AE-014 |
| B7 | Probe Pixels in Wide, with the GPU on | Log: `gpu_possible` false, and no GPU render | L-31 |
| B8 | Probe Pixels on the GPU: preview 2000 frames of 3840 × 2160 | Log: the footprint reaches a level and stays there. See: no message about memory | L-18 |
| B9 | Probe Calls: choose *Fail in* Pre-render, then Render, then Change | See: count the dialogs and read their text | L-16 |
| B10 | Probe Calls: click *Show a message* | See: a plain message without a sign of an error | L-42 |
| B11 | Probe Calls: click *Count up* three times, undo once, and click *Write to log* | Log: the count in the sequence data stays at 3, and the one in the parameter goes to 2 | Q-AE-011 |
| B12 | Probe Calls: save, duplicate the layer, change the copy, close, open, undo and redo a deletion | Log: which data comes back after a flatten, and the identifiers | L-29, L-37, Q-ADOBE-ANY-011 |
| B13 | Probe Calls: click *Ask for a word*, *Choose a color*, and *Run 1000 steps*. Read the name of the options button and click it | See: the dialogs, and *Probe...* on the button. Log: the answers | Q-AE-016 |
| B14 | Probe Params: change each value, key the point, and draw a mask with a corner at a known pixel. Render at full and half resolution | Log: points, the 3D point, and vertices at both resolutions | L-40, L-41, Q-ADOBE-ANY-007 |
| B15 | Probe Params: choose a color in a 32-bit project with a value that 8 bits cannot hold | Log: `color` and `color_bytes` | Q-ADOBE-ANY-008 |
| B16 | Probe Params: use the checks *Hide*, *Disable*, and *Rename the target*. Then click *Hide raw*, *Show raw*, and *Disable and rename raw* | See: what changes in the Effect Controls panel and in the Timeline | Q-AE-007 |
| B17 | Probe Params: click *Add two to Number*, then undo | See: two keyframes, and how many undos remove them. Log: `keyframe` without an error | Q-ADOBE-ANY-012 |
| B18 | Probe Params: look at the Effect Controls panel | See: the whole number without decimals, the group *Look* that closes, the line in the popup, and no field for text | Q-ADOBE-ANY-005, Q-ADOBE-ANY-006, Q-ADOBE-ANY-009, Q-ADOBE-ANY-010 |
| B19 | Probe Scene on a layer that starts at 2 s of its composition: put `Main.mov` there and click *Read five frames* | Log: the frame number in the color of the middle pixel, against the layer's own time | L-43 |
| B20 | Probe Scene: click *Work for ten seconds*, and cancel the second time | See: one progress window or two | L-46 |
| B21 | Probe Scene: click *Finish in 5 seconds*, and touch nothing | See: the picture turns red. Whether it turns green by itself after 5 s is the answer. Then change the time and come back | L-48 |
| B22 | Probe Scene on Camera, at half resolution, and in a composition with a pixel aspect of 1.46 | Log: the size of the image plane | L-51 |
| B23 | Probe Scene: compare a cone feather of 0, 25, and 100 percent with the picture of After Effects' own light | Log: `cone_feather`. See: the width of the soft edge | L-52 |
| B24 | Probe Scene on a layer with time remapping from Speeds: click *Write to log* | Log: the source's second for each second of the layer | Q-AE-017 |
| B25 | Install `ProbeProjectOld`. Apply it, set *First* to 33, save, and quit. Install `ProbeProject`, and open the project | Log: `added` is 6 and `added_slider` is 60. No crash at the first save | L-39 |
| B26 | The same project: look at the arbitrary callbacks of the first save and the next opening | Log: whether the value that equals its default is flattened and unflattened | L-38 |
| B27 | Anamorphic with Probe Pixels | Log: the pixel aspect in each command | Q-ADOBE-ANY-013 |
| B28 | Render a composition with Probe Calls with `aerender` | Log: `render_engine` with the answer true, and no window | Q-AE-013 |
| B29 | Spotlight and Vignette: change each parameter, use the menu of Spotlight, preview, save, and open | See: no difference to the mini host's description in `Plan.md` | The two adapters |
| B30 | Look at the Effects menu and at the transitions | See: every AEGrip effect is a filter | Q-AE-015 |
| B31 | Title and FxDynamicBrightness of `AEGrip-Examples`: click the fade, choose each preset, undo each, and do it again on a layer that starts at 2 s | See: the keyframes in the Timeline, their places, one undo for each click, and the picture at once | Keyframes |
| B32 | FxSimpleColorCorrector of `AEGrip-Examples` on three layers of a composition: go to the next and the previous one, and undo | See: the time marker at the start of each layer, also of one that starts before this one | The time marker |
| B33 | ColorGrid of `AEGrip-Examples`: click a cell, choose a color, and cancel the second time. Do it in a project with a working space and 32 bits | See: the chosen color in the cell and in the picture, and no change after the cancel | The color picker |
| B34 | Supervisor of `AEGrip-Examples`: change the mode, open the menu, save, open the project, and undo the mode | See: the entries of the mode in the menu each time, and the row that was chosen | Entries at run time |
| B35 | SmartyPants of `AEGrip-Examples`: change the background color of the composition, and undo | See: the frame renders again each time | The background color |
| B36 | Checkout of `AEGrip-Examples` in After Effects and in Premiere Pro | See: the name *More...* on the button in After Effects, and Premiere Pro's own word there (Q-PPRO-019) | The Options button |

## 6. Part C: Premiere Pro

| Step | Do | Look for | Answers |
| --- | --- | --- | --- |
| C1 | Probe Pixels: choose *Test card*, and set *Grow* to 50, in software and with Metal | Log: the size, the origins, and what the filter gets | Q-PPRO-015 |
| C2 | Probe Pixels on Fields, in software and with Metal | Log: `height` against the sequence, `field`, and the frames | L-27, L-28 |
| C3 | Probe Params on Fields, in software, with the point at a known pixel | Log: the point in the pixels of a whole frame or of a field | L-27 |
| C4 | Probe Pixels in a sequence of 20000 × 1000, or the largest size Premiere Pro allows | Log: `filter_render`, or a render in software | L-30 |
| C5 | Probe Pixels on the clips of Speeds, and on Subclip, with Metal | Log: clip time against sequence time, the media time, and the content start | L-25, Q-PPRO-016, Q-PPRO-017 |
| C6 | Probe Pixels on Anamorphic | Log: the pixel aspect in both paths | Q-ADOBE-ANY-013 |
| C7 | Probe Pixels in an 8-bit sequence, one at maximum bit depth, and one with HDR | Log: the formats | Q-PPRO-014 |
| C8 | Probe Clip on a normal clip, a color matte, an adjustment layer, and the clips of Speeds. Click *Write to log* on each | Log: which functions answer, and the units of start and length | L-33, L-34, L-35, L-47 |
| C9 | Probe Clip: rename the clip in the timeline | Log: whether a render follows by itself | L-33 |
| C10 | Probe Calls: use every row, click *Plain button* at the end, and read the name of the options button | See: whether the plain button is there and can be clicked. Log: its `error`, a line `plain_button`, the picker, the script, the steps, and the button's name | Q-PPRO-008, Q-PPRO-010, Q-PPRO-012, Q-PPRO-013, Q-PPRO-019 |
| C11 | Probe Calls: save, close, and open. Copy the clip | Log: the commands that ask for flat data | L-37 |
| C12 | Probe Calls: read the list of suites | Log: the transform, matte, and channel suites | Q-PPRO-009 |
| C13 | Probe Scene: apply it | Log: `no_camera` and no lights | Q-PPRO-011 |
| C14 | Probe Params: use the checks *Hide*, *Disable*, and *Rename the target* twice, and the raw buttons | See: what changes. The 3D point has no row, and the parameters after it have the right values | Q-PPRO-003, Q-PPRO-004, Q-ADOBE-ANY-010 |
| C15 | Probe Calls: choose *Fail in* Render | See: what Premiere Pro shows for a failed render | L-16 |
| C16 | Look for Vignette and the other effects among effects, transitions, and generators | See: filters only | Q-PPRO-021 |

## 7. Part D: builds that load in another way, and Windows

These builds can keep a host from starting or crash it. Save everything first, and use an empty project. Install one
of them at a time by its name, and remove it at the end of the step.

| Step | Do | Look for | Answers |
| --- | --- | --- | --- |
| D1 | `scripts/probes.py install ProbeRefusal`. Start After Effects | See: whether *AEGrip Probe Refusal* is in the menu | Q-AE-005 |
| D2 | `scripts/probes.py install ProbeFlags`. Start After Effects, and apply the effect | See: the warning about flags, or none | Q-AE-006 |
| D3 | `scripts/probes.py install ProbeFlatPlace`. Apply it in a scratch project, and click *Options* | See: a crash, or none | Q-AE-004 |
| D4 | `scripts/probes.py install ProbeNames --unsigned`. Start After Effects | See: the effect is missing. Read `Plugin Loading.log` in After Effects' preferences folder | Q-ADOBE-ANY-002 |
| D5 | On Windows: A1 to A20 again with `windows-release`. The effects render on the CPU there | The same as above. A difference to the Mac gets a row of its own in section 8 | Each question of part A, and Q-ADOBE-ANY-003 with a start without a message about flags |
| D6 | On Windows: B1 to B4, B9 to B13, B20, B25, B28, and C8 to C14 | The parts with a Windows form: controls, dialogs, windows, and text | The questions of these steps |
| D7 | On Windows with a display scale of 150 percent: B3 | See: the image and the text in a row are sharp and in place | L-05 |

No probe covers these:

- Q-AE-010 is about the command hook of a general plug-in. AEGrip registers none.
- Q-ADOBE-ANY-004 is about several effects in one binary. AEGrip builds one effect in a binary. The limits of the names are
  checked when an effect is declared.
- YUV frames in Premiere Pro, CUDA, and DirectX 12 come after 0.1.

L-53 asks whether every quirk of the registry holds. It is answered when each quirk above has an answer.

## 8. Answers

| No. | Host and version | System | Answer | What AEGrip changes |
| --- | --- | --- | --- | --- |
| | | | | |
