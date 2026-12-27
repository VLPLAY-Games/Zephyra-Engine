#!/usr/bin/env python3
"""Content operations. Shares the cooker's writer lock; journaled, recoverable file edits."""
import argparse
import io
import struct
import wave
import zlib
import json
from pathlib import Path
import re
import shutil
import sys
import uuid
import urllib.parse
from pipeline import Database, AssetError, TYPES, TEXT_FORMATS, atomic, write_json, load_json, project_lock, recover_content_transaction as recover, EXTENSIONS, digest


def native_rewrite(text, ext, mapping):
    out = []
    for line in text.splitlines(keepends=True):
        words = re.findall(r'"([^"\r\n]*)"|([^\s"]+)', line)
        values = [a or b for a,b in words]
        if not values or ext == '.zloc':
            out.append(line); continue
        field = values[0]
        if field in ('name','var') or (ext in ('.zscene','.zprefab','.zactor') and field in
                ('entity','name','tag','scene','uiinput','uistyle','camrig','camrig3','exposed','joint','meshanim')):
            out.append(line); continue
        if ext == '.zgraph' and field != 'parent' and (len(values)<3 or field!='node' or values[2] not in
                ('play_sound','play_music','play_animation','spawn_prefab','load_scene','lut_set')):
            out.append(line); continue
        # Only known asset tokens. UI's first quoted token is display text.
        quoted_index = 0
        def replace(m):
            nonlocal quoted_index
            quoted = m.group(1) is not None
            value = m.group(1) if quoted else m.group(2)
            if quoted:
                quoted_index += 1
            if ext == '.zgraph' and quoted_index > 1: return m.group(0)
            if ext in ('.zscene','.zprefab','.zactor'):
                if field == 'ui' and quoted and quoted_index == 1: return m.group(0)
                if field in ('spriteatlas','spriteskeleton') and quoted_index > 1: return m.group(0)
                if field == 'ai' and quoted_index > 2: return m.group(0)
            new = mapping.get(value, value)
            # Runtime-generated aliases carry the source name as a prefix.
            if new == value:
                for old, dest in mapping.items():
                    if value.startswith(old + '.') and re.fullmatch(r'\.(?:sheet\.png|zanim|lod[123]\.(?:obj|glb))', value[len(old):]):
                        new = dest + value[len(old):]; break
            return '"'+new+'"' if quoted else new
        out.append(re.sub(r'"([^"\r\n]*)"|([^\s"]+)', replace, line))
    return ''.join(out)


def rewrite_file(db, name, new_name, mapping):
    p = db.root/name
    ext = p.suffix.lower()
    if ext == '.zaudioevent':
        def clip(m):
            value=m[1]
            if value.startswith(('Assets/','asset:')): return 'clip "'+mapping.get(value,value)+'"'
            old=(p.parent/value).resolve().relative_to(db.root).as_posix()
            import os
            dest=mapping.get(old,old)
            return 'clip "'+Path(os.path.relpath(db.root/dest,(db.root/new_name).parent)).as_posix()+'"'
        return re.sub(r'clip\s+"([^"\r\n]+)"',clip,p.read_text('utf-8')).encode()
    if ext in TEXT_FORMATS or ext in ('.glsl','.vert','.frag'):
        return native_rewrite(p.read_text('utf-8'),ext,mapping).encode('utf-8')
    def relative(uri):
        old = (p.parent/urllib.parse.unquote(uri)).resolve().relative_to(db.root).as_posix()
        dest = mapping.get(old,old)
        import os
        return Path(os.path.relpath(db.root/dest,(db.root/new_name).parent)).as_posix()
    if ext == '.gltf':
        doc=load_json(p)
        for block in ('buffers','images'):
            for obj in doc.get(block,[]):
                if obj.get('uri') and not obj['uri'].startswith('data:'):
                    obj['uri']=urllib.parse.quote(relative(obj['uri']),safe='/.-_')
        return (json.dumps(doc,ensure_ascii=False,indent=2)+'\n').encode()
    if ext in ('.obj','.mtl'):
        lines=[]
        for line in p.read_text('utf-8').splitlines(keepends=True):
            if line.startswith(('mtllib ','map_Kd ','map_Ks ','map_Bump ','bump ','map_d ')):
                key,uri=line.strip().split(None,1)
                line=key+' '+relative(uri)+'\n'
            lines.append(line)
        return ''.join(lines).encode()
    if ext in ('.usd','.usda') and p.read_bytes().startswith(b'#usda'):
        return re.sub(r'@([^@]+)@',lambda m:'@'+relative(m[1])+'@',p.read_text('utf-8')).encode()
    # Opaque resources can contain importer-specific relative paths. Refuse silently broken moves.
    if ext in ('.fbx','.usd','.usdc','.usdz','.glb') and (db.entries[name]['dependencies'] or any(n in mapping for n in db.entries[name]['dependencies'])):
        raise AssetError('Opaque resource has dependencies; convert to glTF or use explicit stable IDs before moving: '+name)
    if any(dep in mapping for dep in db.entries[name]['dependencies']):
        raise AssetError('Cannot rewrite embedded references in this format: '+name)
    return p.read_bytes()


