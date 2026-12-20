"""Original deterministic static-mesh fixture with two UV sets and vertex colors."""
import base64
import json
from pathlib import Path
import struct


def static_gltf(path, side=16):
    positions=[];normals=[];uv=[];uv2=[];colors=[];indices=[]
    for y in range(side+1):
        for x in range(side+1):
            positions.extend((x,0,y));normals.extend((0,1,0));uv.extend((x/side,y/side))
            uv2.extend((round(x/side*65535),round(y/side*65535)));colors.extend((255,128,64,255))
    for y in range(side):
        for x in range(side):
            a=y*(side+1)+x;b=a+1;c=a+side+1;d=c+1;indices.extend((a,c,b,b,c,d))
    views=[];accessors=[];raw=bytearray()
    count=(side+1)**2
    for data,code,component,typ,n,normalized in [(positions,'f',5126,'VEC3',count,False),(normals,'f',5126,'VEC3',count,False),
            (uv,'f',5126,'VEC2',count,False),(uv2,'H',5123,'VEC2',count,True),(colors,'B',5121,'VEC4',count,True),
            (indices,'I',5125,'SCALAR',len(indices),False)]:
        raw.extend(b'\0'*(-len(raw)%4));block=struct.pack('<%d%s'%(len(data),code),*data)
        views.append({'buffer':0,'byteOffset':len(raw),'byteLength':len(block)});raw.extend(block)
        accessors.append({'bufferView':len(views)-1,'componentType':component,'count':n,'type':typ})
        if normalized:accessors[-1]['normalized']=True
    accessors[0]['min']=[0,0,0];accessors[0]['max']=[side,0,side]
    doc={'asset':{'version':'2.0'},'buffers':[{'byteLength':len(raw),'uri':'data:application/octet-stream;base64,'+base64.b64encode(raw).decode()}],
         'bufferViews':views,'accessors':accessors,'meshes':[{'primitives':[{'attributes':{'POSITION':0,'NORMAL':1,'TEXCOORD_0':2,'TEXCOORD_1':3,'COLOR_0':4},'indices':5,'material':0}]}],
         'materials':[{'name':'PreservedMaterial','pbrMetallicRoughness':{'baseColorFactor':[.2,.7,.3,1],'roughnessFactor':.8}}],
         'nodes':[{'mesh':0}],'scenes':[{'nodes':[0]}],'scene':0}
    Path(path).write_text(json.dumps(doc))
