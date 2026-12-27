"""Content operations use real files, references, crash journals and imported IDs."""
import json
from pathlib import Path
import shutil
import struct
import sys
import tempfile
import unittest
from unittest import mock
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tests/asset_reference'))
import pipeline as p
import browser as b

class Content(unittest.TestCase):
    def setUp(self):
        p.CANCEL.clear();p.CANCEL_FILE=None
        self.temp=tempfile.TemporaryDirectory();self.root=Path(self.temp.name);(self.root/'Assets').mkdir()
    def tearDown(self): p.CANCEL.clear();p.CANCEL_FILE=None;self.temp.cleanup()
    def file(self,name,data='data'):
        path=self.root/name;path.parent.mkdir(parents=True,exist_ok=True)
        path.write_bytes(data.encode() if isinstance(data,str) else data);return path
    def db(self): return p.Database(self.root).scan()
    def op(self,action,source='',destination='',tags=''): b.operate(self.root,action,source,destination,tags)
    def test_history_undo_redo_identity_and_external_conflicts(self):
        original=self.file('Assets/a.bin','original'); self.db()
        aid=json.loads((self.root/'Assets/a.bin.zmeta').read_text())['id']
        self.op('move','Assets/a.bin','Assets/Folder/b.bin')
        revision=next((self.root/'Library/content-history').iterdir()).name
        self.op('history-undo',revision)
        self.assertEqual(original.read_text(),'original')
        self.assertEqual(json.loads((self.root/'Assets/a.bin.zmeta').read_text())['id'],aid)
        self.assertFalse((self.root/'Assets/Folder/b.bin').exists())
        self.op('history-redo',revision)
        target=self.root/'Assets/Folder/b.bin'; target.write_text('external')
        with self.assertRaises(p.AssetError): self.op('history-undo',revision)
        self.assertEqual(target.read_text(),'external')
        target.write_text('original')
        history=self.root/'Library/content-history'/revision
        row=next(r for r in p.load_json(history/'revision.json')['files'] if r['path']=='Assets/a.bin')
        (history/row['before']['blob']).write_text('corrupted')
        with self.assertRaises(p.AssetError): self.op('history-undo',revision)
        self.assertEqual(target.read_text(),'original')

    def test_actor_and_graph_parent_follow_moves(self):
        self.file('Assets/Base/base.zgraph','ZGRAPH 1\nname "Base"\n')
        self.file('Assets/Base/base.zactor','ZSCENE 1\nscene "Base"\nentity 1 0 1 "Base"\nidentity 1 0\ntransform 0 0 0 1 1\nend\n')
        self.file('Assets/child.zgraph','ZGRAPH 1\nparent "Assets/Base/base.zgraph"\n')
        self.file('Assets/child.zactor','ZSCENE 1\nprefab "Assets/Base/base.zactor"\nscript "Assets/child.zgraph"\n')
        db=self.db()
        self.assertEqual(db.entries['Assets/child.zactor']['type'],'actor')
        self.assertIn('Assets/Base/base.zgraph',db.entries['Assets/child.zgraph']['dependencies'])
        self.op('move','Assets/Base','Assets/Renamed')
        self.assertIn('Assets/Renamed/base.zgraph',(self.root/'Assets/child.zgraph').read_text())
        self.assertIn('Assets/Renamed/base.zactor',(self.root/'Assets/child.zactor').read_text())

    def test_level_sources_layers_and_weights_follow_moves(self):
        self.file('Assets/Level/source.zbrush','ZBRUSH 1\n8 6 1\n')
        self.file('Assets/Level/path.zspline','ZSPLINE 1\n')
        self.file('Assets/Level/height.zheight',b'ZHGT')
        self.file('Assets/Level/weights.png',b'weights')
        self.file('Assets/Level/rock.png',b'rock')
        self.file('Assets/main.zscene','levelsource "Assets/Level/source.zbrush"\nterrainweights "Assets/Level/weights.png"\nterrainlayer 2 4 "Assets/Level/rock.png"\n')
        db=self.db()
        self.assertEqual(db.entries['Assets/Level/source.zbrush']['type'],'level')
        self.assertIn('Assets/Level/rock.png',db.entries['Assets/main.zscene']['dependencies'])
        self.op('move','Assets/Level','Assets/Terrain')
        text=(self.root/'Assets/main.zscene').read_text()
        self.assertIn('levelsource "Assets/Terrain/source.zbrush"',text)
        self.assertIn('terrainweights "Assets/Terrain/weights.png"',text)
        self.assertIn('terrainlayer 2 4 "Assets/Terrain/rock.png"',text)

    def test_move_updates_paths_ids_project_settings_and_display_text(self):
        self.file('Assets/tex.png',b'pixels')
        db=self.db();aid=db.entries['Assets/tex.png']['id']
        self.file('Assets/main.zscene','ZSCENE 1\nscene "Assets/tex.png"\nentity 1 -1 1 "Assets/tex.png"\ntexture "Assets/tex.png"\ntexture "asset:'+aid+'"\n')
        self.file('game.zproject','ZPROJECT 1\nicon "Assets/tex.png"\nproduct "Assets/tex.png"\n')
        self.file('Assets/tex.png.zimport','filter linear\n')
        self.op('move','Assets/tex.png','Assets/Art/new.png')
        self.assertEqual(self.db().entries['Assets/Art/new.png']['id'],aid)
        text=(self.root/'Assets/main.zscene').read_text()
        self.assertIn('texture "Assets/Art/new.png"',text);self.assertIn('scene "Assets/tex.png"',text)
        self.assertIn('asset:'+aid,text)
        self.assertIn('product "Assets/tex.png"',(self.root/'game.zproject').read_text())
        self.assertIn('icon "Assets/Art/new.png"',(self.root/'game.zproject').read_text())
        self.assertTrue((self.root/'Assets/Art/new.png.zimport').exists())
        self.assertIn('Assets/Art/new.png',(self.root/'Assets/.zassets').read_text())
    def test_delete_is_blocked_by_path_id_and_project_users(self):
        self.file('Assets/a.bin');aid=self.db().entries['Assets/a.bin']['id']
        self.file('Assets/scene.zscene','texture "asset:'+aid+'"\n')
        with self.assertRaisesRegex(p.AssetError,'used by'):self.op('delete','Assets/a.bin')
        self.op('delete','Assets/scene.zscene')
        self.file('game.zproject','ZPROJECT 1\nicon "Assets/a.bin"\n')
        with self.assertRaisesRegex(p.AssetError,'game.zproject'):self.op('delete','Assets/a.bin')
        (self.root/'game.zproject').unlink();self.op('delete','Assets/a.bin')
        self.assertFalse((self.root/'Assets/a.bin.zmeta').exists())
    def test_relative_gltf_obj_mtl_usda_and_folder_move(self):
        self.file('Assets/Pack/model.gltf',json.dumps({'asset':{'version':'2.0'},'buffers':[{'uri':'data.bin'}],'images':[{'uri':'tex.png'}]}))
        self.file('Assets/Pack/data.bin');self.file('Assets/Pack/tex.png')
        self.file('Assets/Pack/model.obj','mtllib model.mtl\nv 0 0 0\n')
        self.file('Assets/Pack/model.mtl','map_Kd tex.png\n')
        self.file('Assets/ref.usda','#usda 1.0\n@Pack/model.gltf@\n')
        self.op('move','Assets/Pack','Assets/Art/Models')
        d=json.loads((self.root/'Assets/Art/Models/model.gltf').read_text())
        self.assertEqual(d['buffers'][0]['uri'],'data.bin')
        self.assertIn('@Art/Models/model.gltf@',(self.root/'Assets/ref.usda').read_text())
        self.op('move','Assets/Art/Models/tex.png','Assets/other.png')
        d=json.loads((self.root/'Assets/Art/Models/model.gltf').read_text())
        self.assertEqual(d['images'][0]['uri'],'../../other.png')
        self.assertIn('map_Kd ../../other.png',(self.root/'Assets/Art/Models/model.mtl').read_text())
    def test_duplicate_has_new_id_and_relative_links_remain_valid(self):
        self.file('Assets/A/mesh.obj','mtllib mesh.mtl\n');self.file('Assets/A/mesh.mtl','newmtl a\n')
        old=self.db().entries['Assets/A/mesh.obj']['id']
        self.op('duplicate','Assets/A/mesh.obj','Assets/B/copy.obj')
        self.assertNotEqual(old,self.db().entries['Assets/B/copy.obj']['id'])
        self.assertIn('../A/mesh.mtl',(self.root/'Assets/B/copy.obj').read_text())
        with self.assertRaises(p.AssetError):self.op('duplicate','Assets/A/mesh.obj','Assets/B/copy.obj')
    def test_tags_and_index_reference_list(self):
        self.file('Assets/a.bin');self.file('Assets/test.zscene','texture "Assets/a.bin"\n')
        self.op('tags','Assets/a.bin',tags='hero,environment,hero,中文')
        self.op('list');text=(self.root/'Library/content-index.txt').read_text()
        self.assertIn('environment,hero,中文',text);self.assertIn('Assets/a.bin',text)
        self.assertEqual(self.db().entries['Assets/a.bin']['tags'],['environment','hero','中文'])
        with self.assertRaises(p.AssetError):self.op('tags','Assets/a.bin',tags='bad\ntag')
    def test_failed_validation_rolls_back_originals_and_new_metadata(self):
        self.file('Assets/a.bin');self.db()
        before={x.relative_to(self.root).as_posix():x.read_bytes() for x in (self.root/'Assets').rglob('*') if x.is_file()}
        with self.assertRaises(p.AssetError):
            b.transaction(self.root,{'Assets/a.bin':None,'Assets/b.zscene':b'texture "Assets/missing.png"\n'})
        after={x.relative_to(self.root).as_posix():x.read_bytes() for x in (self.root/'Assets').rglob('*') if x.is_file()}
        self.assertEqual(before,after)
        self.assertFalse((self.root/'Library/content-transaction').exists())
    def test_write_failure_and_next_import_recover_crash_journal(self):
        self.file('Assets/a.bin','original');self.db()
        atomic=b.atomic
        def fail(path,data):
            if path==self.root/'Assets/new.bin':raise OSError('disk error')
            return atomic(path,data)
        with mock.patch.object(b,'atomic',side_effect=fail):
            with self.assertRaises(OSError):b.transaction(self.root,{'Assets/a.bin':b'changed','Assets/new.bin':b'new'})
        self.assertEqual((self.root/'Assets/a.bin').read_text(),'original')
        journal=self.root/'Library/content-transaction';journal.mkdir()
        (journal/'0').write_bytes(b'original')
        p.write_json(journal/'journal.json',{'files':['Assets/a.bin','Assets/new.bin'],'committed':False})
        self.file('Assets/a.bin','interrupted');self.file('Assets/new.bin','partial')
        # Every writer (including importer) invokes recovery while holding the same lock.
        with p.project_lock(self.root): pass
        self.assertEqual((self.root/'Assets/a.bin').read_text(),'original');self.assertFalse((self.root/'Assets/new.bin').exists())
    def test_collision_path_escape_extension_and_writer_lock(self):
        self.file('Assets/a.bin');self.file('Assets/b.bin');self.db()
        for dest in ['Assets/b.bin','../escaped.bin','Assets/a.png','Assets/a.bin/sub.bin']:
            with self.assertRaises((p.AssetError,OSError)):self.op('move','Assets/a.bin',dest)
        with p.project_lock(self.root):
            with self.assertRaisesRegex(p.AssetError,'Another importer'):self.op('delete','Assets/a.bin')
    def test_copy_in_and_project_template_any_registered_type(self):
        self.file('Editor/ContentTemplates/palette.cube','LUT_3D_SIZE 2\n')
        self.op('template',str(self.root/'Editor/ContentTemplates/palette.cube'),'Assets/palette.cube')
        self.assertEqual(self.db().entries['Assets/palette.cube']['type'],'lut')
        external=self.file('external.ttf',b'font')
        self.op('copy-in',str(external),'Assets/fonts/test.ttf')
        self.assertEqual(self.db().entries['Assets/fonts/test.ttf']['type'],'font')
        with self.assertRaises(p.AssetError):self.op('template',str(external),'Assets/out.ttf')
    def test_empty_folders_and_cancellation_roll_back(self):
        (self.root/'Assets/Empty/Nested').mkdir(parents=True)
        self.op('move','Assets/Empty','Assets/Renamed')
        self.assertTrue((self.root/'Assets/Renamed/Nested').is_dir())
        self.op('delete','Assets/Renamed');self.assertFalse((self.root/'Assets/Renamed').exists())
        self.file('Assets/a.bin','original');self.db()
        atomic=b.atomic
        def cancel(path,data):
            value=atomic(path,data)
            if path==self.root/'Assets/new.bin':p.CANCEL.set()
            return value
        with mock.patch.object(b,'atomic',side_effect=cancel):
            with self.assertRaisesRegex(p.AssetError,'cancelled'):
                b.transaction(self.root,{'Assets/a.bin':b'changed','Assets/new.bin':b'new'})
        self.assertEqual((self.root/'Assets/a.bin').read_text(),'original')
        self.assertFalse((self.root/'Assets/new.bin.zmeta').exists())
    def test_external_change_is_not_overwritten(self):
        path=self.file('Assets/a.bin','before');db=self.db();expected=b.snapshot(db)
        path.write_text('external change')
        with self.assertRaisesRegex(p.AssetError,'changed outside'):
            b.transaction(self.root,{'Assets/a.bin':b'editor change'},expected)
        self.assertEqual(path.read_text(),'external change')

    def test_internal_destinations_and_wrong_creator_extensions_are_rejected(self):
        external=self.file('external.bin')
        for dest in ['Assets/internal.zmeta','Assets/.hidden.bin','Assets/.hidden/file.bin','Assets/bad"name.bin']:
            with self.assertRaises(p.AssetError):self.op('copy-in',str(external),dest)
        with self.assertRaises(p.AssetError):self.op('create','model','Assets/fake.fbx')

    def test_glb_external_resources_and_opaque_move_guard(self):
        doc=json.dumps({'asset':{'version':'2.0'},'images':[{'uri':'tex.png'}]}).encode();doc+=b' '*((-len(doc))%4)
        raw=struct.pack('<III',0x46546c67,2,len(doc)+20)+struct.pack('<II',len(doc),0x4e4f534a)+doc
        self.file('Assets/model.glb',raw);self.file('Assets/tex.png')
        self.assertEqual(self.db().entries['Assets/model.glb']['dependencies'],['Assets/tex.png'])
        with self.assertRaisesRegex(p.AssetError,'Opaque'):self.op('move','Assets/tex.png','Assets/new.png')
        self.assertTrue((self.root/'Assets/tex.png').exists())
        self.file('Assets/model.fbx',b'FBX')
        with self.assertRaisesRegex(p.AssetError,'Blender'):self.op('delete','Assets/tex.png')
        self.op('delete','Assets/model.fbx')
        self.assertFalse((self.root/'Assets/model.fbx').exists())

if __name__=='__main__':unittest.main()