def snapshot(db):
    expected={}
    for name in db.entries:
        expected[name]=db.snapshots[name]
        expected[name+'.zmeta']=db.side_snapshots[name][0]
        expected[name+'.zimport']=db.side_snapshots[name][1]
    for path in list(db.root.glob('*.zproject'))+[db.root/'Assets/.zassets']:
        expected[path.relative_to(db.root).as_posix()]=digest(path) if path.exists() else None
    return expected


def transaction(root, updates, expected=None, record_history=True):
    updates=dict(updates)
    # Metadata created for new files must be part of the journal, including failed validation.
    for name,data in list(updates.items()):
        if data is not None and name.startswith('Assets/') and not name.endswith(('.zmeta','.zimport')) and not (root/(name+'.zmeta')).exists() and name+'.zmeta' not in updates:
            updates[name+'.zmeta']=json.dumps({'version':1,'id':uuid.uuid4().hex,'type':EXTENSIONS.get(Path(name).suffix.lower(),'data'),'settings':{},'profiles':{}}).encode()
    updates['Assets/.zassets']=None
    journal=root/'Library/content-transaction'
    journal.mkdir(parents=True,exist_ok=False)
    files=sorted(updates)
    try:
        for i,name in enumerate(files):
            if (root/name).exists():
                shutil.copyfile(root/name,journal/str(i))
                if expected is not None and digest(journal/str(i))!=expected.get(name):
                    raise AssetError('File changed outside the editor; refresh and retry: '+name)
            elif expected is not None and expected.get(name) is not None:
                raise AssetError('File disappeared outside the editor: '+name)
        write_json(journal/'journal.json',{'files':files,'committed':False})
        for name,data in updates.items():
            p=root/name
            if data is None:
                if p.exists(): p.unlink()
            else: atomic(p,data)
        # Validate all references before committing. IDs and legacy paths must still resolve.
        db=Database(root).scan()
        atomic(root/'Assets/.zassets',db.manifest())
        history_bytes=sum((journal/str(i)).stat().st_size if (journal/str(i)).is_file() else 0 for i in range(len(files)))
        history_bytes+=sum((root/name).stat().st_size if (root/name).is_file() else 0 for name in files)
        history_barrier=record_history and history_bytes>256*1024*1024
        if history_barrier: record_history=False
        if record_history:
            revision=uuid.uuid4().hex
            history=root/'Library/content-history'/revision
            history.mkdir(parents=True)
            records=[]
            for i,name in enumerate(files):
                before=journal/str(i); after=root/name
                row={'path':name,'before':None,'after':None}
                for side,path in (('before',before),('after',after)):
                    if path.is_file():
                        blob=f'{i}-{side}'
                        shutil.copyfile(path,history/blob)
                        row[side]={'blob':blob,'hash':digest(history/blob)}
                records.append(row)
            write_json(history/'revision.json',{'version':1,'files':records})
        write_json(journal/'journal.json',{'files':files,'committed':True})
        if record_history:
            print('CONTENT_HISTORY '+revision,flush=True)
            try:
                archives=sorted((root/'Library/content-history').iterdir(),key=lambda p:p.stat().st_mtime,reverse=True)
                total=0
                for archive in archives:
                    total+=sum(p.stat().st_size for p in archive.rglob('*') if p.is_file())
                    if total>256*1024*1024 and archive!=history: shutil.rmtree(archive)
            except OSError: pass  # Retention failure cannot turn an already committed edit into a failed edit.
        if history_barrier: print('CONTENT_HISTORY_BARRIER Operation exceeds the 256 MiB Undo budget',flush=True)
    except BaseException:
        if (journal/'journal.json').exists(): recover(root)
        else: shutil.rmtree(journal)
        raise
    shutil.rmtree(journal)
    # Cooked indexes deliberately become stale until the next import.
    # Keep old snapshots for opaque dependency diagnostics; export validates freshness.



