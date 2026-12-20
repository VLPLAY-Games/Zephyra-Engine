# Content Browser (3.2)

Use the Content Browser grid or folder tree to work inside the project's `Assets`.
Import metadata (`.zmeta`, `.zimport`) and generated manifests stay hidden.

## Search and references

- Search matches all space-separated words against path, registered type and tags.
  A nonempty search/type/tag filter searches the entire Assets tree. **Recursive**
  also lists the entire tree; an unfiltered grid shows the current folder.
- Names and tags use Unicode case folding, including Cyrillic, Greek and expansions
  such as `Straße` → `strasse`. The generated Unicode table has no runtime dependency
  on Python; its generator records the database version.
- Type is an exact registered type, e.g. `texture`, `model`, `font`, `audio_event`.
  Tags are comma separated metadata values, edited through **Edit tags** on a file
  or folder. Hover a tile to see its type, ID and tags.
- **Dependencies** and **Who uses this asset?** display direct registered references.
  Click a result to reveal it; project settings references open Project Settings.
  Folder queries include all contained assets. **Copy stable reference** copies
  `asset:<id>`; **Copy path** copies its logical path.
- **Refresh** rebuilds the database after external filesystem changes. There is no
  automatic filesystem watcher in this package.

The dependency reader includes native asset-bearing fields, typed IDs, project
icon/start scene/localization settings, glTF/GLB external buffers/images,
OBJ/MTL, USDA and relative audio-event clips. Display names, translations and
visual-script display text are preserved. Unknown formats need explicit metadata
dependencies; the browser cannot infer arbitrary user-defined binary references.

FBX/binary USD dependencies come from a successful Blender import whose source
and discovered dependencies still match their snapshots. Import first when the
browser reports missing/stale discovery. Moving resources referenced from an
opaque binary is rejected when their internal paths cannot be rewritten safely.
Deleting the selected unimportable opaque source itself is permitted when no
other asset uses it. See [the adapter limits](ASSET_PIPELINE.md).

## File operations

Right-click a tile or folder for **Move / Rename**, **Duplicate**, **Edit tags**,
**Delete safely**, import settings and creation. Right-click empty grid space for
creation. Move destinations are full project paths, for example
`Assets/Characters/Hero.png`. Rename retains the extension; duplicate currently
accepts one file, assigns a new ID, preserves settings/tags and rebases relative
resources. Folder moves preserve every contained asset's ID and sidecars.

Moves rewrite supported serialized path references and explicit dependency paths;
stable ID references remain valid. Deletion shows registered users and refuses to
delete a referenced asset, including project entry scenes/icons. Collisions, detected external changes,
internal/hidden destinations, path escapes and unsupported rewrites fail before
publication. Empty folders can also be moved/deleted; unknown contents are protected.

All documents must be saved and Play/build/import stopped before file operations.
The editor pauses document interaction while the background command runs, keeps
redrawing its progress window and offers **Cancel operation**. Successful source
changes close clean auxiliary documents, reload the scene/settings and refresh
resource caches before the next frame, then request a new import. Current scene
Undo history is reset; unified asset Undo/redo remains stage 3.3.

The writer lock is shared with import/export. File edits keep byte-exact backups
in `Library/content-transaction`, validate references, then atomically publish a
source manifest. Errors/cancellation restore the old files and metadata. Every
subsequent writer recovers an interrupted process before proceeding. This is
process-crash recovery, not an external backup or a guarantee against storage
hardware/power failures. Do not remove Library while a command is running.
Old cooked indexes remain available for dependency diagnostics; build/export
still reject stale source snapshots and reimport before producing a game.

## Create and import

The menu provides native scene/prefab, material/shader graph, visual script,
animation/controller/3D animator, timeline, Input Actions, render pipeline,
behavior tree and navigation creators. Navigation bakes the current static scene
and needs walkable geometry; a prefab uses the selected entity.

Texture, triangle OBJ, silent WAV, custom GLSL, localization, sprite atlas,
weighted skeleton 2D, audio event, font asset, identity LUT and data have default
creators. Atlas/skeleton/event dependencies are real generated PNG/WAV assets
under `Assets/GeneratedDefaults/<id>`. A new `.zfont` uses the first imported
TTF/OTF; import a face first if none exists. Default creators require their native
extensions; they never put OBJ bytes in an FBX, or PNG bytes in a JPEG.

