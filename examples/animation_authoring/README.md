# Animation authoring / Actor classes demo

From the repository root:

```sh
cmake --build build --target animation_authoring_example zephyra_editor
mkdir -p build/animation-demo
(cd build/animation-demo && ../animation_authoring_example)
build/editor/zephyra_editor build/animation-demo
```

The generator writes only into the current directory and refuses to overwrite its project.
The generated project includes an original three-bone skinned cube, two keyed clips, a 1D
blend tree, parent/child visual scripts with Call Parent, base/derived Actor classes and an
instance with an exposed-property override. All art is generated; no external assets required.

Open Window → Animation Tools / Actor Classes. Double-click Controller.zanim3d in the
Content Browser; load Rig.gltf in Skeleton 3D to edit bind pose, keys and vertex weights.
Play uses the ordinary animation runtime. Build uses the ordinary Library cooker and C graph generator.
