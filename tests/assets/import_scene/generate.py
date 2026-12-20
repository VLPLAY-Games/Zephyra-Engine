import bpy
from pathlib import Path
root=Path(__file__).resolve().parent
bpy.ops.object.select_all(action='SELECT');bpy.ops.object.delete(use_global=False)
bpy.ops.mesh.primitive_cube_add(size=1, location=(0,0,1));cube=bpy.context.object;cube.name='WeightedCube'
mat=bpy.data.materials.new('FixturePBR');mat.diffuse_color=(.25,.7,.2,1);mat.use_nodes=True
cube.data.materials.append(mat)
bpy.ops.object.armature_add(location=(0,0,0));rig=bpy.context.object;rig.name='FixtureRig'
bpy.ops.object.mode_set(mode='EDIT');bone=rig.data.edit_bones[0];bone.name='Root';bone.head=(0,0,0);bone.tail=(0,0,1)
child=rig.data.edit_bones.new('Tip');child.head=(0,0,1);child.tail=(0,0,2);child.parent=bone
bpy.ops.object.mode_set(mode='OBJECT')
cube.parent=rig;modifier=cube.modifiers.new('Skin','ARMATURE');modifier.object=rig
for name in ['Root','Tip']:cube.vertex_groups.new(name=name)
for v in cube.data.vertices:cube.vertex_groups['Root' if v.co.z<0 else 'Tip'].add([v.index],1,'REPLACE')
rig.pose.bones['Tip'].rotation_mode='XYZ'
for frame,angle in [(1,0),(12,.6),(24,0)]:
 rig.pose.bones['Tip'].rotation_euler=(0,angle,0);rig.pose.bones['Tip'].keyframe_insert('rotation_euler',frame=frame)
bpy.context.scene.frame_start=1;bpy.context.scene.frame_end=24
bpy.ops.export_scene.fbx(filepath=str(root/'rig.fbx'),use_selection=False,add_leaf_bones=False,bake_anim=True,bake_anim_use_all_actions=True,bake_anim_use_nla_strips=False)
bpy.ops.wm.usd_export(filepath=str(root/'rig.usda'),export_animation=True,export_armatures=True,export_materials=True)
print('Fixtures generated')

# Keep generated text fixtures stable without surplus EOF blank lines.
source=root/'rig.usda'
source.write_text(source.read_text().rstrip()+'\n')
