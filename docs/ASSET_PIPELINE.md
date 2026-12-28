# Asset database and offline import (3.1)

This package implements asset import and cooking. Content-browser search, tags,
move/rename operations, dependency browsing and its context menus belong to 3.2.

## Use in the editor

Open **Window → Asset Import**. The editor starts a background desktop-profile
import when opening a project. Imports also run before Build Game, including the
headless build command. Existing native scene and script files remain editable
sources; texture/model conversions are read through the current Library manifest.

The import window supports:

- Source selection; Ctrl-click selects a batch. Selecting one source loads its
  effective profile settings into the controls. Metadata is available below them.
- Desktop/Switch/mobile *asset quality* profiles, Max In-Game Resolution, sRGB or
  linear filtering, normal maps, mipmaps, worker count and forced reimport.
- Static-mesh reduction, locked borders, error tolerance and up to three LODs
  with individual reduction percentages and increasing world-space distances.
- Original/imported geometry and LOD previews, triangle/vertex counts, diagnostics
  and actual reduction results. A triangulated derivative has one polygon per
  triangle; a requested percentage can be limited by seams/borders/error tolerance.
- Apply settings followed by reimport, Import All, metadata scan and cancellation.
- A separate **Preview original PNG reduction** operation. It changes no source.
  **Replace original from preview + keep backup** explicitly replaces that PNG
  only after checking its ID and both source/preview hashes. The byte-exact backup
  goes to `SourceBackups/<id>/<source-hash>.png`, outside disposable Library.

Source replacement currently accepts PNG only. Other texture sources can be
reduced as derived copies without changing the source format/file.

Imports and exports share a project writer lock. A second writer reports an error
and can be retried. The editor launches the native C++ coordinator with embedded codecs.
For FBX or binary USD, configure an Assimp CLI build with support for the requested input
format and GLB export in Editor Settings or via `ZEPHYRA_ASSIMP`. Verify rig and
animation compatibility on representative projects before switching adapters.

## Command line

```sh
cmake -S . -B build
cmake --build build -j4

build/editor/zephyra_editor --import-assets /path/to/project --profile desktop
# For FBX/USD:
build/editor/zephyra_editor --import-assets /path/to/project \
  --assimp /path/to/assimp --profile desktop
```

The coordinator can also be used independently from the project directory:

```sh
/path/to/build/zephyra_assets scan
/path/to/build/zephyra_assets settings \
  Assets/Terrain.png --profile switch --json '{"max_resolution":512,"normal_map":false}'
/path/to/build/zephyra_assets settings \
  Assets/Rock.gltf --profile desktop \
  --json '{"reduction":25,"lock_border":true,"error":0.01,"lods":[{"reduction":50,"distance":20},{"reduction":75,"distance":50}]}'
/path/to/build/zephyra_assets import \
  --profile switch --jobs 2
/path/to/build/zephyra_assets export \
  --profile switch --destination "$PWD/Build/generated/cooked"
```

`scan` creates missing stable metadata, validates dependencies and keeps an existing
cooked generation. `settings` validates the complete batch before writing and rolls
back IO failures. The CLI settings command does not itself cook; run `import` next.
`import --force` recomputes outputs. SIGINT/SIGTERM or `--cancel-file <path>` cancel
work, including child conversion processes. An unsuccessful/cancelled import keeps
the previous published profile index and runtime manifest.

`preview-source Assets/File.png --codec ... --max-resolution 512` produces
`Library/source-previews/<id>/preview.png` and its JSON receipt.
`apply-source Library/source-previews/<id>/preview.json` is the explicit replacement
step. A stale/changed preview or source is rejected. Source replacement invalidates
normal import keys; cook again (the editor does this automatically).

Build Game selects the `desktop` asset profile for Windows and Linux and the
`switch` profile for Switch exports. Additional named profiles can be cooked and
exported through the importer. Asset profiles configure cooking independently of
the selected compiler kit.

## Data and compatibility

- `Assets/<file>.zmeta`: version 1 JSON with a persistent UUID, registered type,
  common settings, platform overrides and optional `dependencies_explicit`.
  Keep these sidecars in version control. Preserve the sidecar when moving a source.
  Copying a sidecar to an unrelated asset produces a duplicate-ID error.
