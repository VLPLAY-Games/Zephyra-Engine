"""Black-box test of the shipped coordinator. No scripting runtime on its PATH."""
import os
from pathlib import Path
import json
import subprocess
import sys
import shlex
import struct
import zlib
import shutil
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
    (assets / 'private.ZMETA').write_text('private metadata')
    (assets / 'private.ZIMPORT').write_text('private import settings')
    (assets / '.internal/nested').mkdir(parents=True)
    (assets / '.internal/nested/private.txt').write_text('private content')
    patch = {'reduction': 25, 'error': .1, 'lods': [{'distance': 10, 'reduction': 65}]}
    run('settings', '--profile', 'desktop', '--json', json.dumps(patch), 'Assets/grid.obj', 'Assets/grid.gltf')
    run('inspect','Assets/grid.obj')
    assert '65 10' in (root/'Library/import-inspect.txt').read_text()
    (assets / 'Actor.zactor').write_text('ZSCENE 1\nname "Actor"\nentity 0 -1 1 "Actor"\nscript "Assets/Actor.zactor"\nend\nactorgraph\nZGRAPH 1\nname "Actor"\nnode 0 debug_log 0 0 0 0 0 0 0 0 0 "Assets/nonexistent-debug-text" ""\nnode 1 spawn_prefab 0 0 0 0 0 0 0 0 0 "Assets/grid.gltf" ""\n')
    run('import')
    run('browser', 'list')
    actor_index = next(line for line in (root/'Library/content-index.txt').read_text().splitlines() if line.startswith('"Assets/Actor.zactor"'))
    assert '"Assets/grid.gltf"' in actor_index
    assert 'nonexistent-debug-text' not in actor_index
    report = next(path for path in (root / 'Library/artifacts').glob('*/model.json')
                  if json.loads(path.read_text())['skins'] == 1)
    info = json.loads(report.read_text())
    assert info['joints']==2 and info['channels']==6 and info['triangles']==12, info
    manifest = (assets/'.zassets').read_bytes()
    assert b'private.ZMETA' not in manifest and b'private.ZIMPORT' not in manifest
    assert not (assets / 'private.ZMETA.zmeta').exists()
    assert b'.internal' not in manifest
    assert not (assets / '.internal/nested/private.txt.zmeta').exists()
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

# Exercise the external adapter protocol without depending on an installed USD
# library. The fixture adapter returns a deterministic glTF document.
if os.name == 'posix':
    with TemporaryDirectory() as folder:
        root = Path(folder)
        (root / 'Assets').mkdir()
        (root / 'Assets/composed.usda').write_text(
            '#usda 1.0\ndef Mesh "First" {}\ndef Mesh "Second" {}\n')
        converted = root / 'converted.gltf'
        static_gltf(converted, side=1)
        adapter = root / 'model converter'
        adapter.write_text('#!/bin/sh\n/bin/cp ' + shlex.quote(str(converted)) + ' "$3"\n')
        adapter.chmod(0o755)
        def invoke(*args, ok=True):
            result = subprocess.run([tool, *args], cwd=root,
                env=dict(os.environ, PATH=''), capture_output=True)
            assert (result.returncode == 0) == ok, result.stderr
        invoke('import', ok=False)
        invoke('import', '--assimp', str(adapter))
        database = root / 'Library/native-desktop.json'
        first = json.loads(database.read_text())['records']['Assets/composed.usda']['artifact']
        invoke('import', '--assimp', str(adapter))
        assert json.loads(database.read_text())['records']['Assets/composed.usda']['artifact'] == first
        adapter.write_text(adapter.read_text() + '# converter version 2\n')
        invoke('import', '--assimp', str(adapter))
        second = json.loads(database.read_text())['records']['Assets/composed.usda']['artifact']
        assert second != first, 'Changed converter must invalidate cached derivatives'

with TemporaryDirectory() as folder:
    root = Path(folder)
    (root / 'Assets').mkdir()
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    original = (b'\x89PNG\r\n\x1a\n' +
        chunk(b'IHDR', struct.pack('>IIBBBBB', 2048, 1, 8, 6, 0, 0, 0)) +
        chunk(b'IDAT', zlib.compress(b'\0' + b'\xff\x80\x40\xff' * 2048)) + chunk(b'IEND', b''))
    image = root / 'Assets/profile.png'
    image.write_bytes(original)
    cooked = root / 'Build/generated/cooked'
    for profile, width in [('desktop', 2048), ('switch', 1024), ('low', 512)]:
        for args in [('import',), ('export', '--destination', str(cooked))]:
            result = subprocess.run([tool, *args, '--profile', profile], cwd=root,
                env=dict(os.environ, PATH=''), capture_output=True)
            assert result.returncode == 0, result.stderr
        assert struct.unpack('>II', (cooked / 'Assets/profile.png').read_bytes()[16:24]) == (width, 1)
        assert (cooked / 'Assets/profile.png.mip1.png').is_file()
        assert image.read_bytes() == original, 'Profile cooking must preserve the source'
        assert (root / f'Library/native-{profile}.json').is_file()
        shutil.rmtree(cooked)
    if os.name == 'posix':
        # Sparse metadata exercises the pre-allocation bound without creating
        # a large physical fixture or allocating its contents in the importer.
        with (root / 'Assets/profile.png.zmeta').open('wb') as oversized:
            oversized.truncate(512 * 1024 * 1024 + 1)
        result = subprocess.run([tool, 'scan'], cwd=root,
            env=dict(os.environ, PATH=''), capture_output=True)
        assert result.returncode != 0 and b'512 MiB input limit' in result.stderr

