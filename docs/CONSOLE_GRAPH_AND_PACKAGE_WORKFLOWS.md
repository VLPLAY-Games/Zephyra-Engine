# Console, graph validation and package protection

## Console and Scene diagnostics

Editor Console and the Debug player share the same command registry and help.
Commands and graphics keys are case insensitive in the console. Quoted Actor
and variable names keep their original case. `help` lists commands;
`render.keys` lists every graphics setting supported by both the console and
the Get/Set Render Setting graph nodes. Unknown keys, non-finite values and
trailing arguments are rejected before mutation.

Suggestions appear above the input. Up/Down chooses a suggestion, Tab completes
it, and clicking a suggestion chooses it. Once arguments are entered, command
help remains visible and Tab leaves those arguments intact. Empty input gives
access to command history; unknown prefixes show an explicit empty result.
`clear` clears visible and queued output while retaining history. Debug player
input is captured while the console is open and held controls are released
before gameplay resumes. Release players contain no interactive console.

`stat fps`, `stat render`, `stat memory`, `stat cpu` and `stat gpu` toggle their overlays. `stat all`
enables all; `stat off` resets the overlay selection. Overlays live for the
current application session and appear in both Scene and Game previews.
Frame time is elapsed host frame time, not an invented CPU execution metric.
Submitted mesh triangles include depth/shadow repetitions. GPU timings are
available only from a completed asynchronous timestamp capture; `stat gpu`
enables it and reports pending/unavailable samples explicitly. `stat cpu`
enables profiling of the work-frame wall time, including waits inside rendering,
not OS thread execution time. These diagnostic captures have an opt-in cost.
Release CPU allocation
tracking is explicitly unavailable; these figures do not represent GPU
residency or total process memory.

Console supports severity filters, category colors, copying visible text,
font scaling and reversible Fullscreen. Runtime output distinguishes severities
and keeps a bounded worker queue and bounded history. Overflow is reported.
The structured logging callback supplies sequence, monotonic time, severity,
origin, subsystem, context and message. Record strings are valid only for the
callback duration. Install callbacks before starting producers and remove them
after joining producers. Engine macros attribute their source subsystem;
editor translation units use `editor` origin and gameplay Print nodes use
`game/script` with Actor or Scene context. No per-frame success logging is added.

Scene view modes are Lit, Wireframe, Unlit, Normals and Triangles. The triangle
legend describes per-visible-mesh geometry cost, not overdraw or measured GPU
time. Modes use view-local renderer policy, preserve picking/gizmos and never
rewrite saved materials. Diagnostic modes disable temporal/post effects and
costly lighting passes. Return to Lit to restore normal rendering.

Graphics / Quality opens the scene rendering controls in Project Settings.
Full preview quality follows the scene or assigned pipeline asset; lower
preview quality intentionally overrides expensive passes. Settings include
post effects, AA, exposure, environment intensity, SSAO, shadow resolution and
distance. Camera Draw Distance updates all scene cameras and the Scene preview.
Runtime Set Render Setting nodes use the same validated policy. LUT uses the
dedicated Set LUT node. `draw_distance` requires an existing camera.

Save/Load Render Settings nodes store `ZQUALITY 1`: pipeline, lighting and
camera distance, plus LUT path. Loading validates a complete candidate before
applying it; invalid or duplicate fields leave the live scene unchanged. Existing
`ZPIPELINE` presets remain readable. These runtime presets are separate from
authoring pipeline assets and are bounded to the configured user directory.

## Compile and Save All

Visual Script and embedded Actor Event Graph offer Compile, diagnostics linked
to the failing node, and the last successful generated C11. The Scenes panel
also offers Compile Scene Script, opening the owning graph without creating
hidden Actors. Compile uses the export resolver/compiler; it does not invoke
a native compiler or export a game.

Live graph changes, Undo/Redo, parent edits, deletion and replacement invalidate
the preview. Dependency checks compare file contents, including changes with
unchanged timestamps. An unsaved parent Actor must be saved before validating
its dependent graph. Failure preserves the previous valid output and labels it
out of date. Compile is disabled during Play. Play requests Save All when graph,
Actor or animation documents are dirty rather than silently saving them or
continuing after a failed write.
Interpreted execution shares the export resolver and pin/type checks without
generating C11 at runtime. An invalid source graph is disabled with a node/path
diagnostic cached until reload, rather than repeatedly executing malformed links
or flooding the log. Other valid scripts can continue running.

File -> Save All, Ctrl+Alt+S and Content Browser Save All open one review.
Dirty primary/additive scenes, graphs, inactive Actor/property tabs, materials,
animation documents, timelines, project settings and Input Actions are listed.
Companion files are grouped with their owner. Select all/none, Save Selected and
Save All are available. Unchecked rows remain dirty. Canonical destination
conflicts are rejected, including Windows case aliases. Successful rows are
removed after a partial save; failed rows remain selected for retry. Exceptions
and failed writes keep the editor and remaining documents open.

The native window close button and File -> Exit use the same review. Saving only
some documents or choosing Don't Save requires explicit discard confirmation.
Back returns to the list; Cancel leaves the application open. Opening a different
graph/animation document no longer ignores a failed save. Reopening the current
graph focuses its existing unsaved contents.