def project_references(root, db):
    result={}
    for path in root.glob('*.zproject'):
        refs=[]
        for line in path.read_text('utf-8').splitlines():
            match=re.match(r'(?:icon|startscene|localization)\s+"([^"\r\n]+)"',line)
            if match and match[1].startswith(('Assets/','asset:')):
                try: refs.append(db.resolve(match[1]))
                except AssetError: refs.append(match[1])
        result[path.name]=sorted(set(refs))
    return result


def rewrite_project(text,mapping):
    return ''.join(native_rewrite(line,'.zproject',mapping) if re.match(r'(?:icon|startscene|localization)\s',line) else line
                   for line in text.splitlines(keepends=True))


def is_usda(path):
    with path.open('rb') as f: return f.read(8).startswith(b'#usda')


def adapter_dependencies(db, strict=False, removing=()):
    opaque=[n for n in db.entries if Path(n).suffix.lower() in ('.fbx','.usd','.usdc','.usdz')
            and not is_usda(db.root/n)]
    for name in opaque:
        found=False
        for index in sorted((db.root/'Library').glob('index-*.json')):
            doc=load_json(index)
            if doc.get('source_snapshot',{}).get(name,[None])[0]!=db.snapshots[name]: continue
            deps=doc.get('assets',{}).get(name,{}).get('dependencies')
            if not isinstance(deps,list): continue
            if any(d not in db.entries for d in deps): raise AssetError('Import dependencies are missing: '+name)
            if any(doc.get('source_snapshot',{}).get(d,[None])[0]!=db.snapshots[d] for d in deps):continue
            db.entries[name]['dependencies']=sorted(set(db.entries[name]['dependencies'])|set(deps))
            found=True;break
        if strict and not found and name not in removing:
            raise AssetError('Import this opaque FBX/USD asset with Blender before changing paths or deleting files: '+name)


def destination_path(db, reference):
    name=db.asset_path(reference)
    if '"' in name or any(part.startswith('.') for part in Path(name).parts) or Path(name).suffix in ('.zmeta','.zimport'):
        raise AssetError('Destination is an internal or hidden path')
    return name


