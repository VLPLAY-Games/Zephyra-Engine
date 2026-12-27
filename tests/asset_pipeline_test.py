"""Integration tests use real native codecs and temporary project source files."""
import contextlib
import importlib.util
import io
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest
import zlib
from asset_import_fixtures import static_gltf

SOURCE = Path(__file__).resolve().parents[1]
CODEC = Path(sys.argv.pop(1)).resolve()
spec = importlib.util.spec_from_file_location('pipeline', SOURCE / 'tests/asset_reference/pipeline.py')
p = importlib.util.module_from_spec(spec); spec.loader.exec_module(p)


def quiet(function, *args, **kwargs):
    with contextlib.redirect_stdout(io.StringIO()):
        return function(*args, **kwargs)


def grid(path, side=16):
    rows = ['mtllib grid.mtl', 'usemtl ground']
    for y in range(side+1):
        for x in range(side+1):
            rows += ['v %d 0 %d' % (x,y), 'vt %g %g' % (x/side,y/side), 'vn 0 1 0']
    for y in range(side):
        for x in range(side):
            a=y*(side+1)+x+1;b=a+1;c=a+side+1;d=c+1
            for indices in [(a,c,b),(b,c,d)]:
                rows.append('f '+' '.join('%d/%d/%d' % (i,i,i) for i in indices))
    path.write_text('\n'.join(rows)+'\n')
    path.with_suffix('.mtl').write_text('newmtl ground\nKd 1 1 1\n')


def ase_fixture(path):
    header = bytearray(128)
    struct.pack_into('<I5H',header,0,0,0xa5e0,2,2,2,32)
    # Flat visible, normal RGBA layer.
    layer = struct.pack('<6HB3xH',1,0,0,0,0,0,255,1)+b'L'
    def chunk(typ,body):return struct.pack('<IH',len(body)+6,typ)+body
    frames=[]
    for i in range(2):
        cel=struct.pack('<HhhBHh5xHH',0,0,0,255,2,0,2,2)+zlib.compress(bytes([255-i*255,i*255,0,255])*4)
        chunks=([chunk(0x2004,layer)] if i==0 else [])+[chunk(0x2005,cel)]
        body=b''.join(chunks)
        frames.append(struct.pack('<I3H2xI',len(body)+16,0xf1fa,len(chunks),100,0)+body)
    result=header+b''.join(frames);struct.pack_into('<I',result,0,len(result));path.write_bytes(result)


