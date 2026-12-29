# Native document workspace

Project Settings, Editor Settings and Actor documents share one auxiliary native
window owned by the main editor. Each Actor has a separate top-level tab, with
Viewport and Event Graph tabs inside its document. Reopening a document selects
its existing tab. Actor previews, graph undo stacks and component undo stacks
belong to the document rather than the level.

The workspace has an independent Dear ImGui context and platform input queue.
It renders using the main window's OpenGL context on its own native drawable.
Textures, render targets and renderer caches therefore retain their owner and
are not copied between incompatible GL contexts. The main context/drawable and
clipboard backend are restored after each workspace frame. Shutdown destroys
the workspace's ImGui renderer before destroying the native window; the main
GL context remains alive until document previews are released.

Closing the auxiliary window offers a review of dirty documents. Hiding without
saving retains them in memory. Closing the main editor still uses the global
Save All/exit review. Content Browser mutations disable document edits. Scene
settings participate in the shared history, including changes made from the
auxiliary context. Actor Ctrl+Z/Ctrl+Y use the active Viewport or Event Graph
history.

Per-project placement and tabs use `documents-window.ini`,
`documents-state.ini` and `imgui-documents.ini`. Restored window placement is
bounded to the current desktop/work area. Windows uses per-monitor DPI events;
X11 uses the configured Xft DPI. Existing external `.zgraph` references remain
supported. New Actor-owned graphs are appended to the `.zactor` after an
`actorgraph` marker and are loaded by the same graph compiler/interpreter.
Class and embedded-graph saves are staged together before replacing the file.
Scene Hierarchy folders use a component flag without changing public structure
sizes. Folder records survive scene/prefab serialization and snapshots; moving
items uses the existing cycle-safe, world-transform-preserving reparenting.

## Verification checkpoint

CPU checks cover Actor graph save/reopen, preservation during class Apply,
inheritance, compilation, interpreted execution, folder round trips, reparenting
and cycle rejection. Native asset tests cover embedded graph dependencies and
exclude diagnostic strings from asset references. The Native Release pipeline
also renders the auxiliary workspace to a separate screenshot on Linux and
Windows, using a generated project.

Linux and Wine GUI checkpoints have rendered the separate native Actor window,
preview, resize and document Undo/Redo. The passing Linux and Wine lifecycle tests also exercise
maximize/minimize/restore and an Actor-owned Event Graph round trip. Physical
multi-monitor and DPI transitions remain manual hardware gates.

Windows cache relocation tries a directory symlink and then a junction. The
current Wine filesystem rejects both with `Request not supported`; the smoke
test explicitly verifies that this failure preserves the original cache and
reports the capability limit instead of claiming successful relocation.
Windows Debug/Release and native-filesystem confirmation remain distinct from
this Wine capability check.

Cross-window asset drag-and-drop is bridged explicitly between the independent
ImGui contexts. Tests open two Actor documents, verify duplicate-open focus,
drag an asset from the main Content Browser, then save/reopen/compile the embedded
graph. Actor entity handles stay private to their document scenes. Editing is
disabled during build/import mutations, and auxiliary edits share the editor's
history commit boundary. Main shutdown hides the owned workspace while reviewing
unsaved files so it cannot cover the save prompt.
