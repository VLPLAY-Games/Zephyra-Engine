"""Optional actual Blender 4.2 + native runtime test. No mock converters."""
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
root=Path(__file__).resolve().parents[1]
codec,blender=map(lambda p:str(Path(p).resolve()),sys.argv[1:])
with tempfile.TemporaryDirectory(prefix='zephyra-fbx-usd-') as name:
    project=Path(name);assets=project/'Assets';assets.mkdir()
    fixtures=root/'tests/assets/import_scene'
    for source in fixtures.rglob('*'):
        if source.is_file() and source.suffix.lower() not in ('.py','.md'):
            dest=assets/source.relative_to(fixtures);dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(source,dest)
    command=[sys.executable,str(root/'tests/asset_reference/pipeline.py'),'--project',name,'import','--codec',codec,'--blender',blender,'--jobs','2']
    subprocess.run(command,check=True)
    index=json.loads((project/'Library/index-desktop.json').read_text())
    for source in ('Assets/rig.fbx','Assets/rig.usda'):
        asset=index['assets'][source];path=project/'Library/artifacts'/asset['artifact']/asset['main']
        info=json.loads(subprocess.check_output([codec,'model-info',str(path)],text=True))
        assert info['skins']==1 and info['joints']==2 and info['animations']>=1 and info['channels']>=6,info
        assert info['triangles']==12,info
        print(source,info)
    subprocess.run(command,check=True)
    index=json.loads((project/'Library/index-desktop.json').read_text())
    assert all(v['cached'] for v in index['assets'].values())
    print('FBX/USD runtime conversion and repeated-import cache OK')
