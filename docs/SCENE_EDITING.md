# Scene editing and additive scenes (3.3)

## Editor history

Ctrl+Z / Ctrl+Y and the Edit menu use one chronological command history for scene edits,
hierarchy/components, the visual script, material/shader document, animation clip/controller,
timeline, project settings and Input Actions. Dragging an ImGui control or gizmo commits when
the gesture finishes. Preview animation is excluded. Authoring snapshots deep-copy graph arrays
and tile buffers; GPU handles, audio streams and runtime pose caches are never owned by history.
History is bounded to 256 MiB, including both sides of a command; old commands are evicted first.
A command larger than the budget clears the history. New edits discard the redo branch.
Opening/replacing a scene or closing an additive document is a document-history boundary.
Saving writes files; undoing authoring data marks restored documents dirty and requires saving again.

Content Browser file operations require saved documents and stopped Play/build/import jobs.
Move, delete, duplicate, copy-in, templates, generated assets and tags retain checksummed before/after
files in `Library/content-history`. Their commands share the editor history. Replay uses the project
writer lock and the recoverable file transaction from 3.2. Modified external files or damaged backups
stop replay without advancing the history cursor. These disk revisions are not a persistent undo UI:
closing the editor clears the in-memory command list. Both disk and memory retention are bounded to
256 MiB. Large file operations and operations without reversible file changes form an explicit
history boundary. Undoing files may wait for a running import to finish; retry when it is idle.

Native Save/Save As, Apply to Prefab, native asset creators, import/bake/export, empty-directory
operations and writes from external programs are file operations outside the file Undo journal.
Their in-memory authoring changes remain undoable. These file writes must not be confused with
rolling the underlying asset back; use Content Browser file operations for journaled asset changes.

## Selection, IDs, viewport

Multi-select in Hierarchy/Viewport, then use Inspector. Mixed activity and transform fields display
`-` (mixed); changing a scalar updates only that scalar on all selected objects. Metallic/roughness are
available when every selected object has a mesh component. Other component-specific controls remain
single-object controls: this package does not introduce a complete component reflection/property editor.
Moving, rotating and scaling independent selected roots use one gesture transaction. Non-uniformly
scaled parents can introduce shear; transforms still use the existing TRS decomposition contract.

`ZEntityData.persistent_id` survives save/load, history and prefab refresh; runtime `ZEntity` remains a
generation-checked slot handle. Duplication creates new persistent IDs. `sceneidentity` stores the ID
high-water mark, so deleted IDs are not reused after reopening. Legacy scenes acquire IDs on load and
persist them on save. A scene's local IDs are only unique inside that scene instance.

The 3D viewport has Lit/Wireframe and Low/Medium/High controls. These are view overrides, not saved game
quality settings. Low disables shadows/AO/bloom and post effects; Medium disables AO/bloom. Existing
move/angle/scale grid snapping remains available. Surface snap places the selection pivot on the
nearest existing mesh/terrain hit and excludes selected subtrees; model picking uses the renderer's
existing bounds approximation, not a new triangle-accurate mesh intersection implementation.

## Prefab variants

Hierarchy context menu: **Create Prefab Variant** for an instance root. The variant records its base
prefab and expanded fallback data plus overrides. Resolving the variant rebases against the current
base, then applies its authored parts; nested variants use the same mechanism. Cycle/loading guards
reject cyclic base chains. Component override granularity remains whole component, not individual
properties. Root placement remains instance-owned.

Prefab child matching now uses `prefab_source_id` rather than child order. Reordering/inserting a
sibling no longer redirects overrides onto a different child. Old files without source IDs retain
index matching until upgraded. Base-deleted children disappear; locally added children are retained.
The source ID is separate from the instance's persistent ID. Structural overrides such as explicit
removal/reparenting of inherited children are not represented as a separate patch language.

## Additive loading and streaming

Open **Window → Scenes**. Enter a scene path and priority, then **Load additive**. The independent
instance moves through Queued → Preparing → Ready → Active (or Failed/Cancelled). Use **Edit** to
switch the authoring document and Ctrl+S to save it; dirty documents cannot be unloaded. Scene view
3D displays active instances together; Hierarchy/Inspector operate on the chosen scene. Game/Play
continues to use the chosen scene's existing runtime. This package supplies the additive runtime API,
not automatic cross-scene physics/navigation/script world merging.

**Save scene set** writes `Assets/Scenes/Workspace.zscenes`; **Load scene set** restores the instance
namespaces and queues the scenes again. Scene data is saved separately. The asset pipeline indexes
`.zscenes` dependencies, including path rewrites when scenes move. The primary authoring document is
separate from this optional additive set. The editor uses a cached composition for the 3D scene view;
this extra view snapshot is not part of the SceneSet CPU residency counter. Animated previews of
other scenes are not independently simulated in that snapshot.

Runtime API: `zephyra/scene_stream.h` (also in `zephyra.h`):

```c
ZSceneSet *world = z_scene_set_create(256u * 1024 * 1024, on_lifecycle, user);
ZSceneInstance room = z_scene_set_request(world, "Assets/Scenes/Room.zscene", 10, 0);
/* each frame on the control/main thread; never waits for the worker */
z_scene_set_update(world, 1);
ZEntityData *target = z_scene_set_resolve(world, (ZSceneReference){room, local_entity_id});
/* target is borrowed: resolve again after changes/unload */
z_scene_set_unload(world, room);
z_scene_set_destroy(world);
```

One worker reads bounded chunks and parses CPU entity/tile data without touching GL, UI caches,
prefab caches, importers or audio devices. Archive/asset-alias resolution and independent file cursor
creation happen before work is queued; this also supports `.zpak` sources. Higher-priority queued
work prepares first. Preparation/source and active/ready CPU scene memory are bounded; activation
count is budgeted per update. Activation and lifecycle callbacks run on the caller thread. Cancellation
is cooperative during IO and checked before publication; parsing finishes before cancellation releases
its memory. Shutdown joins the worker. No runtime import takes place in activation. GPU asset upload
and runtime work requested by callbacks retain their own existing budgets; callbacks are not preempted.

`ZSceneReference {instance, entity}` resolves within a namespace. Unload makes it resolve to NULL and
never reuses that instance ID in the same set. Scene buffers, streams and voices are released on unload;
shared model/texture/font caches remain owned by their existing cache systems, so unloading one scene
does not invalidate assets used by another. Set manifests preserve IDs, priorities and source paths.
Lifecycle callbacks can start/stop application-owned per-scene runtimes. The caller owns rendering and
simulation scheduling for an additive game and serialization of its application-specific links.

## Verification

- `scene_editing`: persistent IDs, duplication, prefab reordering/3D overrides/variants/cycles,
  two simultaneous scene instances, namespaced references, manifest reload, cancellation (queued and
  preparing), memory rejection, command eviction/branching/replay failure.
- `content_browser`: 14 scenarios, including byte/ID-preserving file Undo/Redo and rejection of external
  changes/corrupt history, plus existing journal rollback/crash/cancel/reference tests.
- `ZEPHYRA_AUTOTEST=editing`: native editor gesture history Undo/Redo assertions and 3D multi-edit smoke.
