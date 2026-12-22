# Level tools — 3.4

**Window → Level Tools** operates in Edit mode. Scene changes use shared Ctrl+Z/Ctrl+Y history. Authoring data stays in the project; games use ordinary OBJ, heightfields and Mesh Renderers without a separate editor runtime.

## Modeling

**Model → Create editable cube** creates a polygonal starting mesh. **Convert selected mesh** converts a rigid OBJ/primitive into editable triangles, welding coincident positions. Select Vertex / Edge / Face and enable **Pick elements in viewport**. Markers select vertices, edge midpoints and face centers. Vertices drag in the camera plane; Grid Snap uses local coordinates. Exact coordinates are editable in the panel.

Operations include face extrusion/inset, edge split and merge B into A. They validate indices, degeneracy, planarity and polygon convexity before applying. Vertex movement triangulates affected faces when necessary. Normals are hard; UVs are generated per face and UV per unit is saved in the source. The shared mesh API calculates tangents.

Source format is `ZBRUSH 1` (`.zbrush`); runtime uses OBJ with normals/UV. Edits create a new source/mesh pair in `Assets/Level`. Existing LOD/impostor/lightmap data is cleared because it no longer matches the geometry; prepare new LODs through Asset Import. **Rebuild box collider** updates only the changed object's local bounds/offset. Collision is a box proxy, not exact mesh collision.

Limits: convex planar polygons with up to 64 corners and up to 65536 vertices/faces. No boolean/CSG, bevel, arbitrary concave n-gons, UV unwrap or original UV-seam preservation during Convert. Validation does not guarantee absence of intersections between separate faces. Edges/faces support operation selection; direct dragging is implemented for vertices.

## Splines

**Spline → Create spline ribbon** creates an open Catmull–Rom curve. Select point markers in Viewport and drag or edit coordinates. Insert/delete/close, ribbon width, subdivisions and UV per unit are available and saved with points.

`ZSPLINE 1` (`.zspline`) holds up to 256 points and parameters; rendering uses OBJ. `z_spline_sample` returns position/tangent; `z_spline_resample` produces approximately evenly spaced points using a table of up to 32768 segments. Ribbons use world-up with a fallback side axis on vertical segments. Transport frames, banking, arbitrary-profile extrusion and exact arc-length parameterization remain future work.

## Terrain

Select Terrain, open the Terrain section and choose **Activate terrain brush** or press T. LMB paints; Shift lowers in Raise/Lower mode. Smooth, Flatten with local target height and Paint layer are available. Radius uses terrain-local units; the viewport circle follows its transform. The brush accounts for unequal X/Z dimensions and actual loaded heightmap resolution.

The first frame of a height stroke creates an independent `.zheight`; subsequent frames modify that version. Release or Save writes it. Undo restores the old heightmap; Redo restores the new one. Procedural terrain is frozen only for the edited instance. Editing a shared map creates a new version without overwriting its source.

Four layers have texture and tiling. RGBA weights are normalized during painting/loading. Default colors are Sand, Grass, Rock and Snow; an assigned texture replaces its color. Empty weights preserve procedural height/slope colors. Each stroke creates a PNG version. The editor weight map is 256×256; existing maps are resampled on the first stroke. Runtime bakes layer albedo into the existing 512×512 terrain texture, then multiplies the detail texture.

Limits: albedo layers only, without per-layer normal/roughness/displacement. The selected terrain's whole render mesh/texture is rebuilt, rather than GPU patches. Physics reads current heights directly. Rebuild cost matters for large heightfields. Terrain tile streaming and GPU splat materials are outside this implementation.

## Scatter / foliage

Scatter accepts a rigid OBJ/primitive, or **Use selected mesh as template** to copy material and existing LOD/culling/streaming settings. Set seed, attempts, XZ extent/center, density, minimum spacing, height/slope/scale ranges and an optional image's red-channel mask. Objects stand upright with their mesh-bound base on the surface. Authoring queries use exact rigid-mesh and terrain triangles, excluding skinned/glTF surfaces.

