# Original import fixtures

Created for Zephyra's tests. `generate.py` regenerates `rig.fbx` (FBX 7400),
`rig.usda` and the tiny world-color texture with Blender 4.2 LTS:

```sh
blender --background --factory-startup --python generate.py
```

The source scene contains one cube, an original PBR color material, a two-bone
armature, vertex weights and a keyed tip-bone rotation. The automated test imports
both representations through the adapter and verifies native runtime geometry,
skin/joint and animation channel counts, followed by an all-cache second import.

`tone.flac` is an original 256-sample mono PCM16/16kHz fixture, sample `i` equals
`((i % 32) - 16) * 512`. It was encoded with local libsndfile/FLAC. Decoding must
reproduce every sample exactly. All fixtures are covered by the repository license.
