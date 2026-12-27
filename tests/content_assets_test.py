import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tests/asset_reference'))
import browser as b
import pipeline as p
root_source=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory(prefix='zephyra-content-native-') as name:
    root=Path(name);(root/'Assets').mkdir()
    shutil.copyfile(root_source/'editor/assets/fonts/Roboto-Medium.ttf',root/'Assets/Roboto.ttf')
    types={'texture':'white.png','audio':'silence.wav','model':'triangle.obj','localization':'strings.zloc',
           'atlas':'atlas.zatlas','skeleton':'skeleton.zskel2d','audio_event':'event.zaudioevent',
           'font':'font.zfont','lut':'identity.cube','shader':'custom.glsl','data':'data.txt'}
    for kind,file in types.items():b.operate(root,'create',kind,'Assets/'+file)
    db=p.Database(root).scan()
    assert db.entries['Assets/event.zaudioevent']['dependencies']
    # Moving an event rewrites its relative clip, then the native loader consumes the cooked alias.
    b.operate(root,'move','Assets/event.zaudioevent','Assets/Audio/event.zaudioevent')
    p.import_project(root,'desktop',sys.argv[1])
    subprocess.run([str(Path(sys.argv[2]).resolve())],cwd=root,check=True)