def create_asset(db, kind, destination, expected=None):
    if expected is None: expected=snapshot(db)
    root=db.root;dest=destination_path(db,destination)
    if (root/dest).exists() or (root/(dest+'.zmeta')).exists(): raise AssetError('Destination already exists')
    if EXTENSIONS.get(Path(dest).suffix.lower(),'data')!=kind: raise AssetError('Extension does not match the registered type')
    formats={'actor':'.zactor','texture':'.png','audio':'.wav','model':'.obj','localization':'.zloc','atlas':'.zatlas','skeleton':'.zskel2d',
             'audio_event':'.zaudioevent','font':'.zfont','lut':'.cube','shader':'.glsl'}
    if kind in formats and Path(dest).suffix.lower()!=formats[kind]: raise AssetError('Default creator requires '+formats[kind])
    helper='Assets/GeneratedDefaults/' +uuid.uuid4().hex
    updates={}
    def white():
        def chunk(name,data): return struct.pack('>I',len(data))+name+data+struct.pack('>I',zlib.crc32(name+data)&0xffffffff)
        png=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('>IIBBBBB',1,1,8,6,0,0,0))+chunk(b'IDAT',zlib.compress(b'\0\xff\xff\xff\xff'))+chunk(b'IEND',b'')
        updates[helper+'/white.png']=png;return helper+'/white.png'
    def silent():
        stream=io.BytesIO()
        with wave.open(stream,'wb') as w: w.setnchannels(1);w.setsampwidth(2);w.setframerate(22050);w.writeframes(b'\0\0'*2205)
        updates[helper+'/silence.wav']=stream.getvalue();return helper+'/silence.wav'
    if kind=='texture':
        white();data=updates.pop(helper+'/white.png')
    elif kind=='audio':
        silent();data=updates.pop(helper+'/silence.wav')
    elif kind=='model': data='v -0.5 0 0\nv 0.5 0 0\nv 0 1 0\nf 1 2 3\n'
    elif kind=='localization': data='ZLOC 1\nlanguages en\n"hello" "Hello"\n'
    elif kind=='atlas': data='zatlas 1 1 1\ntexture "'+white()+'"\nregion "default" 0 0 1 1\n'
    elif kind=='actor': data='ZSCENE 1\nscene \"Actor\"\nentity 1 0 1 \"Actor\"\nidentity 1 0\ntransform 0 0 0 1 1\nend\n'
    elif kind=='skeleton': data='zskel2d 1\ntexture "'+white()+'"\nbone "root" -1 0 0 0 1 1\nmesh "triangle" "-" 0 1 1 1 1\nv 0 0 0 0 0 1 0 0 0 0 0 0\nv 1 0 1 0 0 1 0 0 0 0 0 0\nv 0 1 0 1 0 1 0 0 0 0 0 0\ntri 0 1 2\n'
    elif kind=='audio_event':
        import os
        data='ZAUDIOEVENT 1 1 4 0 1\nlayer 0 0 1 1 1 1\nclip "'+Path(os.path.relpath(root/silent(),(root/dest).parent)).as_posix()+'"\n'
    elif kind=='font':
        fonts=[n for n in db.entries if Path(n).suffix.lower() in ('.ttf','.otf')]
        if not fonts: raise AssetError('Import a TTF/OTF first; the font asset needs a real face')
        data='ZFONT 1\nfont "'+fonts[0]+'"\n'
    elif kind=='lut': data='LUT_3D_SIZE 2\n'+''.join('%d %d %d\n'%(r,g,b) for b in range(2) for g in range(2) for r in range(2))
    elif kind=='shader': data='void zMaterialVertex(inout vec3 position,inout vec3 normal,vec2 uv){}\nvoid zMaterialSurface(ZMInput i,inout ZMSurface m){}\n'
    elif kind=='data': data=''
    else: raise AssetError('Use the native editor creator or a project template for this asset type')
    updates[dest]=data.encode() if isinstance(data,str) else data
    transaction(root,updates,expected)


