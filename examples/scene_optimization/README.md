# Scene optimization

Open **Mesh Renderer → Scene Optimization** in the Inspector. Settings are part of
`ZMeshRenderer.optimization`, so scene saves, prefabs and component copies retain
them. Existing scenes get frustum culling automatically; the other features are
opt-in. **Profiler → Last 3D View** shows actual draw, cull, LOD and streaming counts.

## Visibility

Camera and shadow-light frusta test transformed mesh AABBs against six planes.
Off-camera geometry remains eligible to cast a visible shadow. `max_distance`
applies to camera rendering, not shadow casting. Disable frustum culling per
renderer when an application supplies geometry outside its declared bounds.

Skinned meshes bypass AABB culling because their bind-pose box is not a safe bound
for animation. Vertex-deformed materials bypass culling unless their material
specifies a positive **world-space** `bounds_padding` that contains the deformation.
Terrain also participates in camera and light-frustum culling.

`occlusion` enables same-frame OpenGL `ANY_SAMPLES_PASSED` queries on enlarged
world-space boxes after the depth prepass. Only completed, zero-sample queries
skip opaque **shading**. This path still submits geometry to the depth prepass;
it does not eliminate that geometry cost. Queries are never waited on by the
renderer and results are never reused across frames, cameras or scene edits.
Transparent, skinned, unsafe-deformed and near-plane-intersecting geometry stays
visible. Up to 4096 proxies are queried per view; other objects render normally.
Disabling the depth prepass, wireframe display, or an extension that writes depth
between the prepass and opaque stage disables occlusion queries. MSAA is supported.

## LOD and impostors

Three optional rigid OBJ / primitive meshes have independent world-distance
thresholds. The highest crossed threshold wins. An unavailable LOD falls back to
the base mesh. Thresholds are hard switches, without cross-fade or automatic
mesh simplification. Bounds and GPU batches use the selected geometry. Alternate
geometry clears the base lightmap because its UV2/layout may differ.

An optional pre-rendered RGBA impostor image takes over at `impostor_distance`.
It becomes an upright, camera-facing quad with alpha cutoff 0.5, unlit baked
colour and no shadow casting. Width/height are in local metres; zero derives the
size from the base world bounds. Provide an image including its final colour;
the base material/tint is not applied twice. This is a single-view billboard,
not an angle atlas or a parallax impostor baker. LOD/impostor substitution and
vegetation expansion currently apply to rigid OBJ/primitives, not glTF models.

## Grass and trees

`vegetation_count > 0` replaces one rigid mesh renderer with a deterministic
patch. A seed controls local XZ positions, random yaw and uniform scale. The
entity transform places/scales the patch. Every instance gets its own bounds,
distance/LOD selection and stable temporal identity. Compatible visible instances
use the existing GPU instancing path in opaque, depth and shadow submissions.
Enable **SRP → GPU Instancing**; alpha-masked materials batch, blended materials
retain individual depth-sorted draws. Static merging is disabled for patches.
Instance matrices are generated and culled on the CPU, then uploaded to an
instance VBO; this is GL 3.3 instancing, not compute/indirect GPU culling.

Additional expansion uses a 65536-item view budget. Base renderers are retained
when the budget is exhausted. Partition large worlds into patches. Patch bounds support editor
framing, and ray picking returns the owning patch after testing its instances.
Instances do not create separate entities or physics bodies. Wind can use the
custom material vertex hook, including correct previous-time motion vectors.

## Texture streaming

`stream_textures` opts the renderer's external albedo, normal and shared-material
texture paths into a separate asynchronous residency cache. Embedded/eager glTF
textures, terrain atlases, lightmaps and IBL retain their existing loaders.

One worker reads, decodes and downsamples images. The render thread uploads at
most one completed image per view invocation, with a full mip chain. Projected
mesh diameter requests 128–2048 pixels on the longest side; the largest demand
within a view wins. Two-level downgrade hysteresis limits resolution oscillation.
A not-yet-resident texture uses the renderer's neutral fallback. Failed files are
remembered until the cache is cleared or their idle metadata slot is recycled.

The default GPU residency budget is 256 MiB. LRU eviction happens only at a view
boundary, so texture handles collected for a view remain valid throughout its
passes. All mip levels count towards the budget. Lowering the budget takes effect
at the next boundary. A source file and decoded source dimensions are limited to
256 MiB and 8192² respectively; a single CPU decode/result is in flight. There
are 256 metadata slots. Recently unused empty slots can be recycled. Under
pressure, texture resolution/fallback availability may change as views compete.

This implementation streams whole resolution variants, re-decoding source files
when their requested size changes. It is not sparse virtual texturing or a
precompressed, independently addressable on-disk mip format. Alpha/normal maps
use ordinary box downsampling; there is no alpha-coverage preservation pass.

```c
z_texture_stream_budget(256u * 1024u * 1024u); // render thread, process-wide
// z_render3d_scene calls begin/request internally.
ZTextureStreamStats stats = z_texture_stream_stats();
z_texture_stream_clear(); // join worker + release residency; retry edited files
```

The Inspector exposes a runtime budget and reload button. Runtime budget is
process-wide and is not a per-scene saved policy. Call the API during application
initialization for a persistent application policy. Shutdown joins the worker
before destroying its GL textures.

## Included forest

`Forest.zscene` contains 1000 trees and 6000 grass instances, deterministic
placement, wind, tree LOD/impostors, distance culling and streamed textures.
The meshes/images are deliberately small procedural demonstration assets.

From the repository root, regenerate the scene/material with:

```sh
cmake --build build --target scene_opt_example
./build/scene_opt_example examples/scene_optimization/Forest.zscene
```

Copy this directory to `<project>/examples/scene_optimization` and open
`Forest.zscene` in that project. Paths in the scene and material are relative to
the project root. `ZEPHYRA_AUTOTEST=optimization` runs the same forest in the
editor and exits after 90 frames; its project must contain the example directory.

## Verification

`scene_opt_test` checks perspective/orthographic/near-plane frusta, transformed
bounds, LOD thresholds, deterministic placement, patch picking and scene roundtrip.
`scene_opt_gl_test` checks actual occlusion, immediate disocclusion, MSAA, LOD,
RGBA impostor cutout, instanced vegetation with TAA, asynchronous resolution
changes, failed-file handling and real LRU eviction under a 32 MiB GPU budget.
Only the test uses `glFinish` to make query completion deterministic; production
rendering never blocks for an occlusion result.
