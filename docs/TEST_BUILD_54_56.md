# TEST ONLY: 5.4 and 5.6

This development checkpoint is not release 1.0.0. Stable release remains gated
by the roadmap, including OpenXR and physical-device validation.

## Implemented

- Thin Linux/Windows launchers with versioned C module contracts, public-layout,
  compiler/configuration checks, repair diagnostics and recovery tests.
- Separate editor/runtime packages, individual Hub module updates with compatible
  replacement and rollback, and preserved unchanged launchers/dependencies.
- Auto/2D/3D/Mixed renderer selection from cooked content, conservative dynamic
  loading, explicit override errors, SDK profiles/static archives/public headers,
  selected-profile hashing, installation and generated-script registration.
- Owned native Actor/settings workspace with per-document tabs and histories,
  embedded Actor Event Graphs, persistence, dirty-close/save review, DPI/placement,
  maximize/minimize/restore and cross-window asset drag-and-drop.
- Persistent nested Hierarchy folders, cycle-safe reparenting and scene Undo/Redo.

## Verification

Linux native CPU/OpenGL suite: **63/63**, no skips. Windows under Wine:
**66/66**, no skips. All **18** Linux/Windows/Switch × Debug/Release ×
2D/3D/Mixed configurations build and pass symbol/linker-map exclusion checks.
Linux Native Release packaging, SDK/preflight failures, repeat export and GUI
smokes pass. Both Linux and Wine Actor lifecycle tests cover two documents,
duplicate-open focus, asset drag, embedded graph save/reopen/compile and window
state changes. Compatible module update/rollback passes on both hosts.
Final archives pass ZIP CRC and distribution checks with no shipped Python.

See [module measurements](DESKTOP_MODULES.md#comparative-profile-measurements)
and [workspace ownership](EDITOR_WORKSPACE.md). Profile partitioning excludes
unused renderer code; common scene/physics/animation remain shared. Benchmarks
are samples on a Mesa SVGA3D development host, not device performance guarantees.

Physical Windows taskbar/DPI/multiple-monitor behavior, NTFS cache relocation
and Switch execution/performance remain manual release gates. Wine's filesystem
rejects directory symlinks/junctions; relocation failure preserves the original
cache and is reported explicitly.

## Try the packages

Use a fresh extraction directory and back up projects. Download the offline
bundle from the TEST ONLY GitHub prerelease and extract it. Extract the Hub ZIP
for your OS, launch it, choose **Open local catalog**, select the bundle's
`index.json`, then install the engine. This uses local packages, without depending
on a production online feed. Alternatively extract the engine ZIP and launch
`zephyra_editor.exe` on Windows or `./zephyra_editor` on Linux. Keep all adjacent
libraries, assets and SDK files. Linux extractors must preserve executable bits.
The archives contain the interpreted portable SDK; source AOT builds still need
a supported toolchain. These packages do not bundle cross-compilers.