**Import file (any registered type)** copies a source path to an explicit Assets
destination and runs the normal cooker. External multi-file formats require their
resources to be present in Assets at the declared relative locations. Detailed
format validation/conversion remains the importer's job; conversion errors appear
in Asset Import/Console and retain the original source for correction.

Put valid asset files in `Editor/ContentTemplates` to extend the creation menu
without changing editor code. Each file becomes a named template and is copied
with a fresh metadata ID, after destination/reference validation. Templates can use
any registered type; referenced project resources must already exist. These are
asset prototypes, not executable editor plugins.

## Audio preview

Hover an audio tile to reveal **Play**. Click to play; click again to stop.
Hovering alone never starts a voice. Only one preview voice exists at a time;
controls show playing/stopped, duration and a separate preview volume. Deleting
its source, changing project or shutting down stops it. Audio uses the dedicated
`editor` mixer bus; the original four-bus gameplay snapshot API leaves it alone.
WAV/OGG/MP3 use the existing decoder; FLAC needs its imported WAV derivative.
A physical output device is required to hear playback.

## Image preview

Double-click PNG/JPG/JPEG/ICO or select **Preview**. The dockable Asset Preview
window reads the original bytes and shows format, dimensions and source size.
Use **Fit**, **1:1**, Zoom or the mouse wheel; drag the middle mouse button to pan
an enlarged image. Alpha is shown against a checkerboard.

ICO exposes each directory entry in the frame picker, supports PNG payloads and
uncompressed Windows BI_RGB DIB at 1/4/8/24/32 bits, palette colors, AND masks and
32-bit alpha. Other DIB compression/header layouts report an error. Bad ranges,
truncated images/palettes and mismatched PNG dimensions are rejected.
Previews accept sources up to 128 MiB and decoded images up to 32 megapixels,
within the active GPU's texture-size limit. They do not rewrite source images.

## Font preview

Open TTF/OTF or `.zfont`. Edit the UTF-8 sample, enter 6–128 px and **Apply size**.
The lower preview uses the same HarfBuzz/Bidi layout, font fallback and rasterizer
as the game. It shows family/subfamily, total glyphs, representative primary
coverage, shaped/missing/fallback glyph counts and the fallback files used.
Missing CJK/RTL glyphs remain visible as missing; preview never silently swaps in
an unrelated system font. Use `.zfont` to author an explicit fallback chain.
The text input itself uses the editor UI font; the rendered sample is authoritative.

Available style is the face stored in the selected file. Collections, variable-font
axis editing and synthesizing missing styles are not provided. The existing runtime
font cache holds 64 font/size combinations; if exhausted, preview reports it, and
an import cache refresh/editor restart clears it. Font source files are preserved.

## CLI and verification

Python 3.8+ is needed only on the editor/build host; no pip packages are needed.

```sh
python3 tools/asset_pipeline/pipeline.py --project /project browser list
python3 tools/asset_pipeline/pipeline.py --project /project browser tags Assets/Hero.png --tags hero,gameplay
python3 tools/asset_pipeline/pipeline.py --project /project browser move Assets/Hero.png --destination Assets/Art/Hero.png
python3 tools/asset_pipeline/pipeline.py --project /project browser duplicate Assets/Art/Hero.png --destination Assets/Art/HeroCopy.png
python3 tools/asset_pipeline/pipeline.py --project /project browser create lut --destination Assets/Identity.cube
python3 tools/asset_pipeline/pipeline.py --project /project browser delete Assets/Art/HeroCopy.png
ctest --test-dir build --output-on-failure
```

`content_browser` covers moves/IDs/references, relative resources, safe deletion,
collision/extension/path/lock checks, duplicates, tags, templates, failed writes,
cancellation and interrupted-process recovery. `content_assets` creates real
prototypes, cooks them and loads atlas/skeleton/audio events/fonts natively,
including independent editor audio gain. `ico_decode` checks decoded pixel colors,
palettes/alpha/masks/ranges and Unicode casefolding. Native editor smoke checks
cover the image/ICO and shaped font preview windows.