def operate(root, action, source='', destination='', tags=''):
    root=Path(root).resolve()
    with project_lock(root):
        recover(root)
        if action in ('history-undo','history-redo'):
            if not re.fullmatch('[0-9a-f]{32}',source): raise AssetError('Invalid history revision')
            history=root/'Library/content-history'/source
            revision=load_json(history/'revision.json')
            target='before' if action=='history-undo' else 'after'
            current='after' if target=='before' else 'before'
            updates={}; expected={}
            for row in revision['files']:
                name=row['path']; path=Path(name)
                if path.is_absolute() or '..' in path.parts or not (name.startswith('Assets/') or path.parent==Path('.') and path.suffix=='.zproject'):
                    raise AssetError('Unsafe history path')
                (root/path).resolve().relative_to(root)
                if name=='Assets/.zassets': continue
                actual=digest(root/name) if (root/name).exists() else None
                wanted=row[current]['hash'] if row[current] else None
                if actual!=wanted: raise AssetError('File changed outside this command: '+name)
                expected[name]=actual
                blob=row[target]
                if blob:
                    if not re.fullmatch(r'[0-9]+-(before|after)',blob['blob']): raise AssetError('Unsafe history blob')
                    file=history/blob['blob']
                    if digest(file)!=blob['hash']: raise AssetError('Corrupted history blob')
                    updates[name]=file.read_bytes()
                else: updates[name]=None
            manifest=root/'Assets/.zassets'
            expected['Assets/.zassets']=digest(manifest) if manifest.exists() else None
            transaction(root,updates,expected,False)
            return
        db=Database(root).scan()
        expected=snapshot(db)
        removing=[n for n in db.entries if action=='delete' and (n==source or n.startswith(source+'/'))]
        adapter_dependencies(db,action in ('move','delete','duplicate'),removing)
        if action=='create':
            create_asset(db,source,destination,expected);return
        if action=='list':
            rows=[]
            for name,meta in db.entries.items():
                fields=[name,meta['type'],meta['id'],','.join(meta.get('tags',[]))]
                rows.append(' '.join(json.dumps(f,ensure_ascii=False) for f in fields)+' '+str(len(meta['dependencies']))+' '+ ' '.join(json.dumps(d,ensure_ascii=False) for d in meta['dependencies']))
            for name,deps in project_references(root,db).items():
                rows.append(' '.join(json.dumps(f,ensure_ascii=False) for f in [name,'project','',''])+' '+str(len(deps))+' '+' '.join(json.dumps(d,ensure_ascii=False) for d in deps))
            atomic(root/'Library/content-index.txt' ,'\n'.join(rows)+'\n')
            return
        if action in ('copy-in','template'):
            dest=destination_path(db,destination)
            if (root/dest).exists() or (root/(dest+'.zmeta')).exists(): raise AssetError('Destination already exists')
            origin=Path(source).resolve()
            if action=='template':
                try: origin.relative_to(root/'Editor/ContentTemplates')
                except ValueError: raise AssetError('Templates must be inside Editor/ContentTemplates')
            if not origin.is_file() or origin.stat().st_size>512*1024*1024: raise AssetError('Invalid source file')
            transaction(root,{dest:origin.read_bytes()},expected)
            return
        src=db.asset_path(source)
        names=[n for n in db.entries if n==src or n.startswith(src+'/')]
        if not names:
            folder=root/src
            if folder.is_dir() and not any(p.is_file() for p in folder.rglob('*')):
                if action=='move':
                    dest=destination_path(db,destination)
                    if dest==src or dest.startswith(src+'/') or (root/dest).exists(): raise AssetError('Invalid folder destination')
                    (root/dest).parent.mkdir(parents=True,exist_ok=True);folder.rename(root/dest);return
                if action=='delete':
                    for p in sorted(folder.rglob('*'),reverse=True): p.rmdir()
                    folder.rmdir();return
            raise AssetError('No registered assets selected (unknown folder contents are protected)')
        if action=='duplicate':
            if len(names)!=1 or names[0]!=src: raise AssetError('Duplicate one file at a time')
            dest=destination_path(db,destination)
            if Path(dest).suffix.lower()!=Path(src).suffix.lower(): raise AssetError('Retain the extension')
            if (root/dest).exists() or (root/(dest+'.zmeta')).exists(): raise AssetError('Destination already exists')
            meta=load_json(root/(src+'.zmeta'));meta['id']=uuid.uuid4().hex
            updates={dest:rewrite_file(db,src,dest,{}),dest+'.zmeta':json.dumps(meta).encode()}
            if (root/(src+'.zimport')).exists():updates[dest+'.zimport']=(root/(src+'.zimport')).read_bytes()
            transaction(root,updates,expected);return
        if action=='tags':
            values=sorted(set(t.strip() for t in tags.split(',') if t.strip()))
            if any(len(t)>64 or any(ord(c)<32 or c in '|"\\' for c in t) for t in values) or len(values)>32:
                raise AssetError('Use up to 32 tags of 64 printable characters')
            updates={}
            for n in names:
                meta=load_json(root/(n+'.zmeta')); meta['tags']=values
                updates[n+'.zmeta']=json.dumps(meta,ensure_ascii=False,indent=2).encode()
            transaction(root,updates,expected)
            return
        if action=='delete':
            users=[n for n,m in db.entries.items() if n not in names and any(d in names for d in m['dependencies'])]
            users += [n for n,deps in project_references(root,db).items() if any(d in names for d in deps)]
            if users: raise AssetError('Deletion blocked; used by: '+', '.join(users))
            updates={}
            for n in names:
                for suffix in ('','.zmeta','.zimport'):
                    if (root/(n+suffix)).exists(): updates[n+suffix]=None
            transaction(root,updates,expected)
        elif action=='move':
            dest=destination_path(db,destination)
            if dest==src or dest.startswith(src+'/'): raise AssetError('Invalid move destination')
            if (root/dest).exists(): raise AssetError('Destination already exists')
            mapping={n:dest+n[len(src):] for n in names}
            for n,d in mapping.items():
                destination_path(db,d)
                if Path(n).suffix.lower()!=Path(d).suffix.lower(): raise AssetError('Rename must retain the file extension')
                if (root/d).exists() or (root/(d+'.zmeta')).exists(): raise AssetError('Destination collision')
            updates={}
            for n,meta in db.entries.items():
                d=mapping.get(n,n)
                if n in mapping or any(dep in mapping for dep in meta['dependencies']):
                    data=rewrite_file(db,n,d,mapping)
                    if n in mapping: updates[n]=None
                    updates[d]=data
                    side=load_json(root/(n+'.zmeta'))
                    side['dependencies_explicit']=[mapping.get(v,v) for v in side.get('dependencies_explicit',[])]
                    updates[d+'.zmeta']=(json.dumps(side,ensure_ascii=False,indent=2)+'\n').encode()
                    if n in mapping:
                        updates[n+'.zmeta']=None
                        if (root/(n+'.zimport')).exists():
                            updates[d+'.zimport']=(root/(n+'.zimport')).read_bytes(); updates[n+'.zimport']=None
            # Project settings use exact path-valued lines, never arbitrary substrings.
            for p in root.glob('*.zproject'):
                text=p.read_text('utf-8'); new=rewrite_project(text,mapping)
                if new!=text: updates[p.name]=new.encode()
            transaction(root,updates,expected)
        else: raise AssetError('Unknown content operation')
        # Remove empty moved/deleted folders only; never remove unknown contents.
        for p in sorted((root/src).rglob('*'),reverse=True) if (root/src).is_dir() else []:
            if p.is_dir() and not any(p.iterdir()): p.rmdir()
        if (root/src).is_dir() and not any((root/src).iterdir()): (root/src).rmdir()


def main():
    p=argparse.ArgumentParser(); p.add_argument('--project',required=True)
    p.add_argument('action',choices=['list','move','delete','tags','duplicate','copy-in','template','create','history-undo','history-redo']); p.add_argument('source',nargs='?',default='')
    p.add_argument('--destination',default=''); p.add_argument('--tags',default='')
    a=p.parse_args()
    try: operate(a.project,a.action,a.source,a.destination,a.tags); return 0
    except (AssetError,OSError,ValueError,KeyError) as e: print('Content Browser: '+str(e),file=sys.stderr); return 1

if __name__=='__main__': sys.exit(main())
