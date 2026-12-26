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

`src/core/Services.cpp` is not taken. It holds only the names of OpenFX's action phases.

## Offered to FxGrip and OfxGrip

The sessions that own those repositories make the change there.

| What | From | FxGrip | OfxGrip |
| --- | --- | --- | --- |
| `FlatType`: an author's value type as versioned, checked bytes | `core/FlatType` | Open | Open |
| `SharedCache`: one computation for several render threads, within a memory budget | `core/SharedCache` | Open | Open |
| Tests of `Digest`, `Uuid`, `JsonValue`, `StringTable` on their own | `tests/core/` | — | Open. Its tests reach these tools through others |

## Found in FxGrip only

None yet. The port matrix (`Parity.md`) lists them.
