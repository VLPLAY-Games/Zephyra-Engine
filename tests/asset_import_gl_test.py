import importlib.util
from pathlib import Path
import subprocess
import sys
import tempfile
from asset_import_fixtures import static_gltf
root=Path(__file__).resolve().parents[1]
spec=importlib.util.spec_from_file_location('pipeline',root/'tests/asset_reference/pipeline.py');p=importlib.util.module_from_spec(spec);spec.loader.exec_module(p)
codec,executable=map(lambda s:Path(s).resolve(),sys.argv[1:])
with tempfile.TemporaryDirectory(prefix='zephyra-cooked-gl-') as name:
    project=Path(name);(project/'Assets').mkdir();static_gltf(project/'Assets/static.gltf')
    pixels=bytearray()
    for y in range(32):
        for x in range(64):pixels.extend((255,128,128,255) if (x//2)%2==0 else (128,128,255,255))
    p.png(project/'Assets/normal.png',64,32,pixels)
    p.edit_settings(project,['Assets/normal.png'],{'max_resolution':32,'normal_map':True})
    p.edit_settings(project,['Assets/static.gltf'],{'error':.1,'lods':[{'reduction':75,'distance':10}]})
    coordinator=codec.with_name("zephyra_assets"+codec.suffix)
    if coordinator.exists():
        subprocess.run([coordinator,"import"],cwd=project,check=True)
    else:
        p.import_project(project,"desktop",codec,jobs=2)
    result=subprocess.run([executable],cwd=project)
    if result.returncode:sys.exit(result.returncode)
    # The same API/LOD/mip results must survive a cooked loose-file export.
    export=project/'Build/generated/cooked'
    if coordinator.exists():
        subprocess.run([coordinator,"export","--destination",str(export)],cwd=project,check=True)
    else:
        p.export_project(project,'desktop',export)
    result=subprocess.run([executable],cwd=export)
    sys.exit(result.returncode)
