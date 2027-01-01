# AGENTS.md

## Project Overview

**AEGrip** is a C++20 framework for After Effects and Premiere Pro effects, the Adobe counterpart of
FxGrip (`../FxGrip`) and OfxGrip (`../OfxGrip`). Its public API uses Adobe's concepts and names. Two
adapters on top of it offer FxGrip's and OfxGrip's models.

- `Docs/Plan.md` — the scope of 0.1, the steps, the decisions.
- `Docs/Layering.md` — the design and its rules. Read it before adding a file.
- `Docs/Parity.md` — what AEGrip does with each part of FxGrip and OfxGrip.
- `Docs/Live.md` — the run list for the live phase, and which probe answers which question.
- `Docs/Tools.md` — the tools shared with OfxGrip and how to take or offer one.
- `../Research/` — the decisions (D-…) and the host quirks registry (Q-…).

No Adobe application has run AEGrip yet. State a result as "checked in the mini host" or "checked in
unit tests" until a live run confirms it.

## Build & Test Commands

```bash
cmake --preset debug && cmake --build --preset debug && ctest --preset debug
```

On Windows, the first line runs in Visual Studio's x64 developer prompt. The second one runs after it, in the
`x64_arm64` prompt, and only compiles:

```bash
cmake --preset windows && cmake --build --preset windows && ctest --preset windows
cmake --preset windows-arm64 && cmake --build --preset windows-arm64
```

`AEGRIP_AE_SDK` names the After Effects SDK's folder. On the Mac it defaults to `local/AfterEffectsSDK-2`, on Windows
to `local/AfterEffectsSDK`.
`AEGRIP_PPRO_SDK` names the Premiere Pro C++ SDK's folder, and defaults to the newest one in `local/`. Without it, the
build leaves out Premiere's GPU filter and the shared sequence data. Without the After Effects SDK, it leaves
out the bridge, `plugins/`, `probes/`, and `tests/minihost` with its tests.
`AEGRIP_BUILD_PLUGINS`, `AEGRIP_BUILD_PROBES`, `AEGRIP_BUILD_TESTS`, and `AEGRIP_BUILD_MINIHOST` choose the parts that
another project's build takes. `../AEGrip-Examples` is such a project.

The Full Check runs before every commit: the presets `debug`, `asan-ubsan`, `tsan`, and `coverage`, then
`scripts/coverage.sh build/coverage`. Run long builds through the shared queue
(`../../InferKit/Tools/lmc/lmc.py run`). The disk is nearly full, so keep `AEGRIP_FULL_DEBUG_INFO` off.

GitHub's runs (`.github/workflows/ci.yml`) have no Adobe SDK. They cover neither the bridge, the plug-ins, the probes,
nor the mini host, so a green run does not replace the Full Check.

## Rules

- **No Adobe file enters this repository.** Adobe's terms allow the SDK for development and forbid passing
  its files on. The SDK's path is a build option. Only `src/ae/bridge/`, `include/aegrip/raw/`, `probes/`,
  and the mini host include its headers.
- The repositories under `local/` are for study (D-001). Never copy, port, or closely paraphrase their code.
- A file includes only its own layer and the layers below it. The build fails otherwise.
- An imported tool changes in place, followed by `scripts/import-tools.py record`. A fix that OfxGrip
  needs too goes into the table of `Docs/Tools.md`.
- Never edit `../FxGrip` or `../OfxGrip` from here. Other sessions work there.
- Render hooks are `const` and read only the snapshot (D-002, D-003).
- No lock is held across a call into the host. No environment variable is read at render time.
- Code asks `HostProfile` for a quirk or a capability, never for a host name (D-005).
- No exception crosses an entry point.

## Probes

`probes/` holds effects that log what a live host does. They are no samples, and no release contains them.
`AEGRIP_BUILD_PROBES` turns them off. A new question in section 7 of `Docs/Plan.md` gets the next number and a step in
`Docs/Live.md`, and so does a new Adobe quirk. A test fails otherwise. `scripts/probes.py` installs the bundles into the
folder of the Adobe applications. Ask the developer before that. `scripts/probe-report.py` reads the logs.

## Code Conventions

- C++20, `.hpp` and `.cpp`, one subject per header. Namespace `aegrip`, opened by `AEGRIP_NAMESPACE_BEGIN`.
- PascalCase types, camelCase functions, a trailing underscore on member data, `k` before constants,
  `enum class`. Tabs for indentation.
- `if` always has a block. Guard clauses come before nested conditions.
- Public types and functions have a `/*! ... */` comment with the version that introduced them.
- An inline comment states only what the code cannot: an invariant, a host quirk with its ID, or a
  deliberate omission.
- A test's name states what it proves. Test programs link `aegrip_test_main`, which keeps their files in
  the build folder.

## Documentation Style

Direct technical statements in American English and the present tense. One fact per sentence. No
antithesis, no dramatic em-dashes, no filler.

## Safeguards

- Ask the developer before creating or publishing a repository, and before `git restore`, `rm`, `branch`,
  `merge`, `rebase`, or `reset`.
- Commit messages and pull requests carry no attribution to an assistant.
