# Animation tools and Actor classes (3.5–3.8)

Open **Window → Animation Tools / Actor Classes**. The window is initially closed, opens at 620×720 and supports docking. Double-click `.zanim3d`, `.zskel2d` and `.zactor` in Content Browser to open their editors. Document, bone, animation-channel, weight and scene-property changes participate in bounded editor history. Save/Export writes an external file; Undo restores the in-memory document. Save/Export again to update a previously written file.

## Timeline and cameras

Existing `.ztimeline` track numbers and keys remain valid. Added tracks are Position 3D / Rotation 3D / Scale 3D (XYZ, Euler rotation in degrees), Camera FOV, Light Intensity, Animator Parameter, Event and Camera Blend. Keys retain four numeric channels and text. Animator Parameter uses the first key's text as the parameter name; do not change the name between keys on one track.

In Curve editor, select a channel/key and drag its time/value. Curves use the same `z_timeline_sample` as runtime: Linear, Step and Smooth (smoothstep). Scrubbing emits neither audio nor events; Reset restores the pre-preview scene. Custom Bezier tangents are outside the runtime format. Existing audio and animation tracks remain available. Event calls a graph function with the matching name on the target entity; Event Value returns its numeric key value, with the same C-codegen contract. Native hosts can use `ZTimelineEventHook`; timeline runtime temporarily installs its hook during update.

For Camera Blend, the track target is the output camera, key text names a source camera and v0 sets incoming blend duration. The first key establishes the initial camera; the next blends from the previous camera starting at its key time. Sources must be separate cameras; the output must not also be a source. `z_camera_blend` interpolates world position/Euler rotation and lens parameters, accounting for the output parent. Perspective switches halfway through the blend.

The perspective-camera Inspector provides Follow, XY/Z offsets, Follow Speed, Look At, Look damping and Collision clearance. Collision raycasts against Collider 3D from target to desired position, then offsets along the ray; it is not a sphere sweep. Look At is intended for cameras without a rotated parent. The 2D camera rig retains its existing behavior.

## Animator 3D, retargeting and skeletons

Animator 3D edits the actual `ZAnim3DAsset`: parameters/defaults/triggers, clip/Blend1D/Blend2D nodes and child coordinates, states, transitions/conditions, exit time/duration/interruption, events, additive/override layers, bone masks, two-bone/FABRIK chains and angular limits. Diagrams show states/transitions and blend-tree links; numeric fields below edit node references. Runtime validation blocks saving invalid references, cycles, parameters or limits. Assign saved controller attaches the file to the selected Mesh Renderer; Play uses the ordinary runtime. Skeleton time preview evaluates clip/retarget poses rather than a separate state-machine executor; inspect controller state through Play and Inspector.

Skeleton 3D loads an independent CPU copy of `.gltf`/`.glb`, or creates an original three-bone skinned cube. Select bones in the list/preview, add children, edit bind TRS, recalculate inverse bind, create clips and record the selected bone's TRS keys at cursor time. Recording at an existing timestamp replaces the key. Existing STEP/LINEAR/CUBICSPLINE channels survive; newly inserted cubic keys have zero tangents. The UI normalizes quaternion keys.

Preview displays bones and skinned vertices with orthographic orbit yaw/pitch and zoom. Vertex color shows the selected bone's weight. Paint selected bone normalizes four influences; Shift reduces weight. Paint affects all vertices within the screen brush, including hidden vertices (X-ray). New influences replace the smallest. There is no dedicated GPU paint compute pass or surface visibility buffer.

Retargeting loads a source model, matches names, allows source/target pair and root-scale corrections, and saves `.zretarget`. Preview mapped source animation uses `z_retarget3d_pose`: the existing explicit runtime mapping, rather than an automatic humanoid solver.

Export glTF preserves nodes/TRS/skins/inverse bind/four weights, geometry, normals/UV, animation channels, material factors, double-sided and emissive factors, and source base-color/normal images. Buffer and images are embedded in one `.gltf`. Assets then follow ordinary Library import/cook and standalone packaging. This exports the supported engine glTF model: morph targets, extra PBR texture slots, custom attributes and external cameras/lights/extensions are not preserved. Work on a source copy. Runtime limits are 256 nodes and 64 joints per skin; added bones join the first skin while capacity remains.

