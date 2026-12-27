"""Black-box test of the shipped coordinator. No scripting runtime on its PATH."""
import os
from pathlib import Path
import json
import subprocess
import sys
from tempfile import TemporaryDirectory
from asset_import_fixtures import static_gltf

tool = Path(sys.argv[1]).resolve()
from asset_pipeline_test import grid, ase_fixture

with TemporaryDirectory() as folder:
    root = Path(folder)
    assets = root / 'Assets'
    assets.mkdir()
    def run(*args, ok=True):
        result = subprocess.run([tool, *args], cwd=root, env=dict(os.environ, PATH=''), capture_output=True)
        assert (result.returncode == 0) == ok, (args, result.stderr)
    fixture = Path(__file__).resolve().parent / 'assets/import_scene/rig.usda'
    (assets / 'rig.usda').write_bytes(fixture.read_bytes())
    static_gltf(assets / 'grid.gltf')
    grid(assets / 'grid.obj')
    ase_fixture(assets / 'test.aseprite')
    patch = {'reduction': 25, 'error': .1, 'lods': [{'distance': 10, 'reduction': 65}]}
    run('settings', '--profile', 'desktop', '--json', json.dumps(patch), 'Assets/grid.obj', 'Assets/grid.gltf')
    run('inspect','Assets/grid.obj')
    assert '65 10' in (root/'Library/import-inspect.txt').read_text()
    run('import')
    report = next(path for path in (root / 'Library/artifacts').glob('*/model.json')
                  if json.loads(path.read_text())['skins'] == 1)
    info = json.loads(report.read_text())
    assert info['joints']==2 and info['channels']==6 and info['triangles']==12, info
    manifest = (assets/'.zassets').read_bytes()
    run('import')
    assert (assets/'.zassets').read_bytes() == manifest
    run('export','--destination',str(root/'Build/generated/cooked'))
    cooked = root/'Build/generated/cooked/Assets'
    for name in ('grid.gltf.lod1.glb','grid.obj.lod1.obj','test.aseprite.sheet.png','test.aseprite.zanim'):
        assert (cooked/name).stat().st_size
    image=assets/'sample.png'
    image.write_bytes((cooked/'test.aseprite.sheet.png').read_bytes())
    run('preview-source','Assets/sample.png','--max-resolution','1','--mode','srgb')
    receipt=next((root/'Library/source-previews').glob('*/preview.json'))
    run('apply-source',receipt.relative_to(root).as_posix())
    assert next((root/'SourceBackups').rglob('*.png')).is_file()
    run('apply-source',receipt.relative_to(root).as_posix(),ok=False)
    run('settings','Assets/grid.obj','--json','{"max_resolution":0}',ok=False)
    run('export','--destination',str(root/'Build/generated/cooked'),ok=False)