## Encrypted packages

Project Settings -> Build keeps two distinct optional modes:

- Obfuscation key: legacy `ZPAK 2`, reversible masking, not encryption. Its seed
  is public and direct-stream payloads are unmasked.
- Encrypt package: `ZPKE 1`, an authenticated envelope around a complete archive,
  using the unmodified Monocypher 4.0.2 incremental XChaCha20-Poly1305 API.

Both require Pack Assets. Choose one mode; the builder rejects both together.
Defaults retain ordinary `ZPAK 1` output. Existing v1/v2 archives remain readable.
Encrypted output requires package ABI **3** SDKs/AOT kits. Desktop module ABI is
Linux **8**, MinGW Windows **9**; script ABI remains **2**. Rebuild/reinstall old
binary kits. Old readers reject the new envelope; encrypted exports are not a
1.0.0-compatible archive. Turning protection off and rebuilding restores ordinary
output without changing original source assets.

Generate / rotate key creates a random 32-byte key using the OS random source.
Alternatively enter exactly 64 hexadecimal digits and Store key. Passwords are
not accepted or derived. The local `.zephyra-package.key` file is excluded from
Git by project-local ignore defaults, not embedded in shared project settings, and never included in diagnostic
logs. Unix files are owner-only; Windows files inherit the project directory's
ACL, so keep that directory private. The build can instead obtain the key from
`ZEPHYRA_PACKAGE_KEY`, avoiding a project key file.
New projects include the ignore rules; Store/Generate adds them to existing
projects without replacing existing rules. Already tracked keys must be removed
from the Git index manually: adding an ignore rule does not erase Git history.

Ship offline key is off by default. Enable it for a locally runnable offline
package: the builder writes `data.zpak.key` beside the desktop game or inside
Switch RomFS. Otherwise the host must supply `ZEPHYRA_PACKAGE_KEY` or use
`z_pak_mount_key`. The standard Switch export requires Ship offline key; a custom
key provider needs a custom host. A client-distributed key can be extracted; encryption is not
DRM, code protection or a guarantee against extraction on an owned client.
Keep old keys privately backed up before rotating. Rebuild and deploy the
archive/key as a matching pair. Missing/invalid keys and authentication failure
produce explicit package diagnostics; a wrong key and damaged ciphertext share
the authentication-failure diagnostic.

Coverage includes index names, complete scene/audio streams, graph assets and
localization tables inside `data.zpak`. Generated C, compiled native code,
`game.zproject`, debug symbols, build intermediates and original project assets
are outside the envelope. Do not distribute the generated directory.

The envelope authenticates its version, total size and chunk positions, with
64 KiB chunks and fresh OS-generated nonces. Encryption is deliberately not
byte-reproducible. Working memory for transformation is bounded to two chunks.
Before mounting, the runtime verifies the complete envelope into a private
temporary plaintext archive. This preserves existing random-access streaming
without unbounded memory use. Temporary storage must fit the archive; the
existing stdio archive size limit also applies. Normal unmount/exit removes the
temporary archive; forced termination or power loss can leave it behind. Switch
uses SD storage, whose filesystem permissions are not a confidentiality boundary.

Monocypher's upstream BSD-2-Clause/CC0 license is shipped with engine, SDK and
game notices. This integration does not replace or modify its algorithms.

## Verification

The shared batch covers graphics policy transactions and generated/interpreted
graph parity, structured concurrent logs, Debug console events, graph preview
invalidation, package round trips, missing/wrong keys, damaged/truncated/future
envelopes, streaming, key permissions and SDK capability markers.

`ZEPHYRA_AUTOTEST=saveclose` exercises real review buttons: Cancel, selective
save, discard Back, a partial write failure, retry and reopening the scene-owned
graph. Native Release runs it before removing the software OpenGL test driver.
Cross-platform encrypted fixtures can be read with
`stage591012_test --read <stage591012-fixture>`.

Native Windows hardware, physical Switch and release-candidate usability checks
remain part of the stage 5.18 hardware gates; Wine/headless CI are recorded
separately from those checks.

### Local acceptance checkpoint

| Configuration | Result |
| --- | --- |
| Linux GCC 13.3 Release | Full warning gate; 72/72 CPU/OpenGL tests |
| Linux GCC 13.3 Debug | Full warning gate; 67/67 CPU/OpenGL tests |
| Windows GCC 13 MinGW | Full Release warning gate; 60 CPU tests through Wine and a separate diagnostic GL check |
| Linux and Windows/Wine UI | Real Save All/close button workflow passes, including partial failure and retry |
| Encrypted exports | Linux and Windows games run the graphics menu and apply AA/exposure/shadows/draw distance in the render graph |
| Archive interchange | Linux-produced archives read under Wine; Windows-produced archives read on Linux |
| Switch devkitA64 15.2 | Debug/Release fatal-warning builds and host NRO layout checks |

GitHub Actions runs the shared CPU/GL/sanitizer and native packaging workflows
on push. This local checkpoint does not claim a completed native Windows
hardware or physical Switch test, and does not publish a binary release.