Skeleton 2D loads `.zskel2d` or creates a quad rig; edits bones/bind pose, adds child bones/clips and selected-bone keys, paints normalized weights, previews CPU skinning and preserves meshes/skins/slots/UV/indices/keys. A new quad's texture must reference a real project asset. This does not import the commercial Spine format or replace a topology/UV editor.

## Actor classes and graph inheritance

`.zactor` is a distinct class asset using stable scene/prefab encoding. An Actor has a root Transform and child component entities: Static/Skeletal Mesh, colliders, audio, lights and scripts. Double-click opens a separate Actor Editor with its own component tree, preview viewport and graph. Drag the asset onto Scene to place it. Content Browser's Actor Class context action creates an empty class.

Parent Actor class specifies one parent. Shared prefab refresh matches components by source IDs, incorporates base changes and preserves component-group overrides. Apply preserves the existing parent. Cyclic/deep parent chains are rejected. Inherited components cannot be deleted in Inspector, destroyed as individual children or reparented in Hierarchy: edit the base or explicitly Unpack the instance. Values can be overridden/reverted and an entire Actor instance can be deleted. This editor rule does not prevent gameplay APIs from destroying entities.

Actor classes, prefab variants and instances have distinct roles but share composition/refresh/overrides. Overrides remain component-group granular, as in 3.3; property-level structural patches are not implemented. To inherit script behavior, assign a child `.zgraph` with Parent graph. Actor inheritance does not automatically create a new script graph: a class may inherit the unchanged script.

`parent "Assets/.../Base.zgraph"` is optional. Inherited variables/functions appear read-only. Override default creates a same-name local variable; variables merge by name and local pins are remapped. A local event replaces its parent event; key events are distinguished by key code. Same-name local functions override parent functions. Call Parent accepts `on_start`, `on_update`, `on_key_pressed_<numeric key code>` or a function name. The parent must provide an overridable body, executed before continuation. Internal names containing `@` are reserved. Chains allow 16 levels, with resolved limits of 512 nodes and 16 named typed variables. Cycles, overflow and unresolved Call Parent block execution/export with diagnostics. Graphs without parents retain node IDs. Play and C generation share the resolver.

Exposed properties, including typed overrides, are named Script-instance values serialized separately in scene/class data. Runtime applies class defaults, then instance values, then OnStart; OnStart may intentionally change them. Content Browser class/parent-file renames update references and preserve asset IDs. Manually renaming a variable requires updating its exposed name.

## Nodes and runtime settings

To Integer represents exact integers within float range ±2²⁴; additional math includes Floor/Ceil/Atan2/Modulo. Four legacy numeric arrays of 32 values per instance support checked Get/Set/Clear. Array index pins require Integer; connect Float through To Integer. Existing Float/Bool links remain valid. Named text variables have 64-byte storage rather than exposing arbitrary C pointers through pins.

Read Project Text / Read User Text / Write User Text use a path and text-variable name. Project storage is read-only; user storage is writable. Relative paths reject `..`, absolute paths and escapes through existing symlinks. Low-level reads/writes are limited to 1 MiB; graph text values hold 63 UTF-8 bytes. This filesystem API does not read every `.zpak` member or sandbox untrusted native code. Editor Play uses project `Saves`; the player uses the game's user directory.

Set/Get Render Setting shares one validated API. Keys: `aa` (0 none, 1 FXAA, 2 TAA, 3 MSAA), `msaa_samples` (2/4/8), `shadows`, `ssao`, `dof`, `fog`, `ssr`, `motion_blur`, `bloom`, `exposure`, `focus_distance`, `focus_range`, `aperture`, `fog_density`, `taa_weight`, `lut_strength`. Set Color LUT validates `.cube` before replacement. Invalid values retain the previous policy. Renderer MSAA is capped by device support. Targets change at the next render frame, outside pass traversal. Setting a new policy replaces an external pipeline asset with scene-owned settings.

Save/Load User Graphics stores `.zpipeline` relative to user storage; Save also flushes the ordinary Save store. Set Resolution validates 320..7680 × 200..4320, requests the host change and remembers dimensions for the next launch after flush. The player changes client-window size; Editor Play changes Game render-target resolution. The window manager may constrain actual dimensions. Input/animation/audio/navigation/physics/UI nodes continue using stage 2 APIs; this does not claim stage 4 platform ports.

## Validation and example

