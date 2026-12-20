"""Optional Blender 4.2 LTS FBX/USD -> glTF 2.0 adapter; invoked with factory startup."""
import sys
import json
from pathlib import Path
import bpy

source, target = map(Path, sys.argv[sys.argv.index('--')+1:][:2])
if bpy.app.version[:2] != (4, 2):
    raise RuntimeError('This adapter is pinned to Blender 4.2 LTS; verify fixtures before changing version')
bpy.ops.object.select_all(action='SELECT')
bpy.ops.object.delete(use_global=False)
if source.suffix.lower() == '.fbx':
    bpy.ops.import_scene.fbx(filepath=str(source), use_anim=True, automatic_bone_orientation=False,
                             use_custom_normals=True, use_image_search=False)
else:
    bpy.ops.wm.usd_import(filepath=str(source), import_cameras=True, import_lights=True,
                          import_materials=True, import_skeletons=True, import_blendshapes=True)
# Blender importers convert source axes/units into Blender world; glTF exporter emits +Y up, meters.
bpy.ops.export_scene.gltf(filepath=str(target), export_format='GLB', export_animations=True,
                          export_skins=True, export_morph=True, export_yup=True)
if not target.is_file():
    raise RuntimeError('glTF exporter produced no artifact')

# Image dependencies come from Blender's resolved paths, not guessed FBX strings.
dependencies = []
for image in bpy.data.images:
    if image.filepath and not image.packed_file:
        path = Path(bpy.path.abspath(image.filepath)).resolve()
        if path.is_file():
            dependencies.append(str(path))
for library in bpy.data.libraries:
    dependencies.append(str(Path(bpy.path.abspath(library.filepath)).resolve()))
target.with_suffix('.dependencies.json').write_text(json.dumps(sorted(set(dependencies))), 'utf-8')
