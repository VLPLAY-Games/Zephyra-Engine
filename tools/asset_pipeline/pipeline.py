#!/usr/bin/env python3
"""Zephyra asset database / deterministic offline cooker. Python 3.8+, stdlib only."""
import argparse
import base64
import concurrent.futures
import contextlib
import hashlib
import functools
import json
import math
import os
from pathlib import Path
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time
import uuid
import urllib.parse
import wave
import zlib

if __name__ == "__main__":
    sys.modules["pipeline"] = sys.modules[__name__]

VERSION = 1
IMPORTER = 'zephyra-cooker-1'
MAX_SOURCE = 512 * 1024 * 1024
TYPES = {
    'texture': '.png .jpg .jpeg .bmp .tga .psd .hdr .ase .aseprite',
    'model': '.obj .gltf .glb .fbx .usd .usda .usdc .usdz',
    'audio': '.wav .ogg .mp3 .flac',
    'scene': '.zscene', 'scene_set': '.zscenes', 'actor': '.zactor', 'prefab': '.zprefab', 'material': '.zmat',
    'shader': '.zshader .zshadergraph .glsl .vert .frag', 'script': '.zgraph',
    'animation': '.zanim .zanim3d .zctrl', 'font': '.ttf .otf .zfont',
    'localization': '.zloc', 'atlas': '.zatlas', 'skeleton': '.zskel2d', 'timeline': '.ztimeline',
    'audio_event': '.zaudioevent', 'behavior': '.zbt', 'navigation': '.znav', 'input': '.zinput',
    'level': '.zbrush .zspline .zscatter .zheight', 'pipeline': '.zpipeline', 'lut': '.cube', 'data': ''}
EXTENSIONS = {ext: kind for kind, exts in TYPES.items() for ext in exts.split()}
PROFILES = {'desktop': {'max_resolution': 2048}, 'switch': {'max_resolution': 1024},
            'mobile': {'max_resolution': 512}}
TEXT_FORMATS = {'.zactor','.zretarget','.zscatter','.zbrush','.zspline','.zscenes','.zscene','.zprefab','.zmat','.zshader','.zshadergraph','.zgraph','.zanim','.zanim3d',
                '.zctrl','.zfont','.zloc','.zatlas','.zskel2d','.ztimeline','.zaudioevent','.zbt','.zinput','.zpipeline'}
CANCEL = threading.Event()
CANCEL_FILE = None
PROCESS_SLOTS = threading.BoundedSemaphore(2)


class AssetError(Exception):
    pass


def canonical(value):
    return json.dumps(value, ensure_ascii=False, sort_keys=True, separators=(',', ':'), allow_nan=False)