The [self-contained example](../examples/animation_authoring/README.md) generates a rig, two keyed clips, blend tree, parent/child graphs and Actor classes with an instance property. `authoring` checks CPU round trips, sampling, key replacement, retained images/materials, weights, timeline events, inheritance/cycles, exposed properties, render policy and file boundaries. `authoring_gl` renders exported glTF and changes AA/target size through real OpenGL 3.3. Content Browser tests move Actor/parent-graph references. `ZEPHYRA_AUTOTEST=authoring` checks shared bind-pose/exposed-property Undo/Redo and asset/scene saving. Final suite results are recorded in ROADMAP.

## Actor workspace and typed variables (3.7–3.8)

Double-click `.zactor` to open **Actor Editor**, without adding a level instance. Each tab has an independent scene/component tree, selection, orbit preview and visual graph. Add Static/Skeletal Mesh, collider, light, audio, camera and Transform children; edit XYZ TRS, mesh assets and primary component fields. Components/Preview and Graph have separate Undo/Redo. Changes remain in the document until saved; closing a dirty Actor/editor prompts about unsaved data. Advanced fields remain accessible through the ordinary Inspector after placement; the workspace does not replace all specialized asset editors.

**Save Class + Graph** writes both files. Save a base before **Create Child Class**. For an inherited graph, choose **Create child graph (inherit parent)** to create a separate child graph without editing the parent. Parent events/functions, Call Parent and typed defaults share the interpreter/C-codegen resolver. An inherited variable's type cannot change; its default can. Remove inherited components in the parent; unsupported structural changes retain prefab-variant restrictions.

Drag `.zactor` from Content Browser onto 2D/3D Scene, or choose Instantiate in Scene. 3D drop intersects the mouse ray with Y=0, falling back to focus distance when needed. Placement is one level-history operation. Double-click never creates an instance. Saving a class does not forcibly reload placed instances: use Refresh/Revert to apply updates.

In graph Variables, set name and **Type**: Float, Integer (int32), Boolean, Char (Unicode code point), String (UTF-8), Actor reference, Vector3, Array, Double or Int64. Defaults and array elements are editable. Values belong to each Actor instance, rather than shared globals. Inspector → Script supports instance overrides and resetting class defaults; the class determines type.

Legacy `var "name" number` remains Float. New `value` records store type/defaults; strings use hexadecimal UTF-8 to preserve quotes/newlines. Updated `.zgraph`/`.zscene` readers accept old data. Historical engines are not promised to read new typed fields before the 1.0.0/1.1.0 compatibility gate.

Get/Set Variable use typed pins. String/Array/Vector3/Double/Int64 copy whole values without float conversion. Incompatible pins cannot connect; Float/Integer/Boolean retain numeric semantics, and Integer truncates. Arithmetic nodes remain float-based. Named Get Actor Variable explicitly converts double/int64/components for arithmetic and may lose precision. Int64 defaults and typed copies preserve all 64 bits. Char uses a numeric Unicode code point; there is no separate text-literal pin.

### Accessing another Actor

1. **Find Actor by Name / Class**: label is an instance name or `.zactor` path; enable By class for class lookup. Index selects a result. Class search includes descendants.
2. **Get All Actors Count** uses the same selector. Connect Count to Repeat and the loop Index to Find to iterate results.
3. **Get Actor Variable / Array Element** and **Set Actor Variable / Array Element** take the found Actor, a variable-name label and an array/XYZ Index. Actor 0 means Self; a negative not-found result never resolves to Self.
4. **Get/Set Actor String to/from Text Variable** bridges String or String[] elements to the current script's named text slot. Existing Text nodes use that slot. **Copy Typed Variable to Actor** copies an entire value between matching types (target label, source-on-Self second label).
5. **Actor Array / String Length** and **Resize Actor Array** operate by name. Resize clears removed elements. Numeric Get/Set respect element types, including normalization of Bool[] to 0/1.

Actor references are runtime tokens checked against entity generation. A destroyed reference cannot resolve to a replacement occupying the same slot. Scene changes clear the table; tokens are not persistent save IDs. At most 4096 distinct references may be obtained over a scene lifetime; cross-scene serialization is unsupported.

Limits: 16 named variables per script, 16 elements per array, 63 UTF-8 bytes per String/String[] element and six existing temporary text slots. Arrays are one-dimensional scalar arrays; nested arrays/structs/maps/sets and Vector3 arrays are not represented. Invalid indices/NaN do not write memory. Every script receives defaults/instance overrides before the first OnStart, so startup cross-Actor reads do not depend on entity-slot order.
