# Sprite atlases, 9-slice, skeletal meshes and effects

Open `Demo.zscene` after copying this directory into `<project>/examples/sprite2d`.
The editor uses the project as its working directory. All asset paths in these text formats,
including texture paths, are relative to that directory, not to the descriptor file.
The scene demonstrates two sliced panels, an atlas badge, four shader effects, and two posed
robots sharing a weighted rig but using different clips/skins. Press Play to animate them.

`Sprite Renderer` exposes atlas/region selection, pixel borders, rig/clip/skin, a pose scrubber,
speed/pause and GLSL parameters/time. The Reload button clears cached atlas/rig assets and
reloads the selected effect. Changes to `.zatlas`, `.zskel2d`, `.spriteglsl` under `Assets/`
are also picked up by the asset watcher. Assets in `examples/` use the manual reload button.
Scene save/load, prefabs, copying components and undo/redo retain these settings.

## Atlas packing

Run from the engine root (build the standard CMake targets first):

```sh
./build/sprite_atlas_pack examples/sprite2d/Demo.zatlas examples/sprite2d/Demo.png 256 2 \
  panel=examples/sprite2d/Panel.tga,examples/sprite2d/PanelNormal.tga \
  badge=examples/sprite2d/Badge.tga,examples/sprite2d/BadgeNormal.tga
./build/sprite2d_example examples/sprite2d/Demo.zscene
```

Arguments are descriptor path, PNG page path, page size, padding and `name=color[,normal]` inputs.
Quote entire arguments containing spaces. Input paths cannot contain comma; names/paths cannot
contain quotes or line breaks. Normal images must be supplied for every entry or none; dimensions
must match the color image. The packer sorts by height/width/name and uses a deterministic shelf
layout, rejecting duplicates, full pages, mismatched normals and invalid inputs before writing.
Padding (1–32 pixels) extrudes edge texels on both pages. The normal output is `<page>.normal.png`.
Temporary outputs are written first; the descriptor is published last. This is not an atomic
transaction across all three files if a filesystem replacement fails midway.

A descriptor looks like:

```
zatlas 1 256 256
texture "examples/sprite2d/Demo.png"
normal "examples/sprite2d/Demo.png.normal.png"
region "panel" 2 2 64 64
region "badge" 70 2 48 48
```

Regions are unrotated, untrimmed rectangles in top-left pixel coordinates. Stable names survive
repacking. A sprite's explicit Size takes precedence; otherwise its region dimensions / Pixels
Per Unit determine its size. A page is one texture, so adjacent ordinary sprites using different
regions of the same page batch together, without changing their layer/hierarchy order.
Point filtering is the default. Linear filtering works with the extruded padding; arbitrary mip
chains need appropriately sized padding and are not made atlas-safe by this packer. No automatic
multi-page splitting or texture compression. Runtime supports 1024 named regions per atlas;
packer pages are 16–4096 pixels, runtime descriptors allow up to 16384.

Existing grid `.zanim` clips still work. To animate named regions, add an atlas and a list of names:

```
ZANIM 1
atlas "Assets/Characters.zatlas"
region "idle_0"
region "idle_1"
fps 8
loop 1
frames 0 1 0
```

`frames` optionally indexes this region list; without it all listed names play in order. Animator
controllers continue to select these clips normally. In the Animation Clip panel enter an atlas
path, choose **Use all named regions**, then click region names to build the sequence. Atlas clips
override the Sprite Renderer atlas; explicit sprite Normal Map overrides an animated atlas normal page.

## 9-slice

Set L/R/T/B borders in **source pixels**, and set the sprite's Size in world units. Borders are
converted with Pixels Per Unit. Source borders exceeding the source rectangle are fitted
proportionally; destination borders are compressed proportionally when the sprite is smaller
than its frame. Degenerate patches are omitted. Zero borders retain the ordinary quad path.
Flips reflect the entire panel, including asymmetric border placement. Rotation, hierarchy
transforms, sorting, tint, normal maps and effects use the existing renderer. Nine patches of one
panel normally remain one draw. Regions stretch; there is no center/edge tiling mode.

CPU geometry generation is available through `z_sprite_nine_slice`, drawing through
`z_draw_nine_slice` in `sprite2d.h`. There is no automatic UI-widget conversion; UI code may call
this drawing API for its own panels.

## Skeletal 2D meshes

`.zskel2d` is a native Zephyra format, not a Spine JSON/binary importer. `Robot.zskel2d` is a complete
example. It contains a parent-before-child bone hierarchy, indexed weighted meshes grouped into
ordered slots, optional replacement skins, clips and local TRS keys:

```
zskel2d 1
texture "Assets/Character.png"
normal "Assets/CharacterNormal.png"
bone "root" -1 0 0 0 1 1
bone "arm" 0 0 1 0 1 1
mesh "body" "-" 0 1 1 1 1
v -1 0 0 1 0 1 0 0 0 0 0 0
v 1 0 1 1 0 1 0 0 0 0 0 0
v 0 2 .5 0 0 .5 1 .5 0 0 0 0
tri 0 1 2
clip "wave" 2 1
key 0 1 0 0 1 -20 1 1
key 0 1 1 0 1 20 1 1
key 0 1 2 0 1 -20 1 1
```