**Generate / Replace scatter** creates ordinary child Mesh Renderers. Replacement occurs only after successful generation. The UI allows up to 4096 attempts/objects per operation. Compatible objects use existing renderer GPU instancing; disabled instancing and other renderer restrictions still apply. Instances receive no physics colliders.

To scatter along a curve, select a spline and **Along selected spline**, spacing and corridor width. Points project downward; density/mask/slope/height filters still apply. Identical inputs reproduce results. Scenes store concrete transforms, so runtime does not depend on the generator.

Groups store `.zscatter` (`ZSCATTER 1`) recipes with seed/settings/mesh/mask. After reopening, choose **Use selected scatter group** to restore the recipe; material comes from the first remaining child. Select a spline afterward to regenerate along it. The recipe has no persistent spline binding and does not regenerate automatically after surface/curve edits.

**Erase inside sphere** removes selected-group instances whose world origins lie inside the panel-defined sphere. Undo/Redo restores groups and removals. This is not a continuous foliage brush; cross-group Poisson sampling, automatic terrain-mask baking and persistent compact instance buffers are not implemented.

## Regional navigation

**Navigation → Full polygon bake** creates a Recast mesh and CPU geometry snapshot. **Rebuild changed regions** compares persistent IDs, geometry references and world transforms, combining removed/added/changed bounds. Only intersecting tiles and borders are rasterized; others are copied without Recast baking. Terrain changes conservatively dirty its entire bounds. Full-scene CPU geometry gathering is still required.

Each result is an independent `.znav`; old navmesh/query/crowd objects remain valid. The UI updates AI navigation when empty or referencing this window's previous result. Save/Undo change scene references without replacing running gameplay crowds.

The first full bake fixes grid origin and vertical bounds. Geometry outside them requires Full bake. Regional API applies only to in-memory scene bakes: loaded files, custom area IDs and off-mesh links require a full rebuild. It does not discover changes outside supplied dirty bounds. Settings change through Full bake; the UI baseline lasts only for the current session. External mesh/heightmap modifications without a path change also require Full bake.

## Data, Undo and compatibility

`levelsource` is a separate authoring component (bit 23, outside prefab override bits 20–22), supporting copying, serialization and prefab overrides. `terrainweights` and four `terrainlayer` records are optional additions to the existing scene format. Old scenes retain their behavior. Content Browser indexes sources, tracks references and updates move/rename paths. OBJ/image import/cache/export remain shared.

Generated revisions use unique names. **Undo does not delete files**, because Redo, prefabs or other saved scenes may need them. Retain revisions while their history is needed; external file edits/deletions are not reverted. Automatic revision GC and disk budgets are not implemented. Publication failures leave scene references unchanged and remove partial source/mesh pairs. Long drags can leave intermediate versions.

Public C API: [level_tools.h](../engine/include/zephyra/level_tools.h), terrain brushes in [terrain.h](../engine/include/zephyra/terrain.h), regional navigation in [nav_poly.h](../engine/include/zephyra/nav_poly.h). Free returned `ZMesh*` with `z_mesh_free` and `ZBrushMesh*` with `z_brush_free`; callers own spline/scatter structs. CPU authoring and nav baking are synchronous editor commands, not frame-time streaming guarantees.

The demo's standalone Release export was also built, rendered in a real OpenGL window and closed normally.

## Validation and example

The [project generator](../examples/level_tools/README.md) creates sculpted/layered terrain, an editable tower, spline ribbon and deterministic trees. `level_tools` checks operations, invalid inputs, round trips, independent height versions, weight normalization, seed/mask/spacing/slope and regional nav baking. `level_tools_gl` checks actual terrain-layer pixels, old-map restoration and group GPU instancing. `content_browser` tests source/weight/layer-reference relocation.

`ZEPHYRA_AUTOTEST=leveltools` runs actual editor mesh, spline, sculpt, paint, scatter and erase commands with Undo/Redo, then saves the scene. It validates editor commands/references beyond isolated algorithm tests.
