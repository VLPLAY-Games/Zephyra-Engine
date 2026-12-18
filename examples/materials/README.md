# Materials and pipeline examples

Open `FloatingChecker.zmat` in **Window → Material / Shader Graph** when the working directory is the engine repository.
The graph combines two exposed colors, UV checker sampling, a roughness parameter and a time-based local translation.
`Pulse.zmat` demonstrates hand-authored GLSL hooks. `FastForward.zpipeline` keeps shadows, depth prepass, batching and HDR
post enabled while disabling SSAO. When copying these files into a project, update the shader paths in the `.zmat` files
(e.g. `Assets/Materials/FloatingChecker.zshadergraph`). Paths are relative to the project root.

Graph values are vec4 / RGBA; scalar surface inputs consume `.x`, vector surface inputs consume `.xyz`.
Use **Channel** to broadcast one component or **Combine** to assemble RGBA. Parameter slots 0..15 and texture slots 0..3
are shared between graph-generated and custom shaders. The graph's parameter defaults can be overridden on a material
asset and again through a Mesh Renderer's per-renderer property block. Renderer Color multiplies the asset's base color;
a graph's **Base Color** node reads that initial result. An explicitly connected Base Color output replaces it.

The engine defines `ZM_VERTEX_STAGE` / `ZM_FRAGMENT_STAGE` for stage-specific code (guard fragment derivatives with `#ifdef ZM_FRAGMENT_STAGE`).
The engine supplies the GLSL 330 declarations; hook files omit `#version` and define both functions:

```glsl
void zMaterialVertex(inout vec3 position, inout vec3 normal, vec2 uv) { /* local space */ }
void zMaterialSurface(ZMInput i, inout ZMSurface m) { /* linear surface values */ }
```

`ZMInput` contains `position` (world), `localPosition`, `normal` (world), `view` (world direction to camera), `uv`, and
`tangentToWorld` (mat3). `ZMSurface` contains `color` (vec4), `emission` (vec3), `metallic`, `roughness`, `normal` (world vec3),
and `alphaClip`. An `alphaClip` below zero disables clipping; otherwise fragments with `color.a < alphaClip` are discarded.
The same vertex hook and surface alpha evaluation run in depth and shadow passes. View-dependent alpha can still produce
pass-dependent results if it uses face orientation; keep clipping based on UV / stable parameters.

Uniforms are `uZMTime`, `uZMParameters[16]` (vec4) and `uZMTexture0`..`uZMTexture3` (sampler2D, units 12..15).
The material also owns optional albedo and tangent-space normal textures. Graph texture nodes can decode sRGB; GLSL
texture samples are raw and should be decoded with `zmSRGB` when representing color. Material shading/lighting stays in
linear HDR; the pipeline owns tone mapping and gamma. **Unlit** bypasses PBR lighting while retaining hooks and emission.
These are material shaders integrated with the engine's forward lighting, not arbitrary replacement fullscreen programs.

Update normals in a custom vertex hook when deformation changes the surface orientation. Set **Bounds Padding** for
displacement so directional shadow fitting includes it. CPU picking and CPU lightmap baking do not execute GLSL deformation.
CPU baking rejects custom-shader receivers and skips custom/cutout occluders with a diagnostic; use an opaque built-in PBR material or bake a matching static proxy.

The engine recompiles on source-content changes, including same-size edits within one second. A failed parse or GLSL link
keeps the previous complete color/depth program pair; diagnostics are shown in the material editor and Inspector. Saving
a graph/material is transactional per file. The editor previews unsaved graph/GLSL edits through a debounced `.cache/` asset.

GPU instancing automatically groups opaque/cutout objects with the same mesh and compatible material/textures/properties.
Per-instance transforms and color tints are streamed; differing parameter overrides split groups. Skinned draws and sorted
transparent draws remain individual. **Static Batching** is an explicit per-renderer opt-in: compatible different meshes are
merged in world space with normals, tangents and UV2 preserved. Changing a transform/mesh rebuilds the cached geometry.
Materials using local-position expressions or custom vertex code keep individual/instanced geometry instead of merging.
The policy can disable either optimization. Static merge cache holds 16 groups; the shader/material caches hold 64/128 assets.
Geometry draw/instance/batch counters count all depth, opaque and shadow submissions, not only visible entities.

`ZRenderPipelineSettings` can live on a scene or in a `.zpipeline` asset. A per-view `ZRenderPipeline` overrides that policy
and can register up to eight callbacks at **After Depth**, **Before Opaque**, **After Opaque**, **After Transparent**,
**Before Post**, and **After Post**. Declare all `Z_RENDER_*` reads/writes. The render graph rejects reads of uninitialized
scratch data before executing any pass. SSAO requires depth prepass and is automatically omitted when it is disabled.
Tone mapping offers ACES, Reinhard and linear curves; gamma conversion still follows the selected curve.

```c
ZRenderPipeline pipeline;
z_render_pipeline_init(&pipeline);
pipeline.settings.instancing = true;
ZRenderPipelinePass pass = {"My Post", Z_RENDER_BEFORE_POST,
                            Z_RENDER_HDR | Z_RENDER_DEPTH, Z_RENDER_SCRATCH,
                            my_post_callback, my_data};
z_render_pipeline_add(&pipeline, &pass);
view.pipeline = &pipeline;
z_render3d_scene(&scene, &view, width, height);
```

A callback receives framebuffer/texture handles, view/scene, dimensions and caller viewport. Render a sampled HDR effect
into `scratch_fbo`, then use a second declared pass to copy/composite back to HDR. Never sample a texture while rendering
into that same texture. **After Post** operates on the caller's output; earlier callbacks start with HDR bound. Extension
passes own their GL objects and must establish their draw state (program, textures, depth/blend). The engine restores shared
invariants and binds its own state for subsequent built-in passes. These callbacks are runtime code, not serialized function pointers.