- `Library/cache/<key>.json`: atomic pointer to a validated artifact generation.
- `Library/artifacts/<key>[-generation]/`: immutable cooked outputs, content hashes,
  thumbnails/mips, `result.json`, texture/model/LOD/audio cost and diagnostic reports.
- `Library/index-<profile>.json`: atomically published complete profile index with
  source/settings snapshots and dependency lists. Export rejects stale snapshots.
- `Assets/.zassets`: generated version 1 runtime lookup manifest. Exclude it and
  `Library/` from source control. Export creates a standalone manifest whose paths
  all point inside the exported Assets tree; it contains no Library references.

A key includes the source content, transitive dependency contents and metadata,
legacy `.zimport` settings, target profile, schema/importer version, coordinator and
native-codec identities, and adapter version/source. No mtimes are used. Cycles are
handled. Missing dependencies fail the import. Artifacts are checked by content on
cache hits and rebuilt when corrupted. Sources/sidecars edited during an import
prevent publication. Forced imports publish a fresh immutable generation; they do
not rename away files still referenced by an earlier editor generation.

An OS advisory lock releases on normal exit or process death. A crash may leave an
unreferenced staging/artifact directory; deleting Library and reimporting is safe.
Old generations are retained; disk-budget/cleanup/move controls remain in 3.7.
SourceBackups are not part of this disposable cache.

Registered types include texture, model, audio, scene, prefab, material, shader,
script, animation, font, localization, atlas, skeleton, timeline, audio_event,
behavior, navigation, input, pipeline, LUT and opaque data. Legacy path references
remain supported. Scanning creates their stable identity without blindly rewriting
text strings in scenes/graphs. Future move tools can resolve their registry entries.

The C API is in `zephyra/assets.h`:

```c
z_assets_load("Assets/.zassets");
char reference[39];
if (z_asset_reference("Assets/Rock.gltf", "model", reference, sizeof reference)) {
    /* Persist reference, e.g. asset:0123456789abcdef0123456789abcdef. */
    const char *path = z_asset_resolve(reference, "model");
}
```

A type mismatch or missing ID returns NULL/false. Lookup is binary search; returned
strings remain valid until reload. File reads, archive sections, model/font format
selection and compiled-script dispatch understand the manifest. Reload is a host
operation with IO workers stopped. The editor applies it before frame submission,
after Play/Build finish, with dependent caches cleared. It never frees model caches
under a running gameplay instance. The manifest supports 16,384 entries including
sub-assets, three imported LODs, source paths up to 240 UTF-8 bytes and local paths
inside Assets. Project asset symlinks are rejected. Registry typing does not replace
format validation inside each runtime loader.

## Formats and exact supported scope

| Source | Derived result and limits |
|---|---|
| PNG/JPEG/BMP/TGA | RGBA lossless PNG, aspect-preserving area downscale, thumbnail, mip chain down to 1×1. sRGB samples are filtered in linear light with premultiplied alpha; normal vectors are renormalized. |
| HDR | Linear Radiance RGBE, resized without tone-mapping the game asset. Tone-mapped thumbnail only. Runtime IBL makes its environment/prefilter maps. |
| PSD v1 | Flattened RGB8 composite, raw/RLE through stb_image. Editable layers, blend effects, PSB, CMYK, ZIP and RGB16 workflows are not imported as editable layers; unsupported inputs fail. |
| Aseprite | Up to 256 RGBA frames, flat visible normal-blend layers, raw/zlib/linked cels. Frames, durations, sheet and native `.zanim` are generated. Integer-duration GCD expands timing into at most 256 runtime frames. Groups, palettes, tilemaps, non-normal blends and cel z-order fail explicitly. Tags/slices are not mapped. |
| OBJ/MTL | Convex polygon fan triangulation; positions, UVs and normals. Material groups and UV/hard-normal seams are kept in derivatives. The existing OBJ runtime still uses the component material; use glTF for runtime material slots. |
| glTF 2.0 / GLB | Repacked GLB, preserving mesh attributes, node transforms, PBR materials, skins and animation data. Local/base64 resources are supported. Images are cooked, including embedded images; replaced original payloads are removed from BIN. Required extensions without an adapter are rejected (e.g. Draco/KTX). Runtime capabilities remain those of the native glTF loader, including its 64-joint skin limit. |
| FBX / USD | FBX uses a native Assimp CLI. The native ASCII USDA reader supports one mesh, flat polygon attributes and sampled skeleton animation. ASCII documents outside that subset fall back to the selected native converter. Binary USD requires a compatible converter. Declare external resources explicitly. |
| WAV | Validated PCM8/16 mono/stereo; bytes retained. |
| OGG/MP3 | Existing runtime formats retained without an unnecessary lossy transcode. They use the existing runtime decoders/streaming support. |
| FLAC | dr_flac decodes mono/stereo 8–192 kHz to PCM16 WAV in chunks, with a 512 MiB decoded-output budget; original stays unchanged. Higher source bit depth is quantized to PCM16. |
| Native assets, fonts, LUTs, binary data | Registry/dependencies plus cached copies; existing engine loaders keep their formats. |

