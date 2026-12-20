"""Generate the original, dependency-free test rigs shipped with this example."""
import base64
import json
import math
from pathlib import Path
import struct


def make(path, length=1.0):
    data = bytearray()
    views, accessors = [], []

    def add(values, kind, components, component_type=5126):
        while len(data) % 4:
            data.append(0)
        start = len(data)
        fmt = {5126: 'f', 5123: 'H', 5121: 'B'}[component_type]
        data.extend(struct.pack('<' + fmt * len(values), *values))
        views.append({'buffer': 0, 'byteOffset': start, 'byteLength': len(data)-start})
        accessors.append({'bufferView': len(views)-1, 'componentType': component_type,
                          'count': len(values)//components, 'type': kind})
        return len(accessors)-1

    # Two ribbons around a two-segment leg. The upper and lower strips use
    # separate joints, making GPU/CPU pose changes easy to compare in pixels.
    positions, joints, weights, indices = [], [], [], []
    for segment in range(2):
        top = (2-segment)*length
        bottom = (1-segment)*length
        positions += [-.18, top, 0, .18, top, 0, -.18, bottom, 0, .18, bottom, 0]
        joints += [segment+1, 0, 0, 0]*4
        weights += [1, 0, 0, 0]*4
        base = segment*4
        indices += [base, base+2, base+1, base+1, base+2, base+3]
    pos = add(positions, 'VEC3', 3)
    joint = add(joints, 'VEC4', 4, 5121)
    weight = add(weights, 'VEC4', 4)
    idx = add(indices, 'SCALAR', 1, 5123)
    bind = []
    for y in [2*length, 2*length, length, 0]:
        m = [0.0]*16
        for i in [0, 5, 10, 15]:
            m[i] = 1
        m[13] = -y
        bind += m
    ibm = add(bind, 'MAT4', 16)
    times = add([0, .25, .5, .75, 1], 'SCALAR', 1)
    animations = []
    for name, speed, angle in [('Idle', 0, 0), ('Walk', 1, 25), ('Run', 2, 45), ('Wave', 0, 65)]:
        rots, translations = [], []
        for step in range(5):
            a = math.radians(angle)*math.sin(step*math.pi/2)/2
            rots += [math.sin(a), 0, 0, math.cos(a)]
            translations += [0, 2*length, speed*step/4]
        rotation = add(rots, 'VEC4', 4)
        translation = add(translations, 'VEC3', 3)
        animations.append({'name': name, 'samplers': [
            {'input': times, 'output': rotation}, {'input': times, 'output': translation}],
            'channels': [{'sampler': 0, 'target': {'node': 2, 'path': 'rotation'}},
                         {'sampler': 1, 'target': {'node': 0, 'path': 'translation'}}]})
    model = {'asset': {'version': '2.0', 'generator': 'Zephyra original test fixture'},
             'scene': 0, 'scenes': [{'nodes': [0, 4]}],
             'nodes': [{'name': 'Root', 'translation': [0, 2*length, 0], 'children': [1]},
                       {'name': 'Hip', 'children': [2]},
                       {'name': 'Knee', 'translation': [0, -length, 0], 'children': [3]},
                       {'name': 'Foot', 'translation': [0, -length, 0]},
                       {'name': 'Mesh', 'mesh': 0, 'skin': 0}],
             'skins': [{'joints': [0, 1, 2, 3], 'inverseBindMatrices': ibm}],
             'meshes': [{'primitives': [{'attributes': {'POSITION': pos, 'JOINTS_0': joint,
                                                       'WEIGHTS_0': weight}, 'indices': idx, 'material': 0}]}],
             'materials': [{'doubleSided': True, 'pbrMetallicRoughness': {
                 'baseColorFactor': [.1, .8, 1, 1], 'metallicFactor': 0, 'roughnessFactor': .8}}],
             'animations': animations, 'bufferViews': views, 'accessors': accessors,
             'buffers': [{'byteLength': len(data), 'uri': 'data:application/octet-stream;base64,'
                          + base64.b64encode(data).decode()}]}
    path.write_text(json.dumps(model, indent=2)+'\n')


if __name__ == '__main__':
    folder = Path(__file__).resolve().parent
    make(folder/'Character.gltf')
    make(folder/'TallCharacter.gltf', 1.5)