def digest(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def atomic(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, name = tempfile.mkstemp(prefix='.' + path.name, dir=path.parent)
    try:
        with os.fdopen(fd, 'wb') as f:
            f.write(data if isinstance(data, bytes) else data.encode('utf-8'))
            f.flush()
            os.fsync(f.fileno())
        os.replace(name, path)
    finally:
        if os.path.exists(name):
            os.unlink(name)


def write_json(path, value):
    atomic(path, json.dumps(value, ensure_ascii=False, sort_keys=True, indent=2, allow_nan=False) + '\n')


def load_json(path):
    try:
        return json.loads(path.read_text('utf-8'))
    except (ValueError, UnicodeError) as e:
        raise AssetError('%s: invalid JSON: %s' % (path, e)) from e


def recover_content_transaction(root):
    """Called under the project writer lock before import, export, or browser edits."""
    journal = root / 'Library/content-transaction'
    manifest = journal / 'journal.json'
    if not manifest.exists():
        if journal.exists(): shutil.rmtree(journal)  # Backup preparation did not mutate sources.
        return
    state = load_json(manifest)
    if not state.get('committed'):
        for i, name in enumerate(state['files']):
            target = root / name
            try: target.resolve().relative_to(root)
            except ValueError: raise AssetError('Content recovery path escapes project')
            backup = journal / str(i)
            if backup.exists(): atomic(target, backup.read_bytes())
            elif target.exists(): target.unlink()
    shutil.rmtree(journal)


@contextlib.contextmanager
def project_lock(root):
    """OS advisory lock releases on normal exit, cancellation and crash; no stale PID lock."""
    path = root / '.zephyra-jobs.lock'
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('a+b') as f:
        try:
            if os.name == 'nt':
                import msvcrt
                if f.tell() == 0:
                    f.write(b'0'); f.flush()
                f.seek(0)
                msvcrt.locking(f.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(f, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as e:
            raise AssetError('Another importer owns this project; retry after it finishes') from e
        try:
            recover_content_transaction(root)
            yield
        finally:
            if os.name == 'nt':
                f.seek(0); msvcrt.locking(f.fileno(), msvcrt.LK_UNLCK, 1)
            else:
                fcntl.flock(f, fcntl.LOCK_UN)


def cancelled():
    if CANCEL_FILE and Path(CANCEL_FILE).exists():
        CANCEL.set()
    return CANCEL.is_set()


def check_cancel():
    if cancelled():
        raise AssetError('Import cancelled; previous published generation retained')


def _run(args, cwd=None):
    check_cancel()
    with tempfile.TemporaryFile() as output:
        p = subprocess.Popen([str(a) for a in args], cwd=cwd, stdout=output, stderr=subprocess.STDOUT)
        try:
            while p.poll() is None:
                if CANCEL.wait(.05) or cancelled():
                    p.terminate()
                    try:
                        p.wait(timeout=3)
                    except subprocess.TimeoutExpired:
                        p.kill(); p.wait()
                    check_cancel()
            output.seek(0)
            text = output.read(1024 * 1024).decode('utf-8', 'replace')
            if p.returncode:
                raise AssetError('%s failed (%d): %s' % (args[0], p.returncode, text[-8000:]))
            return text
        finally:
            if p.poll() is None:
                p.kill(); p.wait()


def run(args, cwd=None):
    while not PROCESS_SLOTS.acquire(timeout=.05):
        check_cancel()
    try:
        return _run(args, cwd)
    finally:
        PROCESS_SLOTS.release()


class Database:
    def __init__(self, root):
        self.root = Path(root).resolve()
        if not (self.root / 'Assets').is_dir():
            raise AssetError('Project requires an Assets directory')
        self.entries = {}
        self.by_id = {}
        self.snapshots = {}
        self.side_snapshots = {}

    def asset_path(self, name):
        p = (self.root / name).resolve()
        try:
            rel = p.relative_to(self.root).as_posix()
        except ValueError as e:
            raise AssetError('Reference escapes project: ' + str(name)) from e
        if not rel.startswith('Assets/') or any(ord(c) < 32 for c in rel) or '\\' in rel or ':' in rel or len(rel.encode('utf-8')) > 240:
            raise AssetError('Unsupported asset path: ' + str(name))
        return rel

    def scan(self):
        files = sorted((self.root / 'Assets').rglob('*'))
        for p in files:
            check_cancel()
            if p.is_symlink():
                raise AssetError('Asset symlinks are unsupported: ' + str(p))
            if not p.is_file() or p.name.startswith('.') or p.suffix in ('.zmeta', '.zimport'):
                continue
            name = self.asset_path(p)
            if p.stat().st_size > MAX_SOURCE:
                raise AssetError('Source exceeds 512 MiB limit: ' + name)
            side = Path(str(p) + '.zmeta')
            if side.exists():
                meta = load_json(side)
                if not isinstance(meta,dict):
                    raise AssetError('Metadata must be a JSON object: ' + str(side))
                if meta.get('version') != VERSION:
                    raise AssetError('Unsupported metadata version: ' + str(side))
            else:
                meta = {'version': VERSION, 'id': uuid.uuid4().hex,
                        'type': EXTENSIONS.get(p.suffix.lower(), 'data'), 'settings': {}, 'profiles': {}}
                write_json(side, meta)
            if not isinstance(meta.get('settings',{}),dict) or not isinstance(meta.get('profiles',{}),dict) or any(not isinstance(value,dict) for value in meta.get('profiles',{}).values()):
                raise AssetError('Import settings/profiles must be objects: ' + name)
            if not isinstance(meta.get('dependencies_explicit',[]),list) or any(not isinstance(ref,str) for ref in meta.get('dependencies_explicit',[])):
                raise AssetError('dependencies_explicit must be a list of references: ' + name)
            tags=meta.get('tags',[])
            if not isinstance(tags,list) or len(tags)>32 or any(not isinstance(t,str) or len(t)>64 or any(ord(c)<32 or c in '|"\\' for c in t) for t in tags):
                raise AssetError('Invalid content tags: '+name)
            aid = meta.get('id', '')
            if not isinstance(aid,str) or len(aid) != 32 or any(c not in '0123456789abcdef' for c in aid):
                raise AssetError('Invalid asset ID: ' + name)
            if aid in self.by_id:
                raise AssetError('Duplicate asset ID: %s and %s; copied files need a new .zmeta ID' % (name, self.by_id[aid]))
            if meta.get('type') not in TYPES:
                raise AssetError('Unknown asset type: ' + name)
            self.entries[name] = meta
            self.by_id[aid] = name
            self.snapshots[name] = digest(p)
            self.side_snapshots[name] = [digest(side), digest(Path(str(p)+".zimport")) if Path(str(p)+".zimport").exists() else None]
        for name, meta in self.entries.items():
            meta['dependencies'] = self.dependencies(name)
        return self

    def resolve(self, reference, expected=None):
        if reference.startswith('asset:'):
            name = self.by_id.get(reference[6:])
            if name is None:
                raise AssetError('Missing asset ID: ' + reference)
        else:
            name = self.asset_path(reference)
            if name not in self.entries:
                generated = next((name[:-len(suffix)] for suffix in ('.zanim', '.sheet.png')
                                  if name.endswith(suffix) and name[:-len(suffix)] in self.entries
                                  and Path(name[:-len(suffix)]).suffix.lower() in ('.ase', '.aseprite')), None)
                if generated:
                    return generated
                import re
                parent=re.sub(r'\.lod[123]\.(obj|glb)$','',name)
                if parent != name and parent in self.entries:
                    return parent
                raise AssetError('Missing asset: ' + name)
        if expected and self.entries[name]['type'] != expected:
            raise AssetError('Reference type mismatch: %s needs %s' % (name, expected))
        return name

    def dependencies(self, name):
        p = self.root / name
        ext = p.suffix.lower()
        deps = set()
        explicit = self.entries[name].get('dependencies_explicit', [])
        for ref in explicit:
            deps.add(self.resolve(ref))
        if ext in ('.gltf','.glb'):
            if ext == '.gltf': doc = load_json(p)
            else:
                raw=p.read_bytes()
                if len(raw)<20 or raw[:4]!=b'glTF' or struct.unpack_from('<I',raw,4)[0]!=2 or struct.unpack_from('<I',raw,12)[0]>len(raw)-20 or raw[16:20]!=b'JSON':
                    raise AssetError('Invalid GLB header: '+name)
                doc=json.loads(raw[20:20+struct.unpack_from('<I',raw,12)[0]].decode('utf-8'))
            for block in ('buffers', 'images'):
                for obj in doc.get(block, []):
                    uri = obj.get('uri', '')
                    if uri and not uri.startswith('data:'):
                        if urllib.parse.urlsplit(uri).scheme or '?' in uri or '#' in uri:
                            raise AssetError('Only local glTF URIs supported: ' + uri)
                        deps.add(self.resolve((p.parent / urllib.parse.unquote(uri)).relative_to(self.root).as_posix()))
        elif ext in ('.usda', '.usd') and p.read_bytes()[:8].startswith(b'#usda'):
            import re
            for uri in re.findall(r'@([^@]+)@', p.read_text('utf-8')):
                deps.add(self.resolve((p.parent / uri).relative_to(self.root).as_posix()))
        elif ext == '.obj':
            for line in p.read_text('utf-8').splitlines():
                if line.startswith('mtllib '):
                    deps.add(self.resolve((p.parent / line[7:].strip()).relative_to(self.root).as_posix()))
        elif ext == '.mtl':
            for line in p.read_text('utf-8').splitlines():
                if line.startswith(('map_Kd ', 'map_Ks ', 'map_Bump ', 'bump ', 'map_d ')):
                    uri = line.split(None, 1)[1]
                    if uri.startswith('-'):
                        raise AssetError('MTL texture options are unsupported by this adapter: ' + name)
                    deps.add(self.resolve((p.parent / uri).relative_to(self.root).as_posix()))
        elif ext in TEXT_FORMATS or ext in ('.glsl', '.vert', '.frag'):
            # Native text formats use quoted strings (or whitespace-delimited paths).
            # Preserve unknown fields; migration is a registry lookup, not blind rewriting.
            import re
            text = p.read_text('utf-8')
            for line in text.splitlines():
                tokens = re.findall(r'"([^"\r\n]*)"|([^\s"]+)', line)
                values = [a or b for a,b in tokens]
                if not values or ext == '.zloc':
                    continue  # Translations are arbitrary display text, never asset references.
                field = values[0]
                quoted = [a for a,b in tokens if a]
                if ext in ('.zscene','.zprefab','.zactor'):
                    if field in ('entity','name','tag','scene','uiinput','uistyle','camrig','camrig3','exposed','joint','meshanim'):
                        continue
                    if field == 'ui':
                        values = quoted[1:]  # text, font, image: only the last two are references.
                    elif field in ('spriteatlas','spriteskeleton'):
                        values = quoted[:1]
                    elif field == 'ai':
                        values = quoted[:2]
                elif ext == '.zgraph':
                    # These graph node keys have ZP_AUDIO/ANIM/PREFAB/SCENE flags.
                    if field == 'parent':
                        values = quoted[:1]
                    elif len(values)<3 or field!='node' or values[2] not in ('play_sound','play_music','play_animation','spawn_prefab','load_scene','lut_set'):
                        continue
                    values = quoted[:1]
                elif ext == '.zaudioevent' and field == 'clip':
                    for value in quoted:
                        if value.startswith(('Assets/','asset:')): deps.add(self.resolve(value))
                        else: deps.add(self.resolve((p.parent/value).relative_to(self.root).as_posix()))
                    continue
                elif field in ('name','var'):
                    continue
                for value in values:
                    if value.startswith(('Assets/', 'asset:')):
                        deps.add(self.resolve(value))
        return sorted(deps)

    def closure(self, name):
        seen = set()
        def visit(n):
            if n in seen:
                return
            seen.add(n)
            for dep in self.entries[n]['dependencies']:
                visit(dep)
        visit(name)
        return sorted(seen)

    def settings(self, name, profile):
        m = self.entries[name]
        result = {'max_resolution': PROFILES[profile]['max_resolution'], 'color_space': 'srgb',
                  'normal_map': False, 'mipmaps': True, 'compression': 'auto',
                  'reduction': 0, 'lock_border': True, 'error': .01, 'lods': []}
        valid = set(result)
        if set(m.get('settings', {})) - valid or set(m.get('profiles', {}).get(profile, {})) - valid:
            raise AssetError(name + ': unknown import setting')
        result.update(m.get('settings', {}))
        result.update(m.get('profiles', {}).get(profile, {}))
        limit = result['max_resolution']
        if isinstance(limit, bool) or not isinstance(limit, int) or not 1 <= limit <= 8192:
            raise AssetError(name + ': max_resolution must be 1..8192')
        if not isinstance(result['lods'],list) or any(not isinstance(lod,dict) for lod in result['lods']):
            raise AssetError(name + ': lods must be a list of objects')
        if result['color_space'] not in ('srgb', 'linear'):
            raise AssetError(name + ': color_space must be srgb or linear')
        if result['compression'] not in ('auto', 'png', 'rgbe'):
            raise AssetError(name + ': target compression must be auto/png/rgbe; BC/ASTC require a target codec')
        for flag in ('normal_map', 'mipmaps', 'lock_border'):
            if not isinstance(result[flag], bool):
                raise AssetError(name + ': ' + flag + ' must be boolean')
        for reduction in [result['reduction']] + [lod.get('reduction') for lod in result['lods']]:
            if isinstance(reduction, bool) or not isinstance(reduction, (int, float)) or not math.isfinite(reduction) or not 0 <= reduction < 100:
                raise AssetError(name + ': reduction must be finite and in [0,100)')
        if m['type'] != 'model' and (result['reduction'] or result['lods']):
            raise AssetError(name + ': reduction and LODs are only valid for models')
        if len(result['lods']) > 3:
            raise AssetError(name + ': runtime supports at most three LODs')
        previous = 0
        for lod in result['lods']:
            distance = lod.get('distance', 0)
            if not isinstance(distance, (int, float)) or not math.isfinite(distance) or distance <= previous:
                raise AssetError(name + ': LOD distances must be finite, positive and increasing')
            previous = distance
        if not isinstance(result['error'], (int, float)) or not math.isfinite(result['error']) or not 0 <= result['error'] <= 1:
            raise AssetError(name + ': error must be finite in [0,1]')
        return result

    def key(self, name, profile, codec_identity, adapter_identity):
        sources = []
        for dep in self.closure(name):
            side = self.root / (dep + '.zimport')
            sources.append([dep, self.snapshots[dep], self.entries[dep], digest(side) if side.exists() else None])
        return hashlib.sha256(canonical([IMPORTER, VERSION, name, self.entries[name]['id'], profile, self.settings(name, profile), sources,
                                         codec_identity, adapter_identity]).encode()).hexdigest()

    def manifest(self, results=None, exported=False):
        rows = ['ZASSETS 1']
        quote = lambda v: json.dumps(v, ensure_ascii=False)
        for name in sorted(self.entries):
            if exported and results is not None and name not in results:
                continue
            meta = self.entries[name]
            row = '%s %s %s' % (meta['type'], meta['id'], quote(name))
            if results:
                result = results[name]
                prefix = 'Library/artifacts/' + result.get('artifact', result['key']) + '/'
                main = ((name + '.glb') if result['main'].endswith('.glb') and not name.lower().endswith(('.glb', '.gltf')) else name) if exported else prefix + result['main']
                if not exported and meta['type'] not in ('texture', 'model') and not (meta['type']=='audio' and Path(name).suffix.lower()=='.flac'):
                    main = name
                lods = result['settings']['lods']
                row += ' %s %d' % (quote(main), len(lods))
                for i, lod in enumerate(lods):
                    ext = '.glb' if result['main'].endswith('.glb') else '.obj'
                    path = (name + '.lod%d' % (i+1) + ext) if exported else (prefix + 'lod%d' % (i+1) + ext)
                    row += ' %s %s' % (lod['distance'], quote(path))
            rows.append(row)
            if results and 'texture.zimport' in results[name]['outputs']:
                result = results[name]
                prefix = 'Library/artifacts/' + result.get('artifact', result['key']) + '/'
                extras = [('.zimport', 'data', 'texture.zimport')]
                if not exported:
                    extras.append(('.thumbnail.png', 'texture', 'thumbnail.png'))
                for artifact in result['outputs']:
                    if artifact.startswith('asset.png.mip'):
                        extras.append((artifact[len('asset.png'):], 'texture', artifact))
                for suffix, kind, artifact in extras:
                    sub_id = uuid.uuid5(uuid.UUID(hex=meta['id']), suffix).hex
                    source = name + suffix
                    target = source if exported else prefix + artifact
                    rows.append('%s %s %s %s 0' % (kind, sub_id, quote(source), quote(target)))
            if results and 'clip.zanim' in results[name]['outputs']:
                result = results[name]
                prefix = 'Library/artifacts/' + result.get('artifact', result['key']) + '/'
                for suffix, kind, artifact in [('.sheet.png', 'texture', 'sheet.png'), ('.zanim', 'animation', 'clip.zanim')]:
                    sub_id = uuid.uuid5(uuid.UUID(hex=meta['id']), suffix).hex
                    source = name + suffix
                    target = source if exported else prefix + artifact
                    rows.append('%s %s %s %s 0' % (kind, sub_id, quote(source), quote(target)))

        if len(rows) > 16385:
            raise AssetError('Runtime manifest exceeds 16384 entries, including generated sub-assets')
        return '\n'.join(rows) + '\n'


def png(path, width, height, pixels):
    def chunk(tag, data):
        return struct.pack('>I', len(data)) + tag + data + struct.pack('>I', zlib.crc32(tag + data))
    rows = b''.join(b'\0' + pixels[y * width * 4:(y + 1) * width * 4] for y in range(height))
    atomic(path, b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', width, height, 8, 6, 0, 0, 0)) +
           chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def aseprite(source, target):
    """Strict flat RGBA cel subset. Reject unsupported blend/group/tile modes."""
    data = source.read_bytes()
    if len(data) < 128:
        raise AssetError('Truncated Aseprite header')
    size, magic, count, w, h, depth = struct.unpack_from('<I5H', data)
    if size != len(data) or magic != 0xa5e0 or depth != 32 or not 1 <= count <= 256 or not 0 < w <= 8192 or not 0 < h <= 8192:
        raise AssetError('Aseprite requires valid 32-bit RGBA file, dimensions <=8192')
    layers, previous_cels, frames, durations = [], {}, [], []
    offset = 128
    for frame_index in range(count):
        check_cancel()
        length, magic, chunks, duration = struct.unpack_from('<I3H', data, offset)
        if magic != 0xf1fa or length < 16 or offset + length > len(data):
            raise AssetError('Invalid Aseprite frame')
        chunks = struct.unpack_from('<I', data, offset + 12)[0] or chunks
        at, end, cels = offset + 16, offset + length, {}
        for _ in range(chunks):
            n, kind = struct.unpack_from('<IH', data, at)
            if n < 6 or at + n > end:
                raise AssetError('Invalid Aseprite chunk')
            c = data[at + 6:at + n]
            if kind == 0x2004:
                flags, typ, level, _, _, blend, opacity = struct.unpack_from('<6HB', c)
                if typ != 0 or level or blend != 0:
                    raise AssetError('Aseprite supports flat image layers with normal blend only')
                layers.append((bool(flags & 1), opacity if struct.unpack_from('<I',data,14)[0]&1 else 255))
            elif kind == 0x2005:
                layer, x, y, opacity, typ, zorder = struct.unpack_from('<HhhBHh', c)
                if layer >= len(layers) or zorder:
                    raise AssetError('Invalid layer or unsupported Aseprite z-index')
                if typ in (0, 2):
                    cw, ch = struct.unpack_from('<HH', c, 16)
                    if cw > 8192 or ch > 8192:
                        raise AssetError('Aseprite cel too large')
                    raw = c[20:]
                    if typ == 2:
                        dec = zlib.decompressobj()
                        raw = dec.decompress(raw, cw * ch * 4 + 1)
                        if not dec.eof or dec.unconsumed_tail:
                            raise AssetError('Invalid/oversized Aseprite cel compression')
                    if len(raw) != cw * ch * 4:
                        raise AssetError('Invalid Aseprite cel pixel size')
                    cel = (cw, ch, raw)
                elif typ == 1:
                    linked = struct.unpack_from('<H', c, 16)[0]
                    cel = previous_cels.get((linked, layer))
                    if cel is None:
                        raise AssetError('Aseprite linked cel must reference previous image')
                else:
                    raise AssetError('Aseprite tilemap cels require external adapter')
                previous_cels[frame_index, layer] = cel
                cels[layer] = (x, y, opacity, cel)
            elif kind not in (0x0004, 0x0011, 0x2007, 0x2008, 0x2018, 0x2019, 0x2020, 0x2022, 0x2023):
                raise AssetError('Unsupported Aseprite chunk: 0x%x' % kind)
            at += n
        canvas = bytearray(w * h * 4)
        for layer in sorted(cels):
            visible, layer_opacity = layers[layer]
            if not visible:
                continue
            x, y, opacity, (cw, ch, raw) = cels[layer]
            for yy in range(max(0, -y), min(ch, h-y)):
                if yy % 64 == 0:
                    check_cancel()
                for xx in range(max(0, -x), min(cw, w-x)):
                    src = (yy*cw+xx)*4; dst = ((y+yy)*w+x+xx)*4
                    alpha = raw[src+3] * opacity * layer_opacity / (255.0**3)
                    old = canvas[dst+3]/255.0
                    combined = alpha + old*(1-alpha)
                    if combined:
                        for channel in range(3):
                            canvas[dst+channel] = round((raw[src+channel]*alpha+canvas[dst+channel]*old*(1-alpha))/combined)
                    canvas[dst+3] = round(combined*255)
        file = target / ('frame%04d.png' % frame_index)
        png(file, w, h, canvas)
        frames.append(file.name); durations.append(duration)
        offset = end
    if offset != len(data):
        raise AssetError('Aseprite trailing bytes')
    write_json(target / 'animation.json', {'version': 1, 'frames': frames, 'durations_ms': durations})
    return target / frames[0]


def simplify_gltf(doc, merged, codec, scratch, settings):
    if doc.get('skins') or doc.get('animations') or any('targets' in primitive for mesh in doc.get('meshes', []) for primitive in mesh.get('primitives', [])):
        raise AssetError('LOD reduction supports static glTF; skin/morph/animated scenes retain original geometry')
    accessors, views = doc.setdefault('accessors', []), doc['bufferViews']
    component = {5120: ('b',1),5121:('B',1),5122:('h',2),5123:('H',2),5125:('I',4),5126:('f',4)}
    dimensions = {'SCALAR':1,'VEC2':2,'VEC3':3,'VEC4':4}
    def elements(index):
        a=accessors[index]
        if 'sparse' in a or a.get('type') not in dimensions or 'bufferView' not in a:
            raise AssetError('Static LOD needs dense scalar/vector accessors')
        code, width=component[a['componentType']];size=width*dimensions[a['type']]
        view=views[a['bufferView']];stride=view.get('byteStride',size)
        offset=view.get('byteOffset',0)+a.get('byteOffset',0)
        if stride<size or a['count']<1 or a['count']>12000000 or a.get('byteOffset',0)+(a['count']-1)*stride+size>view['byteLength']:
            raise AssetError('Invalid glTF accessor stride/range')
        return [bytes(merged[offset+i*stride:offset+i*stride+size]) for i in range(a['count'])]
    def floats(raw,index):
        a=accessors[index];code,width=component[a['componentType']]
        values=struct.unpack('<'+code*dimensions[a['type']],raw)
        if a.get('normalized') and code!='f':
            maximum={5120:127,5121:255,5122:32767,5123:65535,5125:4294967295}[a['componentType']]
            return [max(-1,v/maximum) for v in values]
        return list(values)
    stats=[]
    for mesh in doc.get('meshes', []):
        for primitive in mesh.get('primitives', []):
            if primitive.get('mode',4)!=4:
                raise AssetError('Static LOD needs triangulated glTF primitives')
            attributes=primitive['attributes'];keys=sorted(attributes)
            if 'POSITION' not in attributes:
                raise AssetError('Static primitive needs POSITION')
            arrays={key:elements(attributes[key]) for key in keys}
            count=len(arrays['POSITION'])
            if any(len(array)!=count for array in arrays.values()):
                raise AssetError('glTF attributes differ in vertex count')
            if 'indices' in primitive:
                index_accessor=accessors[primitive['indices']]
                if index_accessor['componentType'] not in (5121,5123,5125) or index_accessor['type']!='SCALAR' or index_accessor.get('normalized'):
                    raise AssetError('glTF indices require unsigned non-normalized scalar accessors')
                old_indices=[int(floats(raw,primitive['indices'])[0]) for raw in elements(primitive['indices'])]
            else:
                old_indices=list(range(count))
            if not old_indices or len(old_indices)%3 or any(index<0 or index>=count for index in old_indices):
                raise AssetError('Invalid glTF triangle indices')
            # Weld only bit-identical complete vertices, retaining all UV/color/custom attributes.
            welded, representatives, remap={},[],[]
            for i in range(count):
                key=b''.join(arrays[k][i] for k in keys)
                if key not in welded:
                    welded[key]=len(representatives);representatives.append(i)
                remap.append(welded[key])
            vertices=bytearray()
            for i in representatives:
                pos=floats(arrays['POSITION'][i],attributes['POSITION'])
                normal=floats(arrays['NORMAL'][i],attributes['NORMAL']) if 'NORMAL' in arrays else [0,0,0]
                uv=floats(arrays['TEXCOORD_0'][i],attributes['TEXCOORD_0']) if 'TEXCOORD_0' in arrays else [0,0]
                if len(pos)!=3 or len(normal)!=3 or len(uv)!=2 or not all(math.isfinite(v) for v in pos+normal+uv):
                    raise AssetError('Invalid glTF POSITION/NORMAL/TEXCOORD_0')
                vertices.extend(struct.pack('<8f',*(pos+normal+uv)))
            indices=[remap[i] for i in old_indices]
            inp,out=scratch/'.primitive.bin',scratch/'.indices.bin'
            atomic(inp,struct.pack('<II',len(representatives),len(indices))+vertices+struct.pack('<%dI'%len(indices),*indices))
            report=json.loads(run([codec,'primitive',inp,out,settings['reduction'],int(settings['lock_border']),settings['error']]))
            data=out.read_bytes();n=struct.unpack_from('<I',data)[0]
            reduced=struct.unpack_from('<%dI'%n,data,4)
            inp.unlink();out.unlink()
            used=sorted(set(reduced));compact={old:i for i,old in enumerate(used)}
            def append_view(raw):
                merged.extend(b'\0'*(-len(merged)%4));offset=len(merged);merged.extend(raw)
                index=len(views);views.append({'buffer':0,'byteOffset':offset,'byteLength':len(raw)})
                return index
            for key in keys:
                a=dict(accessors[attributes[key]])
                raw=b''.join(arrays[key][representatives[i]] for i in used)
                a['bufferView']=append_view(raw);a['byteOffset']=0;a['count']=len(used)
                a.pop('min',None);a.pop('max',None)
                if key=='POSITION':
                    values=[floats(arrays[key][representatives[i]],attributes[key]) for i in used]
                    a['min']=[min(v[k] for v in values) for k in range(3)];a['max']=[max(v[k] for v in values) for k in range(3)]
                attributes[key]=len(accessors);accessors.append(a)
            raw=struct.pack('<%dI'%n,*[compact[i] for i in reduced])
            primitive['indices']=len(accessors)
            accessors.append({'bufferView':append_view(raw),'componentType':5125,'type':'SCALAR','count':n})
            stats.append(report)
    return stats


def compact_gltf(doc, merged):
    # Drop unused accessors and replaced image/geometry payloads before serializing.
    references=[]
    for mesh in doc.get('meshes', []):
        for primitive in mesh.get('primitives', []):
            for key in primitive.get('attributes', {}):references.append((primitive['attributes'],key))
            if 'indices' in primitive:references.append((primitive,'indices'))
            for target in primitive.get('targets', []):
                for key in target:references.append((target,key))
    for skin in doc.get('skins', []):
        if 'inverseBindMatrices' in skin:references.append((skin,'inverseBindMatrices'))
    for animation in doc.get('animations', []):
        for sampler in animation.get('samplers', []):
            references.extend([(sampler,'input'),(sampler,'output')])
    for node in doc.get('nodes', []):
        attrs=node.get('extensions',{}).get('EXT_mesh_gpu_instancing',{}).get('attributes',{})
        references.extend((attrs,k) for k in attrs)
    used=sorted({obj[key] for obj,key in references});mapping={old:new for new,old in enumerate(used)}
    for obj,key in references:obj[key]=mapping[obj[key]]
    doc['accessors']=[doc.get('accessors',[])[i] for i in used]
    view_refs=[]
    def visit(value):
        if isinstance(value,dict):
            for key,child in value.items():
                if key=='bufferView' and isinstance(child,int):view_refs.append((value,key))
                else:visit(child)
        elif isinstance(value,list):
            for child in value:visit(child)
    visit(doc)
    used=sorted({obj[key] for obj,key in view_refs});mapping={old:new for new,old in enumerate(used)}
    compact=bytearray();views=[]
    for old in used:
        view=dict(doc['bufferViews'][old]);start=view.get('byteOffset',0);length=view['byteLength']
        compact.extend(b'\0'*(-len(compact)%4));view['byteOffset']=len(compact);view['buffer']=0
        compact.extend(merged[start:start+length]);views.append(view)
    for obj,key in view_refs:obj[key]=mapping[obj[key]]
    doc['bufferViews']=views
    return compact


def cook_gltf(db, source, output, scratch, codec, settings):
    data = source.read_bytes()
    binary = None
    if data[:4] == b'glTF':
        if len(data) < 20 or struct.unpack_from('<II', data, 4) != (2, len(data)):
            raise AssetError('Invalid GLB version/length')
        offset, doc = 12, None
        while offset + 8 <= len(data):
            size, kind = struct.unpack_from('<II', data, offset)
            if size % 4 or offset + 8 + size > len(data):
                raise AssetError('Invalid GLB chunk')
            block = data[offset+8:offset+8+size]
            if kind == 0x4e4f534a:
                doc = json.loads(block)
            elif kind == 0x004e4942:
                binary = block
            offset += 8 + size
        if offset != len(data) or doc is None:
            raise AssetError('Invalid GLB chunks')
    else:
        doc = json.loads(data)
    if doc.get('asset', {}).get('version') != '2.0':
        raise AssetError('Only glTF 2.0 is supported')
    if doc.get('extensionsRequired'):
        raise AssetError('Required glTF extensions need an explicit adapter: ' + str(doc['extensionsRequired']))
    def uri_bytes(uri):
        if uri.startswith('data:'):
            header, raw = uri.split(',', 1)
            if not header.endswith(';base64'):
                raise AssetError('Only base64 data URIs supported')
            return base64.b64decode(raw, validate=True)
        path = (source.parent / urllib.parse.unquote(uri)).resolve()
        db.asset_path(path)
        return path.read_bytes()
    buffers = []
    merged = bytearray()
    offsets = []
    for buffer in doc.get('buffers', []):
        raw = uri_bytes(buffer['uri']) if 'uri' in buffer else binary
        if raw is None or buffer['byteLength'] > len(raw):
            raise AssetError('Missing/truncated glTF buffer')
        while len(merged) % 4:
            merged.append(0)
        offsets.append(len(merged))
        raw = raw[:buffer['byteLength']]
        buffers.append(raw)
        merged.extend(raw)
    views = doc.setdefault('bufferViews', [])
    # Capture original image bytes before remapping buffer views.
    images = []
    for image in doc.get('images', []):
        if 'uri' in image:
            images.append(uri_bytes(image['uri']))
        else:
            view = views[image['bufferView']]
            start = view.get('byteOffset', 0)
            raw = buffers[view['buffer']][start:start+view['byteLength']]
            if len(raw) != view['byteLength']:
                raise AssetError('Truncated glTF embedded image')
            images.append(raw)
    # Repack views, excluding replaced image payloads. Retaining the old BIN would
    # keep full-resolution embedded originals in every supposedly reduced build.
    image_views = {image['bufferView'] for image in doc.get('images', []) if 'bufferView' in image}
    accessor_views = {a['bufferView'] for a in doc.get('accessors', []) if 'bufferView' in a}
    for accessor in doc.get('accessors', []):
        for part in ('indices', 'values'):
            if part in accessor.get('sparse', {}):
                accessor_views.add(accessor['sparse'][part]['bufferView'])
    merged = bytearray()
    for i, view in enumerate(views):
        old = view['buffer']
        start, length = view.get('byteOffset', 0), view['byteLength']
        if start + length > len(buffers[old]):
            raise AssetError('glTF bufferView exceeds buffer')
        while len(merged) % 4:
            merged.append(0)
        view['byteOffset'] = len(merged)
        view['buffer'] = 0
        if i not in image_views or i in accessor_views:
            merged.extend(buffers[old][start:start+length])
        else:
            # This old view has no remaining consumers after image replacement.
            view['byteLength'] = 0
    normal_images,linear_images,color_images = set(),set(),set()
    for material in doc.get('materials', []):
        if 'normalTexture' in material:
            texture = doc.get('textures', [])[material['normalTexture']['index']]
            normal_images.add(texture.get('source'))
    for material in doc.get('materials', []):
        pbr=material.get('pbrMetallicRoughness',{})
        for binding,group in ((material.get('occlusionTexture'),linear_images),(pbr.get('metallicRoughnessTexture'),linear_images),
                              (pbr.get('baseColorTexture'),color_images),(material.get('emissiveTexture'),color_images)):
            if binding:
                group.add(doc.get('textures',[])[binding['index']].get('source'))
    if normal_images & (linear_images|color_images) or linear_images & color_images:
        raise AssetError('One glTF image has conflicting normal/data/color roles; use separate images for these bindings')
    for i, raw in enumerate(images):
        image_source = scratch / ('image%d.input' % i)
        image_target = scratch / ('image%d.png' % i)
        atomic(image_source, raw)
        run([codec, 'texture', image_source, image_target, settings['max_resolution'],
             'normal' if i in normal_images else ('linear' if i in linear_images else ('srgb' if i in color_images else settings['color_space'])), 0])
        cooked = image_target.read_bytes()
        while len(merged) % 4:
            merged.append(0)
        offset = len(merged)
        merged.extend(cooked)
        image = doc['images'][i]
        image.pop('uri', None)
        image['mimeType'] = 'image/png'
        image['bufferView'] = len(views)
        views.append({'buffer': 0, 'byteOffset': offset, 'byteLength': len(cooked)})
        image_source.unlink(); image_target.unlink()
    simplification = simplify_gltf(doc, merged, codec, scratch, settings) if settings['reduction'] else []
    merged = compact_gltf(doc, merged)
    doc['buffers'] = [{'byteLength': len(merged)}]
    text = canonical(doc).encode('utf-8')
    text += b' ' * (-len(text) % 4)
    merged += b'\0' * (-len(merged) % 4)
    total = 12 + 8 + len(text) + 8 + len(merged)
    atomic(output, b'glTF' + struct.pack('<II', 2, total) + struct.pack('<II', len(text), 0x4e4f534a) + text +
           struct.pack('<II', len(merged), 0x004e4942) + merged)
    return {'version': 1, 'meshes': len(doc.get('meshes', [])), 'nodes': len(doc.get('nodes', [])),
            'skins': len(doc.get('skins', [])), 'animations': len(doc.get('animations', [])), 'images': len(images), 'simplification': simplification}


def cook_one(db, name, profile, codec, adapter, codec_identity, adapter_identity, force=False):
    check_cancel()
    started = time.monotonic()
    meta = db.entries[name]
    key = db.key(name, profile, codec_identity, adapter_identity)
    pointer = db.root / 'Library/cache' / (key + '.json')
    artifact = key
    if pointer.exists():
        try:
            candidate = load_json(pointer)['artifact']
            import re
            if re.fullmatch(key+r'(?:-[0-9a-f]{32})?', candidate):
                artifact = candidate
        except (AssetError, OSError, TypeError, KeyError):
            pass
    destination = db.root / 'Library' / 'artifacts' / artifact
    result_file = destination / 'result.json'
    if result_file.exists() and not force:
        try:
            result = load_json(result_file)
            outputs = result.get('outputs', {})
            valid = (result.get('key') == key and result.get('id') == meta['id'] and result.get('source') == name
                     and result.get('profile') == profile and result.get('version')==VERSION and result.get('type')==meta['type']
                     and result.get('artifact',key)==artifact and result.get('settings')==db.settings(name,profile)
                     and isinstance(outputs, dict) and outputs
                     and result.get('main') in outputs)
            valid = valid and all(Path(f).name == f and f not in ('.', '..')
                                  and (destination / f).is_file() and not (destination / f).is_symlink()
                                  and digest(destination / f) == h for f, h in outputs.items())
            if valid:
                return dict(result, cached=True, milliseconds=(time.monotonic()-started)*1000)
        except (AssetError, OSError, TypeError, KeyError):
            pass  # Corrupt/incomplete cache entries are reconstructed from preserved originals.
    if destination.exists():
        artifact = key + '-' + uuid.uuid4().hex
        destination = db.root / 'Library/artifacts' / artifact
    source = db.root / name
    meta, settings = db.entries[name], db.settings(name, profile)
    scratch = Path(tempfile.mkdtemp(prefix='.job-', dir=db.root / 'Library'))
    try:
        extension = source.suffix.lower()
        warnings = []
        output = scratch / ('asset' + extension)
        if meta['type'] == 'texture':
            input_image = source
            if extension in ('.ase', '.aseprite'):
                input_image = aseprite(source, scratch)
                warnings.append('Aseprite: flat RGBA normal-blend layers; whole timeline imported, tags/slices not mapped')
            if extension == '.hdr':
                if settings['normal_map']:
                    raise AssetError('HDR cannot be a normal map')
                if settings['compression'] == 'png':
                    raise AssetError('HDR requires auto/RGBE compression; refusing an implicit HDR -> LDR conversion')
                (scratch/'texture.json').write_text(run([codec, 'hdr', source, output, settings['max_resolution']]), 'utf-8')
                os.replace(Path(str(output)+'.thumbnail.png'), scratch/'thumbnail.png')
                warnings.append('HDR remains linear RGBE; IBL mip/prefilter chain is generated by the existing runtime')
            else:
                if settings['compression'] == 'rgbe':
                    raise AssetError('RGBE target compression is only valid for HDR textures')
                output = scratch / 'asset.png'
                report = run([codec, 'texture', input_image, output, settings['max_resolution'],
                              'normal' if settings['normal_map'] else settings['color_space'],
                              int(settings['mipmaps'])])
                side = db.root / (name + '.zimport')
                legacy = side.read_text('utf-8') if side.exists() else ''
                lines = [line for line in legacy.splitlines() if not line.startswith('mipmaps ')]
                lines.append('mipmaps %d' % settings['mipmaps'])
                atomic(scratch / 'texture.zimport', '\n'.join(lines) + '\n')
                (scratch / 'texture.json').write_text(report, 'utf-8')
                run([codec, 'texture', output, scratch/'thumbnail.png', 128, 'normal' if settings['normal_map'] else settings['color_space'], 0])
                if extension == '.psd':
                    warnings.append('PSD: flattened composite only, RGB/8-bit raw or RLE; no editable layers/effects')
                if extension in ('.ase', '.aseprite'):
                    # Cook every animation frame with identical profile settings.
                    for frame in sorted(scratch.glob('frame*.png')):
                        run([codec, 'texture', frame, scratch / ('cooked-' + frame.name), settings['max_resolution'],
                             'normal' if settings['normal_map'] else settings['color_space'], int(settings['mipmaps'])])
                    anim = load_json(scratch / 'animation.json')
                    anim['frames'] = ['cooked-' + f for f in anim['frames']]
                    write_json(scratch / 'animation.json', anim)
                    for frame in scratch.glob('frame*.png'):
                        frame.unlink()
                    dimensions = json.loads(run([codec, 'sheet', scratch / 'sheet.png'] +
                                                [scratch / f for f in anim['frames']]))
                    tick = functools.reduce(math.gcd,anim['durations_ms'])
                    if tick <= 0 or sum(d//tick for d in anim['durations_ms']) > 256:
                        raise AssetError('Aseprite durations need positive GCD and <=256 expanded runtime frames')
                    frames = [str(i) for i, duration in enumerate(anim['durations_ms']) for _ in range(duration//tick)]
                    logical_sheet = name + '.sheet.png'
                    atomic(scratch / 'clip.zanim', 'ZANIM 1\ntexture "' + logical_sheet +
                           '"\ngrid %d %d\nfps %g\nloop 1\nframes %s\n' %
                           (dimensions['columns'], dimensions['rows'], 1000/tick, ' '.join(frames)))

        elif extension in ('.gltf', '.glb'):
            output = scratch / 'asset.glb'
            write_json(scratch / 'model.json', cook_gltf(db, source, output, scratch, codec, settings))
            for i,lod in enumerate(settings['lods']):
                lod_settings=dict(settings,reduction=lod['reduction'])
                write_json(scratch/('lod%d.json'%(i+1)),cook_gltf(db,source,scratch/('lod%d.glb'%(i+1)),scratch,codec,lod_settings))
        elif extension == '.obj':
            report = run([codec, 'mesh', source, output, settings['reduction'], int(settings['lock_border']), settings['error']])
            (scratch / 'mesh.json').write_text(report, 'utf-8')
            for i, lod in enumerate(settings['lods']):
                lodfile = scratch / ('lod%d.obj' % (i+1))
                lodreport = run([codec, 'mesh', source, lodfile, lod['reduction'], int(settings['lock_border']), settings['error']])
                (scratch / ('lod%d.json' % (i+1))).write_text(lodreport, 'utf-8')
            if settings['lods']:
                write_json(scratch / 'lods.json', {'version': 1, 'levels': settings['lods']})
        elif extension in ('.fbx', '.usd', '.usda', '.usdc', '.usdz'):
            if not adapter:
                raise AssetError('FBX/USD requires --blender /path/to/blender (4.2 LTS); source retained: ' + name)
            output = scratch / 'asset.glb'
            run([adapter, '--background', '--factory-startup', '--python', Path(__file__).with_name('blender_adapter.py'),
                 '--', source, output])
            converted = scratch / 'converted.glb'
            os.replace(output, converted)
            write_json(scratch / 'model.json', cook_gltf(db, converted, output, scratch, codec, settings))
            for i,lod in enumerate(settings['lods']):
                lod_settings=dict(settings,reduction=lod['reduction'])
                write_json(scratch/('lod%d.json'%(i+1)),cook_gltf(db,converted,scratch/('lod%d.glb'%(i+1)),scratch,codec,lod_settings))
            converted.unlink()
            warnings.append('Blender scene adapter: glTF PBR/skin/animation subset; constraints baked by exporter, unsupported source semantics may be lost')
        elif meta['type'] == 'audio' and extension == '.flac':
            output = scratch / 'asset.wav'
            (scratch / 'audio.json').write_text(run([codec, 'flac', source, output]), 'utf-8')
        else:
            if settings['reduction'] or settings['lods']:
                raise AssetError('Mesh reduction requires a supported static model: ' + name)
            shutil.copyfile(source, output)
            if extension == '.gltf':
                load_json(source)  # glTF external buffer/image dependencies validated by scan.
            if extension == '.wav':
                with wave.open(str(source), 'rb') as wav:
                    if wav.getnchannels() not in (1, 2) or wav.getsampwidth() not in (1, 2):
                        raise AssetError('Runtime WAV requires PCM8/16 mono/stereo')
        check_cancel()
        for dependency in db.closure(name):
            if digest(db.root / dependency) != db.snapshots[dependency]:
                raise AssetError('Source changed during cooking; retry: ' + dependency)
            side = db.root / (dependency + '.zimport')
            current = [digest(db.root / (dependency + '.zmeta')), digest(side) if side.exists() else None]
            if current != db.side_snapshots[dependency]:
                raise AssetError('Import sidecar changed during cooking; retry: ' + dependency)
        outputs = {p.name: digest(p) for p in sorted(scratch.iterdir()) if p.is_file()}
        result = {'version': VERSION, 'id': meta['id'], 'type': meta['type'], 'source': name,
                  'source_bytes': source.stat().st_size, 'profile': profile, 'settings': settings,
                  'key': key, 'artifact': artifact, 'main': output.name, 'outputs': outputs,
                  'output_bytes': sum(p.stat().st_size for p in scratch.iterdir() if p.is_file()),
                  'dependencies': meta['dependencies'], 'warnings': warnings}
        write_json(scratch / 'result.json', result)
        # An immutable directory + atomic pointer avoids a rename-away gap while
        # old editor/runtime generations still refer to their previous artifact.
        os.replace(scratch, destination)
        write_json(pointer, {'version': VERSION, 'artifact': artifact})
        return dict(result, cached=False, milliseconds=(time.monotonic()-started)*1000)
    finally:
        if scratch.exists():
            shutil.rmtree(scratch)


def discover_adapter_dependencies(db, adapter, identity):
    if not adapter:
        return
    for name in sorted(db.entries):
        if Path(name).suffix.lower() not in ('.fbx', '.usd', '.usda', '.usdc', '.usdz'):
            continue
        check_cancel()
        key = hashlib.sha256(canonical([db.snapshots[name], identity]).encode()).hexdigest()
        receipt = db.root / 'Library/adapter-dependencies' / (key + '.json')
        dependencies = None
        if receipt.exists():
            try:
                stored = load_json(receipt)
                if all(n in db.snapshots and db.snapshots[n] == h for n,h in stored.items()):
                    dependencies = list(stored)
            except (AssetError, OSError, TypeError, AttributeError):
                pass
        if dependencies is None:
            scratch = Path(tempfile.mkdtemp(prefix='.job-probe-', dir=db.root/'Library'))
            try:
                target = scratch/'probe.glb'
                run([adapter, '--background', '--factory-startup', '--python',
                     Path(__file__).with_name('blender_adapter.py'), '--', db.root/name, target])
                paths = load_json(target.with_suffix('.dependencies.json'))
                dependencies = sorted({db.resolve(db.asset_path(path)) for path in paths})
                write_json(receipt, {n: db.snapshots[n] for n in dependencies})
            finally:
                shutil.rmtree(scratch)
        db.entries[name]['dependencies'] = sorted(set(db.entries[name]['dependencies']) | set(dependencies))


def import_project(root, profile, codec, adapter=None, jobs=1, force=False):
    root = Path(root).resolve()
    with project_lock(root):
        db = Database(root).scan()
        (root / 'Library' / 'artifacts').mkdir(parents=True, exist_ok=True)
        codec = Path(codec).resolve()
        if not codec.is_file():
            raise AssetError('Missing native asset codec: ' + str(codec))
        identity = [digest(codec), digest(Path(__file__))]
        adapter_id = [run([adapter, '--version']), digest(Path(__file__).with_name('blender_adapter.py'))] if adapter else None
        discover_adapter_dependencies(db, adapter, adapter_id)
        futures, results, errors = {}, {}, []
        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            for name in db.entries:
                futures[pool.submit(cook_one, db, name, profile, codec, adapter, identity, adapter_id, force)] = name
            for future in concurrent.futures.as_completed(futures):
                name = futures[future]
                try:
                    results[name] = future.result()
                    print(('%s %s' % ('cache' if results[name]['cached'] else 'import', name)), flush=True)
                except Exception as e:
                    errors.append('%s: %s' % (name, e))
        if errors:
            raise AssetError('\n'.join(errors))
        check_cancel()
        # Do not publish a generation based on sources/settings edited while workers ran.
        for name in db.entries:
            check_cancel()
            if digest(root / name) != db.snapshots[name]:
                raise AssetError('Source changed during import; retry: ' + name)
            importside = root / (name + '.zimport')
            current_side = [digest(root / (name+'.zmeta')), digest(importside) if importside.exists() else None]
            if current_side != db.side_snapshots[name]:
                raise AssetError('Import sidecar changed during import; retry: ' + name)
            diskmeta = load_json(root / (name + '.zmeta'))
            original = dict(db.entries[name]); original.pop('dependencies', None)
            diskmeta.pop('dependencies', None)
            if diskmeta != original:
                raise AssetError('Import settings changed during import; retry: ' + name)
        index = {'version': VERSION, 'profile': profile, 'assets': results,
                 'source_snapshot': {n: [db.snapshots[n]] + db.side_snapshots[n] for n in db.entries},
                 'registry': {name: {'id': m['id'], 'type': m['type'], 'dependencies': m['dependencies']}
                              for name, m in db.entries.items()}}
        check_cancel()
        manifest = db.manifest(results)
        # One index publication controls all artifacts of this profile.
        write_json(root / 'Library' / ('index-' + profile + '.json'), index)
        atomic(root / 'Assets' / '.zassets', manifest)
        return index


def export_project(root, profile, destination, roots=None):
    root, destination = Path(root).resolve(), Path(destination).resolve()
    if destination == root or destination == root / 'Assets' or root / 'Assets' in destination.parents:
        raise AssetError('Export destination must be outside source Assets')
    with project_lock(root):
        index = load_json(root / 'Library' / ('index-' + profile + '.json'))
        db = Database(root).scan()
        current = {n: [db.snapshots[n]] + db.side_snapshots[n] for n in db.entries}
        if current != index.get('source_snapshot'):
            raise AssetError('Sources/settings changed since import; import this profile again before exporting')
        destination.mkdir(parents=True, exist_ok=True)
        included = set(index['assets']) if not roots else {name for ref in roots for name in db.closure(db.resolve(ref))}
        for name, result in index['assets'].items():
            if name not in included:
                continue
            check_cancel()
            src = root / 'Library' / 'artifacts' / result.get('artifact', result['key'])
            if digest(src / result['main']) != result['outputs'][result['main']]:
                raise AssetError('Corrupt cache artifact: ' + name)
            logical = name + '.glb' if result['main'].endswith('.glb') and not name.lower().endswith(('.glb', '.gltf')) else name
            output = destination / logical
            output.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(src / result['main'], output)
            side = root / (name + '.zimport')
            if side.exists():
                shutil.copyfile(side, Path(str(output) + '.zimport'))
            if 'clip.zanim' in result['outputs']:
                shutil.copyfile(src / 'clip.zanim', Path(str(output) + '.zanim'))
                shutil.copyfile(src / 'sheet.png', Path(str(output) + '.sheet.png'))
            if 'texture.zimport' in result['outputs']:
                shutil.copyfile(src/'texture.zimport', Path(str(output)+'.zimport'))
                for artifact in result['outputs']:
                    if artifact.startswith('asset.png.mip'):
                        shutil.copyfile(src/artifact, Path(str(output)+artifact[len('asset.png'):]))
            # Imported LODs are normal Assets paths for the existing runtime selector.

            # Additional model LODs use paths in the normal Assets tree for runtime LOD.
            for i, lod in enumerate(result['settings']['lods']):
                ext = '.glb' if result['main'].endswith('.glb') else '.obj'
                shutil.copyfile(src / ('lod%d' % (i+1) + ext), destination / (name + '.lod%d' % (i+1) + ext))
        atomic(destination / 'Assets' / '.zassets', db.manifest({name: value for name, value in index['assets'].items() if name in included}, exported=True))


def edit_settings(root, names, patch, profile=None):
    with project_lock(Path(root).resolve()):
        db = Database(root).scan()
        changes = []
        for ref in names:
            name = db.resolve(ref)
            meta = dict(db.entries[name]); meta.pop('dependencies', None)
            section = meta.setdefault('profiles', {}).setdefault(profile, {}) if profile else meta.setdefault('settings', {})
            section.update(patch)
            db.entries[name] = meta
            db.settings(name, profile or 'desktop')
            changes.append((Path(root) / (name + '.zmeta'), meta))
        # All entries validated before any file is changed; rollback IO failures.
        backups = [(p, p.read_bytes()) for p, _ in changes]
        try:
            for p, meta in changes:
                write_json(p, meta)
        except BaseException:
            for p, data in backups:
                atomic(p, data)
            raise


def preview_source(root, reference, codec, resolution, mode):
    root = Path(root).resolve()
    with project_lock(root):
        db = Database(root).scan()
        name = db.resolve(reference, 'texture')
        if Path(name).suffix.lower() != '.png':
            raise AssetError('In-place source reduction is supported for PNG only; other originals remain unchanged')
        aid = db.entries[name]['id']
        target = root / 'Library/source-previews' / aid / 'preview.png'
        target.parent.mkdir(parents=True, exist_ok=True)
        stats = json.loads(run([Path(codec).resolve(), 'texture', root/name, target, resolution, mode, 0]))
        receipt = {'version': 1, 'source': name, 'id': aid, 'source_hash': db.snapshots[name],
                   'preview': target.relative_to(root).as_posix(), 'preview_hash': digest(target), 'stats': stats,
                   'source_bytes': (root/name).stat().st_size, 'preview_bytes': target.stat().st_size}
        write_json(target.with_suffix('.json'), receipt)
        return receipt


def apply_source(root, receipt_path):
    root = Path(root).resolve()
    with project_lock(root):
        receipt_path = Path(receipt_path)
        if not receipt_path.is_absolute():
            receipt_path = root / receipt_path
        receipt_path = receipt_path.resolve()
        receipt_path.relative_to(root / 'Library/source-previews')
        receipt = load_json(receipt_path)
        db = Database(root).scan()
        name = db.resolve(receipt['source'], 'texture')
        if Path(name).suffix.lower() != '.png' or db.entries[name]['id'] != receipt['id']:
            raise AssetError('Source preview ID/type mismatch')
        source = root / name
        preview = (root / receipt['preview']).resolve()
        preview.relative_to(root / 'Library/source-previews')
        if digest(source) != receipt['source_hash'] or digest(preview) != receipt['preview_hash']:
            raise AssetError('Source or preview changed; generate a new preview before applying')
        backup = root / 'SourceBackups' / receipt['id'] / (receipt['source_hash'] + '.png')
        original = source.read_bytes()
        if backup.exists() and digest(backup) != receipt['source_hash']:
            raise AssetError('Source backup is corrupt; source was not modified')
        if not backup.exists():
            atomic(backup, original)
        atomic(source, preview.read_bytes())
        return backup.relative_to(root).as_posix()


def inspect_settings(root, reference, profile):
    root = Path(root).resolve()
    with project_lock(root):
        db = Database(root).scan()
        settings = db.settings(db.resolve(reference), profile)
        rows = ['ZIMPORTINFO 1', '%d %d %d %d %g %d %g %d' %
                (settings['max_resolution'],settings['color_space']=='linear',settings['normal_map'],settings['mipmaps'],
                 settings['reduction'],settings['lock_border'],settings['error'],len(settings['lods']))]
        rows += ['%g %g' % (lod['reduction'],lod['distance']) for lod in settings['lods']]
        atomic(root/'Library/import-inspect.txt','\n'.join(rows)+'\n')


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--project', required=True)
    parser.add_argument('--cancel-file')
    sub = parser.add_subparsers(dest='command', required=True)
    imp = sub.add_parser('import')
    imp.add_argument('--profile', choices=PROFILES, default='desktop')
    imp.add_argument('--codec', required=True)
    imp.add_argument('--blender')
    imp.add_argument('--jobs', type=int, default=min(4, os.cpu_count() or 1))
    imp.add_argument('--force', action='store_true')
    exp = sub.add_parser('export')
    exp.add_argument('--profile', choices=PROFILES, default='desktop')
    exp.add_argument('--destination', required=True)
    exp.add_argument('--root', action='append', default=[])
    settings = sub.add_parser('settings')
    settings.add_argument('assets', nargs='+')
    settings.add_argument('--profile', choices=PROFILES)
    settings.add_argument('--json', required=True)
    inspect = sub.add_parser('inspect')
    inspect.add_argument('asset')
    inspect.add_argument('--profile', choices=PROFILES, default='desktop')
    preview = sub.add_parser('preview-source')
    preview.add_argument('asset')
    preview.add_argument('--codec', required=True)
    preview.add_argument('--max-resolution', type=int, required=True)
    preview.add_argument('--mode', choices=('srgb', 'linear', 'normal'), default='srgb')
    apply = sub.add_parser('apply-source')
    apply.add_argument('receipt')
    browser = sub.add_parser('browser')
    browser.add_argument('action', choices=('list','move','delete','tags','duplicate','copy-in','template','create','history-undo','history-redo'))
    browser.add_argument('source', nargs='?', default='')
    browser.add_argument('--destination', default='')
    browser.add_argument('--tags', default='')
    sub.add_parser('scan')
    args = parser.parse_args(argv)
    global CANCEL_FILE
    CANCEL_FILE = args.cancel_file
    try:
        if args.command == 'browser':
            from browser import operate
            operate(args.project,args.action,args.source,args.destination,args.tags)
        elif args.command == 'import':
            if not 1 <= args.jobs <= 64:
                raise AssetError('--jobs must be 1..64')
            index = import_project(args.project, args.profile, args.codec, args.blender, args.jobs, args.force)
            summary = {'assets': len(index['assets']), 'cache_hits': sum(v['cached'] for v in index['assets'].values()),
                       'source_bytes': sum(v['source_bytes'] for v in index['assets'].values()),
                       'cooked_bytes': sum(v['output_bytes'] for v in index['assets'].values())}
            print(canonical(summary))
        elif args.command == 'export':
            export_project(args.project, args.profile, args.destination, args.root)
        elif args.command == 'inspect':
            inspect_settings(args.project,args.asset,args.profile)
        elif args.command == 'preview-source':
            print(canonical(preview_source(args.project, args.asset, args.codec, args.max_resolution, args.mode)))
        elif args.command == 'apply-source':
            print('Source replaced; backup: ' + apply_source(args.project, args.receipt))
        elif args.command == 'settings':
            edit_settings(args.project, args.assets, json.loads(args.json), args.profile)
        else:
            with project_lock(Path(args.project).resolve()):
                db = Database(args.project).scan()
                if not (db.root/'Assets/.zassets').exists():
                    atomic(db.root / 'Assets' / '.zassets', db.manifest())
                print(canonical({'assets': len(db.entries), 'types': TYPES}))
        return 0
    except (AssetError, OSError, ValueError, TypeError, KeyError, IndexError, struct.error, wave.Error) as e:
        print('Asset import error: ' + str(e), file=sys.stderr)
        return 1


if __name__ == '__main__':
    signal.signal(signal.SIGINT, lambda *_: CANCEL.set())
    signal.signal(signal.SIGTERM, lambda *_: CANCEL.set())
    sys.exit(main())