Source files are limited to 512 MiB and decoded image dimensions to 8192 per axis.
Changing the selected converter executable invalidates cached derivatives even when its path stays the same.
Aseprite sheets must also fit 8192 per axis. The mesh helper accepts at most four
million vertices/twelve million indices per static glTF primitive. LOD requires
triangles with dense vector accessors. Skin/morph/animated models are retained;
static-mesh reduction of them is explicitly rejected.

Meshoptimizer 0.22 performs attribute-aware simplification with a relative error
limit. Border locking is configurable. Duplicate-position wedges are locked to
preserve seams; all glTF vertex streams (including UV2/colors) are remapped without
changing their values, and material primitives stay separate. Each LOD is derived
from the original geometry. The runtime automatically uses imported OBJ or static
GLB LODs unless the component explicitly supplies its own LOD paths/distances.

Compression choices are `auto`, `png` (LDR) and `rgbe` (HDR). BC/ASTC/ETC GPU target
compression is not implemented here and unsupported settings are rejected. PNG
reduces disk storage, not bits per GPU texel. Downscaling reduces both GPU residency
and disk output. Cooked normal/color mips are used by the regular texture cache in
Library, loose exports and archives. Embedded glTF textures and streamed textures
still use their existing runtime GPU-mip path. Their authored base images are cooked.

Dependencies are discovered from native reference fields, graph asset nodes,
glTF local buffers/images and OBJ/MTL paths. List indirect FBX/USD dependencies
under `dependencies_explicit` in the source metadata. Arbitrary
user strings and localization display text are not rewritten as asset references.
Missing required resources/importer support are diagnostics, never fake empty assets.

## Validation and third-party code

`asset_import_pipeline` covers cache hits/corruption/cycles/invalidation, stable IDs,
invalid types, profile output sizes, originals, cancellation/locking, source previews
and backups, static OBJ/glTF reduction/LOD streams, PSD, Aseprite and exact FLAC PCM.
`asset_manifest` covers transactional parsing, archive reads and compiled-script ID
dispatch. `asset_import_gl` checks actual cooked normal-map mip pixels and automatic
static glTF LOD selection with explicit component overrides, in Library and a loose
export. Existing GL/archive tests cover the underlying runtime/VFS paths.

Optional reference importer regression for repository tests only. The shipped native importer is covered by `native_assets` with an empty PATH. The reference suite covers additional cases and does not establish native parity.

```sh
cmake -S . -B build -DZEPHYRA_BLENDER=/path/to/blender-4.2/blender
cmake --build build -j4
ctest --test-dir build --output-on-failure
```

Original fixture sources and their Blender generator are in
`tests/assets/import_scene/`. Meshoptimizer is pinned to 0.22 (MIT) and dr_flac to
0.13.3 (MIT/public-domain dual license). Original notices are preserved under
`third_party/meshoptimizer` and `third_party/dr_flac`. They are offline-tool
dependencies; exported runtime libraries do not link them.