# Audio defaults are service sidecars: move/duplicate/history/cook with the clip,
# participate in cache invalidation, and never become visible content assets.
with TemporaryDirectory() as folder:
    import wave
    root = Path(folder)
    (root/'Assets').mkdir()
    with wave.open(str(root/'Assets/clip.wav'), 'wb') as wav:
        wav.setnchannels(1); wav.setsampwidth(2); wav.setframerate(48000)
        wav.writeframes(b'\0\0'*64)
    side = 'ZAUDIO 1\nvolume 0.25\nloop 1\n'
    (root/'Assets/clip.wav.zaudio').write_text(side)
    (root/'Assets/level.zscene').write_text('ZSCENE 1\nname "Audio"\nentity 0 -1 1 "Audio"\naudio 1 0 1 0 0 2 20 "Assets/clip.wav"\naudiodefaults 1\nend\n')
    def audio_run(*args):
        result = subprocess.run([tool, *args], cwd=root, env=dict(os.environ, PATH=''), capture_output=True)
        assert result.returncode == 0, result.stderr
        return result.stdout.decode()
    audio_run('import')
    audio_run('export', '--destination', str(root/'Build/generated/cooked'))
    assert (root/'Build/generated/cooked/Assets/clip.wav.zaudio').read_text() == side
    audio_run('browser','list')
    assert '.zaudio"' not in (root/'Library/content-index.txt').read_text()
    output = audio_run('browser', 'move', 'Assets/clip.wav', '--destination', 'Assets/Moved/clip.wav')
    revision = output.split('CONTENT_HISTORY ')[1].split()[0]
    assert (root/'Assets/Moved/clip.wav.zaudio').read_text() == side
    assert 'Assets/Moved/clip.wav' in (root/'Assets/level.zscene').read_text()
    audio_run('browser', 'history-undo', revision)
    assert (root/'Assets/clip.wav.zaudio').read_text() == side
    assert not (root/'Assets/Moved/clip.wav.zaudio').exists()
    audio_run('browser', 'history-redo', revision)
    audio_run('browser', 'duplicate', 'Assets/Moved/clip.wav', '--destination', 'Assets/duplicate.wav')
    assert (root/'Assets/duplicate.wav.zaudio').read_text() == side
    audio_run('import')
    (root/'Assets/duplicate.wav.zaudio').write_text('ZAUDIO 1\nvolume 0.5\n')
    stale = subprocess.run([tool,'export','--destination',str(root/'Build/generated/cooked')], cwd=root, capture_output=True)
    assert stale.returncode != 0 and b'Import again' in stale.stderr
    audio_run('browser','delete','Assets/duplicate.wav')
    assert not (root/'Assets/duplicate.wav.zaudio').exists()

# Nested inline values participate in the same reference transaction as ordinary
# graph defaults. CBOR here is a tiny deterministic fixture encoder, not a runtime.
with TemporaryDirectory() as folder:
    root = Path(folder)
    (root / 'Assets/Moved').mkdir(parents=True)
    (root / 'Assets/item.txt').write_text('nested dependency')
    def cbor(value):
        def head(major, n):
            return bytes([(major << 5) | n]) if n < 24 else bytes([(major << 5) | 24, n])
        if isinstance(value, int):
            return head(0, value)
        if isinstance(value, str):
            raw = value.encode()
            return head(3, len(raw)) + raw
        if isinstance(value, list):
            return head(4, len(value)) + b''.join(map(cbor, value))
        return head(5, len(value)) + b''.join(cbor(k) + cbor(v) for k, v in value.items())
    payload = cbor({'t': 7, 'e': 4, 's': '', 'i': '', 'v': [{'t': 4, 'v': 'Assets/item.txt'}]})
    graph = root / 'Assets/Nested.zgraph'
    graph.write_text('ZGRAPH 2\nname "Nested"\nvar "items" 0\nvalue 0 TREE ' + payload.hex() + '\n')
    def nested_run(*args):
        result = subprocess.run([tool, *args], cwd=root, env=dict(os.environ, PATH=''), capture_output=True)
        assert result.returncode == 0, result.stderr
    nested_run('scan')
    nested_run('browser', 'list')
    index = (root / 'Library/content-index.txt').read_text()
    assert '"Assets/item.txt"' in next(line for line in index.splitlines() if line.startswith('"Assets/Nested.zgraph"'))
    nested_run('browser', 'move', 'Assets/item.txt', '--destination', 'Assets/Moved/item.txt')
    rewritten = bytes.fromhex(graph.read_text().split('TREE ')[1].strip())
    assert b'Assets/Moved/item.txt' in rewritten and b'Assets/item.txt' not in rewritten