- `bone`: quoted name, parent (-1=root), local X/Y, rotation degrees, scale X/Y.
- `mesh`: quoted name, quoted skin (`-` = default), slot (0–63), RGBA. A named skin replaces the
  default mesh in the same slot, with defaults retained for slots without a replacement.
- `v`: bind-pose rig-space X/Y, top-origin page UV, four `(bone_index, weight)` pairs. Nonnegative
  weights are normalized during loading; zero-weight influences still need valid bone indices.
- `tri`: three indices local to the current mesh; vertices must precede its triangles.
- `clip`: quoted name, duration seconds, loop (0/1).
- `key`: clip index, bone index, time seconds, absolute local X/Y, rotation degrees, scale X/Y.
  Bones and clips must be declared before references. Keys may be unordered; duplicate track times
  are rejected. Tracks interpolate linearly with shortest-arc rotation, including loop boundaries;
  absent tracks use bind pose. Nonlooping clips clamp at their ends.

Runtime limits per asset: 128 bones, 64 meshes, 4096 total vertices, 16384 total indices, 32 clips,
4096 keys. Loaders are transactional and validate references, finite transforms, dimensions,
weights and topology before replacing the output. Atlas/rig cache holds up to 128 entries total,
including failed lookups; clear it with `z_sprite2d_cache_clear` when switching asset sets.

Rig vertices are already in world units at entity scale 1; Sprite Size/PPU and atlas/9-slice are
ignored for a valid rig. A rig uses one color page and optional matching normal page (its UVs can
reference a prepacked page). Skinning evaluates on the CPU and submits triangles through the
ordered 2D batch, not one GL draw per triangle. Animated bounds feed culling and selection;
picking tests the posed triangles. Sprite flips mirror the entire rig.

Use `z_sprite2d_play(&sprite.advanced,"wave",.2f)` for a crossfade. Playback runs via the existing
`z_animators_update` in the runtime for active sprite entities, without requiring a grid Animator
component. `speed == 0` means default 1x; pause uses the explicit flag. Negative speed reverses
playback. Effects and rig clocks pause together. The inspector allows static pose scrubbing in
Edit mode; ongoing playback starts in Play mode. Mid-fade state is transient and not serialized.
C callers can also evaluate `z_skeleton2d_pose`, `z_skeleton2d_skin`, bounds and hit tests without GL.

The editor does not yet author bone hierarchies, mesh weights or timelines visually. There are no
IK/physics constraints, clipping attachments, per-vertex deform timelines, animation events, animated
slot/draw-order tracks, GPU skinning or direct Spine compatibility in this implementation.

## Sprite shader effects

Assign a `.spriteglsl` fragment hook (no `#version` or `main`):

```glsl
vec4 z_sprite_effect(vec4 color, vec2 uv, vec2 localUV, float time, vec4 params) {
    color.rgb = mix(color.rgb, vec3(1.0), clamp(params.x, 0.0, 1.0));
    return color;
}
```

`color` is the sampled, tinted texel. `uv` addresses the page; `localUV` maps the active source
region to 0..1 (top-left origin). For 9-slice it follows source UV, not uniform destination-space
coordinates. `time` and four float parameters are per sprite. `z_sprite_sample(uv)` samples tinted
texels, clamps filtering to the active region and returns zero outside it, preventing neighbor
leakage in atlas effects. Rig effects use the full page as their region, so per-attachment atlas
outlines need explicit bounds in the custom shader. Direct `texture(uTex,uv)` bypasses the safe helper.
Fragment effects do not enlarge geometry: the outline example is an inward outline.

`Effects.spriteglsl` provides flash, dissolve, grayscale and animated scanlines, controlled by
parameters X/Y/Z/W; `Outline.spriteglsl` adds an inward outline. State changes flush batches;
adjacent sprites sharing page, effect parameters/time and region batch together. Color and normal
passes share effect alpha; normal RGB is preserved. Normal textures must match color page layout
and dimensions. Existing 2D normal orientation behavior is retained: normals are not rotated or
skinned into a deformed tangent frame.

`z_sprite_effect_reload(path)` compiles/links transactionally, retaining the last working program
on failure. Initial failure renders the ordinary sprite and logs the GLSL diagnostic. The effect
cache holds 64 paths, uses GL context ownership like the renderer and is freed on renderer shutdown.
`z_draw_set_sprite_effect(NULL,...)` restores default rendering for custom draw callers. Renderer
begin also resets effect state; scene rendering restores it before tilemaps/particles and on exit.

## Verification

```
ctest --test-dir build -R 'sprite2d|sprite_atlas_pack' --output-on-failure
```

CPU tests cover packing determinism/rejection, extruded borders, malformed transactional loads,
9-slice compression, bind/inverse-bind skinning, normalized weights, loop seams, shortest-arc
rotation, crossfades, triangle picking, atlas animation and scene round trips. The GL test checks
actual pixel output, nine-patch and page batching, UV orientation, weighted deformation, skin
replacement, normal coverage, region-safe sampling and last-good shader reload. GL tests return
77 (skip) without an accessible window/OpenGL context. The demo artwork is procedural test artwork.