class Pipeline(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory(prefix='zephyra-import-')
        self.root=Path(self.temp.name);(self.root/'Assets').mkdir()
        p.CANCEL.clear();p.CANCEL_FILE=None

    def tearDown(self):
        p.CANCEL.clear();p.CANCEL_FILE=None;self.temp.cleanup()

    def import_(self,profile='desktop',force=False):
        return quiet(p.import_project,self.root,profile,CODEC,jobs=3,force=force)

    def source(self,name,data='data'):
        f=self.root/'Assets'/name;f.parent.mkdir(parents=True,exist_ok=True)
        if isinstance(data,(bytes,bytearray)):f.write_bytes(data)
        else:f.write_text(data)
        return f

    def test_ids_types_and_duplicate_metadata(self):
        self.source('a.zmat','ZMAT 1\n')
        db=p.Database(self.root).scan();aid=db.entries['Assets/a.zmat']['id']
        self.assertEqual(p.Database(self.root).scan().by_id[aid],'Assets/a.zmat')
        self.assertEqual(db.resolve('asset:'+aid,'material'),'Assets/a.zmat')
        with self.assertRaises(p.AssetError):db.resolve('asset:'+aid,'texture')
        with self.assertRaises(p.AssetError):db.resolve('../outside')
        self.source('b.zmat','ZMAT 1\n')
        shutil.copyfile(self.root/'Assets/a.zmat.zmeta',self.root/'Assets/b.zmat.zmeta')
        with self.assertRaises(p.AssetError):p.Database(self.root).scan()

    def test_dependency_cache_invalidation_cycles_and_corruption(self):
        self.source('texture.bin',b'a')
        self.source('a.zmat','texture "Assets/texture.bin"\nmaterial "Assets/b.zmat"\n')
        self.source('b.zmat','material "Assets/a.zmat"\n')
        first=self.import_();second=self.import_()
        self.assertTrue(all(v['cached'] for v in second['assets'].values()))
        self.source('texture.bin',b'b')
        third=self.import_()
        self.assertTrue(all(not v['cached'] for v in third['assets'].values()))
        self.assertNotEqual(first['assets']['Assets/a.zmat']['key'],third['assets']['Assets/a.zmat']['key'])
        cached=third['assets']['Assets/a.zmat'];artifact=self.root/'Library/artifacts'/cached['artifact']/cached['main']
        artifact.write_bytes(b'corrupt')
        repaired=self.import_();self.assertFalse(repaired['assets']['Assets/a.zmat']['cached'])
        updated=repaired['assets']['Assets/a.zmat']
        fresh=self.root/'Library/artifacts'/updated['artifact']/updated['main']
        self.assertEqual(fresh.read_text(),(self.root/'Assets/a.zmat').read_text())

    def test_texture_profiles_actual_bytes_source_preserved_and_export(self):
        image=self.root/'Assets/noise.png'
        data=bytes((i*37+i//7)%256 for i in range(128*64*4))
        p.png(image,128,64,data);original=image.read_bytes()
        quiet(p.edit_settings,self.root,['Assets/noise.png'],{'max_resolution':32},'switch')
        desktop=self.import_();switch=self.import_('switch')
        a=desktop['assets']['Assets/noise.png'];b=switch['assets']['Assets/noise.png']
        self.assertNotEqual(a['key'],b['key'])
        info=json.loads((self.root/'Library/artifacts'/b['artifact']/'texture.json').read_text())
        self.assertEqual((info['width'],info['height'],info['mip_levels']),(32,16,6))
        self.assertLess(b['output_bytes'],a['output_bytes'])
        self.assertEqual(image.read_bytes(),original)
        output=self.root/'Build/cooked';p.export_project(self.root,'switch',output)
        cooked=(output/'Assets/noise.png').read_bytes()
        self.assertEqual(struct.unpack_from('>II',cooked,16),(32,16))
        self.assertFalse((output/'Assets/noise.png.zmeta').exists())
        self.assertNotIn('Library/',(output/'Assets/.zassets').read_text())
        self.source('noise.png',original+b'changed')
        with self.assertRaises(p.AssetError):p.export_project(self.root,'switch',output)

    def test_batch_rollback_invalid_settings_and_cancellation(self):
        for name in ('a.txt','b.txt'):self.source(name)
        p.Database(self.root).scan()
        before=(self.root/'Assets/a.txt.zmeta').read_bytes()
        with self.assertRaises(p.AssetError):p.edit_settings(self.root,['Assets/a.txt','Assets/b.txt'],{'max_resolution':0})
        self.assertEqual((self.root/'Assets/a.txt.zmeta').read_bytes(),before)
        self.import_();index=self.root/'Library/index-desktop.json';old=index.read_bytes()
        p.CANCEL.set()
        with self.assertRaises(p.AssetError):self.import_(force=True)
        self.assertEqual(index.read_bytes(),old)
        self.assertEqual(list((self.root/'Library').glob('.job-*')),[])
        p.CANCEL.clear()
        original=json.loads(old)['assets']['Assets/a.txt']
        old_artifact=self.root/'Library/artifacts'/original['artifact']/original['main']
        forced=self.import_(force=True)['assets']['Assets/a.txt']
        self.assertNotEqual(forced['artifact'],original['artifact'])
        self.assertEqual(old_artifact.read_text(),'data')


    def test_display_text_is_not_mistaken_for_an_asset_reference(self):
        self.source('menu.zloc','ZLOC 1\nlang en\nkey title "Assets/not-a-reference"\n')
        self.source('scene.zscene','ZSCENE 1\nscene "Assets/a-display-name"\nentity 1 -1 1 "Assets/another-name"\n')
        self.source('script.zgraph','ZGRAPH 1\nname "Assets/display"\nnode 1 set_ui_text 0 0 0 0 0 0 0 0 0 "Label" "Assets/arbitrary-text"\n')
        self.assertEqual(len(self.import_()['assets']),3)

    def test_missing_dependency_is_error(self):
        self.source('scene.zscene','texture "Assets/no-such.png"')
        with self.assertRaises(p.AssetError):self.import_()
        self.assertFalse((self.root/'Library/index-desktop.json').exists())

    def test_obj_reduction_lods_seams_materials_and_export(self):
        grid(self.root/'Assets/grid.obj')
        original=(self.root/'Assets/grid.obj').read_bytes()
        quiet(p.edit_settings,self.root,['Assets/grid.obj'],{'reduction':50,'error':.1,
             'lods':[{'reduction':75,'distance':10},{'reduction':90,'distance':30}]})
        result=self.import_()['assets']['Assets/grid.obj']
        folder=self.root/'Library/artifacts'/result['artifact']
        stats=json.loads((folder/'mesh.json').read_text())
        self.assertEqual(stats['triangles_before'],512)
        self.assertLess(stats['triangles_after'],512)
        self.assertIn('usemtl ground',(folder/'asset.obj').read_text())
        self.assertEqual((self.root/'Assets/grid.obj').read_bytes(),original)
        self.assertTrue((folder/'lod1.obj').exists())
        target=self.root/'Export';p.export_project(self.root,'desktop',target)
        self.assertTrue((target/'Assets/grid.obj.lod2.obj').is_file())
        self.assertIn('10 "Assets/grid.obj.lod1.obj"',(target/'Assets/.zassets').read_text())
        # Hard edge cube is deliberately unable to reach the requested reduction.
        cube='v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\nf 1 2 3\nf 1 4 2\nf 1 3 4\nf 2 4 3\n'
        self.source('hard.obj',cube)
        p.edit_settings(self.root,['Assets/hard.obj'],{'reduction':90})
        hard=self.import_()['assets']['Assets/hard.obj']
        self.assertTrue(json.loads((self.root/'Library/artifacts'/hard['artifact']/'mesh.json').read_text())['limited_by_constraints'])

    def test_aseprite_frames_and_unsupported_chunk(self):
        ase_fixture(self.root/'Assets/sprite.aseprite')
        result=self.import_()['assets']['Assets/sprite.aseprite']
        folder=self.root/'Library/artifacts'/result['artifact']
        anim=json.loads((folder/'animation.json').read_text())
        self.assertEqual(anim['durations_ms'],[100,100])
        self.assertTrue(all((folder/f).is_file() for f in anim['frames']))
        bad=bytearray((self.root/'Assets/sprite.aseprite').read_bytes());bad[128+16+4:128+16+6]=struct.pack('<H',0x9999)
        self.source('unsupported.aseprite',bad)
        with self.assertRaises(p.AssetError):self.import_()

    def test_gltf_external_resources_and_rig_animation_preserved(self):
        self.source('mesh.bin',struct.pack('<9f',0,0,0,1,0,0,0,1,0))
        p.png(self.root/'Assets/a.png',64,64,bytes([128,128,255,255])*64*64)
        doc={'asset':{'version':'2.0'},'buffers':[{'uri':'mesh.bin','byteLength':36}],
             'bufferViews':[{'buffer':0,'byteLength':36}],
             'accessors':[{'bufferView':0,'componentType':5126,'count':3,'type':'VEC3'}],
             'meshes':[{'primitives':[{'attributes':{'POSITION':0}}]}],
             'nodes':[{'mesh':0},{'name':'bone'}], 'skins':[{'joints':[1]}],
             'animations':[{'name':'empty-fixture','samplers':[],'channels':[]}],
             'images':[{'uri':'a.png'}],'textures':[{'source':0}],
             'materials':[{'normalTexture':{'index':0}}]}
        self.source('scene.gltf',json.dumps(doc))
        p.edit_settings(self.root,['Assets/scene.gltf'],{'max_resolution':16})
        first=self.import_();result=first['assets']['Assets/scene.gltf']
        folder=self.root/'Library/artifacts'/result['artifact'];data=(folder/'asset.glb').read_bytes()
        size=struct.unpack_from('<I',data,12)[0];cooked=json.loads(data[20:20+size])
        self.assertEqual(cooked['skins'],doc['skins']);self.assertEqual(cooked['animations'],doc['animations'])
        self.assertEqual(cooked['bufferViews'][0]['byteLength'],36)
        self.assertNotIn('uri',cooked['images'][0])
        start=20+size+8+cooked['bufferViews'][cooked['images'][0]['bufferView']]['byteOffset']
        self.assertEqual(struct.unpack_from('>II',data,start+16),(16,16))
        self.source('mesh.bin',struct.pack('<9f',0,0,0,2,0,0,0,2,0))
        second=self.import_();self.assertFalse(second['assets']['Assets/scene.gltf']['cached'])

    def test_static_gltf_lods_preserve_material_and_all_vertex_streams(self):
        static_gltf(self.root/'Assets/static.gltf')
        p.edit_settings(self.root,['Assets/static.gltf'],{'reduction':50,'error':.1,'lods':[{'reduction':75,'distance':10}]})
        result=self.import_()['assets']['Assets/static.gltf']
        folder=self.root/'Library/artifacts'/result['artifact']
        for file in ('asset.glb','lod1.glb'):
            data=(folder/file).read_bytes();size=struct.unpack_from('<I',data,12)[0];doc=json.loads(data[20:20+size])
            attrs=doc['meshes'][0]['primitives'][0]['attributes']
            self.assertIn('TEXCOORD_1',attrs);self.assertIn('COLOR_0',attrs)
            self.assertTrue(doc['accessors'][attrs['TEXCOORD_1']]['normalized'])
            self.assertEqual(doc['accessors'][attrs['TEXCOORD_1']]['componentType'],5123)
            self.assertEqual(doc['materials'][0]['name'],'PreservedMaterial')
            self.assertLess(doc['accessors'][doc['meshes'][0]['primitives'][0]['indices']]['count'],512*3)
            self.assertTrue(all(v['byteLength']>0 for v in doc['bufferViews']))
        target=self.root/'Export';p.export_project(self.root,'desktop',target)
        self.assertTrue((target/'Assets/static.gltf.lod1.glb').is_file())

    def test_psd_flattened_composite_and_flac_conversion(self):
        # PSD v1 RGB8 composite, no resources/layers, uncompressed planar pixels.
        psd=b'8BPS'+struct.pack('>H6xHIIHH',1,3,2,2,8,3)+struct.pack('>IIIH',0,0,0,0)
        psd+=bytes([255,0,0,255])+bytes([0,255,0,255])+bytes([0,0,255,255])
        self.source('flat.psd',psd)
        shutil.copyfile(SOURCE/'tests/assets/import_scene/tone.flac',self.root/'Assets/tone.flac')
        result=self.import_()['assets']
        self.assertIn('asset.png',result['Assets/flat.psd']['outputs'])
        flac=result['Assets/tone.flac'];output=self.root/'Library/artifacts'/flac['artifact']/flac['main']
        import wave
        with wave.open(str(output),'rb') as wav:
            self.assertEqual((wav.getnchannels(),wav.getsampwidth(),wav.getframerate(),wav.getnframes()),(1,2,16000,256))
            samples=struct.unpack('<256h',wav.readframes(256))
            self.assertEqual(samples,tuple(((i%32)-16)*512 for i in range(256)))

    def test_explicit_source_preview_backup_and_stale_receipt(self):
        source=self.root/'Assets/original.png'
        p.png(source,64,32,bytes([64,128,255,255])*64*32)
        original=source.read_bytes()
        receipt=p.preview_source(self.root,'Assets/original.png',CODEC,16,'srgb')
        self.assertEqual(source.read_bytes(),original)
        db=p.Database(self.root).scan();aid=db.entries['Assets/original.png']['id']
        path='Library/source-previews/'+aid+'/preview.json'
        backup=p.apply_source(self.root,path)
        self.assertEqual((self.root/backup).read_bytes(),original)
        self.assertEqual(struct.unpack_from('>II',source.read_bytes(),16),(16,8))
        self.assertEqual(p.Database(self.root).scan().entries['Assets/original.png']['id'],aid)
        with self.assertRaises(p.AssetError):p.apply_source(self.root,path)

    def test_export_dependency_roots(self):
        assets=self.root/'Assets'
        (assets/'Used.txt').write_text('used')
        (assets/'Unused.txt').write_text('unused')
        (assets/'Main.zscene').write_text('ZSCENE 1\nname "Main"\n')
        p.Database(self.root).scan()
        metadata=assets/'Main.zscene.zmeta'
        meta=json.loads(metadata.read_text());meta['dependencies_explicit']=['Assets/Used.txt']
        metadata.write_text(json.dumps(meta))
        quiet(p.import_project,self.root,'desktop',CODEC)
        output=self.root/'RootExport'
        p.export_project(self.root,'desktop',output,['Assets/Main.zscene'])
        self.assertTrue((output/'Assets/Used.txt').exists())
        self.assertTrue((output/'Assets/Main.zscene').exists())
        self.assertFalse((output/'Assets/Unused.txt').exists())

    def test_lock_rejects_concurrent_writer(self):
        self.source('a.txt')
        with p.project_lock(self.root):
            with self.assertRaises(p.AssetError):
                with p.project_lock(self.root):pass


if __name__=='__main__':unittest.main()
