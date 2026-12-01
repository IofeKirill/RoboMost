"""Tessellate the supplied Robot.stp, retaining CAD colors and articulation groups."""
from collections import defaultdict, Counter
import json
from pathlib import Path
import struct
import sys
import numpy as np
from OCP.BRep import BRep_Tool
from OCP.BRepAdaptor import BRepAdaptor_Surface
from OCP.BRepMesh import BRepMesh_IncrementalMesh
from OCP.GeomAbs import GeomAbs_Cylinder
from OCP.Quantity import Quantity_Color, Quantity_TOC_RGB
from OCP.TDF import TDF_Label
from OCP.TopAbs import TopAbs_FACE, TopAbs_REVERSED, TopAbs_SOLID
from OCP.TopExp import TopExp_Explorer
from OCP.TopoDS import TopoDS
from OCP.TopLoc import TopLoc_Location
from OCP.XCAFDoc import XCAFDoc_DocumentTool, XCAFDoc_ColorSurf, XCAFDoc_ColorGen
from step_assembly import read, parts, bounds

AXLE = (0., 20.097, -73.639)
CHASSIS_ORIGIN = (0., AXLE[1], AXLE[2] + 40.)
MOVING = {408: ('lift', 'Подъёмная площадка'), 417: ('lift', 'Серва захвата'),
          418: ('jaw-drive', 'Ведущая губка'), 419: ('jaw-idler', 'Ведомая губка')}
ROOTS = {413: ('wheel-left', (-90.5, AXLE[1], AXLE[2])),
         414: ('wheel-right', (90.5, AXLE[1], AXLE[2]))}

def point(p, origin=CHASSIS_ORIGIN):
    return np.array((origin[2] - p[2], p[1] - origin[1], p[0] - origin[0])) / 1000.

def face_list(shape):
    iterator = TopExp_Explorer(shape, TopAbs_FACE)
    while iterator.More():
        yield TopoDS.Face_s(iterator.Current())
        iterator.Next()

def cylinders(shape):
    axes = Counter()
    for face in face_list(shape):
        surface = BRepAdaptor_Surface(face)
        if surface.GetType() != GeomAbs_Cylinder:
            continue
        c = surface.Cylinder()
        p, n = c.Location(), c.Axis().Direction()
        xyz = [p.X(), p.Y(), p.Z()]
        direction = [n.X(), n.Y(), n.Z()]
        component = max(range(3), key=lambda i: abs(direction[i]))
        xyz[component] = 0
        axes[tuple(round(x, 3) for x in [c.Radius(), *xyz, *direction])] += 1
    return axes.most_common(30)

def main(source, output):
    document = read(source)
    instances = list(parts(document))
    # Pin the export to this assembly revision. STEP entity ordering can change
    # after resaving in KOMPAS, so fail if a moving part is no longer at its CAD position.
    assert len(instances) == 423
    assert instances[418][0][-1] == '01_Drive_Jaw' and instances[419][0][-1] == '02_Idler_Jaw'
    assert all(abs(bounds(instances[i][1])[4] - bounds(instances[i][1])[1] - 100) < .1 for i in ROOTS)
    for i in (408, 416, 417, 418, 419, 421):
        print(i, cylinders(instances[i][1]), flush=True)
    colortool = XCAFDoc_DocumentTool.ColorTool_s(document.Main())
    shape_tool = XCAFDoc_DocumentTool.ShapeTool_s(document.Main())
    def color(label):
        value=Quantity_Color()
        for kind in (XCAFDoc_ColorSurf,XCAFDoc_ColorGen):
            if colortool.GetColor_s(label,kind,value):
                return tuple(round(x,4) for x in (value.Red(),value.Green(),value.Blue()))
        return None
    total = {'asset': {'version': '2.0', 'generator': 'RoboMost STEP export'}, 'scene': 0,
             'scenes': [{'nodes':[0,1,2]}], 'nodes':[{'name':name,'children':[]} for name in ('body','wheel-left','wheel-right')],
             'materials': [], 'meshes': [], 'accessors': [], 'bufferViews': [], 'buffers': []}
    data=bytearray()
    material_ids={}
    def accessor(array, kind, component, target, limits=False):
        buffer_views=total['bufferViews']; accessors=total['accessors']
        offset=len(data); block=array.tobytes()
        buffer_views.append({'buffer':0,'byteOffset':offset,'byteLength':len(block),'target':target})
        data.extend(block)
        data.extend(b'\0'*((-len(data))%4))
        row={'bufferView':len(buffer_views)-1,'componentType':component,'type':kind,'count':len(array)}
        if limits:
            row.update(min=array.min(axis=0).tolist(),max=array.max(axis=0).tolist())
        accessors.append(row)
        return len(accessors)-1
    color_groups=defaultdict(lambda:defaultdict(list))
    for i,(labels,shape,label) in enumerate(instances):
        rootname, origin = ROOTS.get(i, (str(i) if i in MOVING else 'body', CHASSIS_ORIGIN))
        original=shape_tool.GetShape_s(label)
        colors=[color(face_label) if shape_tool.FindSubShape(label,face,face_label) else None
                for face in face_list(original) for face_label in [TDF_Label()]]
        fallback=color(label) or (.32,.34,.36)
        if i in (418,419):fallback=(.86,.25,.025) if i==418 else (.025,.34,.48)
        lid_faces = []
        if i == 406:
            # KOMPAS packs the tray and removable lid in one STEP compound.
            solids = TopExp_Explorer(shape, TopAbs_SOLID)
            while solids.More():
                solid = solids.Current()
                if bounds(solid) == (-73., 44., -98., 73., 46., 98.):
                    lid_faces.extend(face_list(solid))
                solids.Next()
            if not lid_faces:
                raise ValueError('Could not identify the separate tray lid')
        BRepMesh_IncrementalMesh(shape,.13,False,.30,False)
        for f,face in enumerate(face_list(shape)):
            if any(face.IsSame(lid_face) for lid_face in lid_faces):
                continue
            location=TopLoc_Location()
            mesh=BRep_Tool.Triangulation_s(face,location)
            if mesh is None or not mesh.NbTriangles():continue
            transform=location.Transformation()
            positions=np.array([point(node.Coord(),origin) for j in range(1,mesh.NbNodes()+1) for node in [mesh.Node(j).Transformed(transform)]],dtype='<f4')
            indices=np.array([mesh.Triangle(j).Get() for j in range(1,mesh.NbTriangles()+1)],dtype='<u4')-1
            if face.Orientation()==TopAbs_REVERSED:indices=indices[:,[0,2,1]]
            tris=positions[indices];cross=np.cross(tris[:,1]-tris[:,0],tris[:,2]-tris[:,0])
            normals=np.zeros_like(positions)
            for col in range(3):np.add.at(normals,indices[:,col],cross)
            normals/=np.maximum(np.linalg.norm(normals,axis=1,keepdims=True),1e-20)
            shade=(colors[f] if f<len(colors) else None) or fallback
            if i in ROOTS:
                shade=(.015,.19,.62) if np.max(np.hypot(positions[:,0],positions[:,1]))<.0443 else (.88,.88,.84)
            if i in (418,419):shade=fallback
            color_groups[rootname][shade].append((positions,normals,indices))
        if i%75==0:print('meshed',i,flush=True)
    for group, materials in color_groups.items():
        primitive=[]
        for rgb, chunks in sorted(materials.items()):
            if rgb not in material_ids:
                material_ids[rgb]=len(total['materials'])
                total['materials'].append({'pbrMetallicRoughness':{'baseColorFactor':[*rgb,1], 'metallicFactor':.03,'roughnessFactor':.78},'doubleSided':True})
            pos, normal, index=zip(*chunks)
            shift=0; indices=[]
            for verts, face in zip(pos,index):
                indices.append((face+shift).ravel());shift+=len(verts)
            primitive.append({'attributes':{'POSITION':accessor(np.concatenate(pos),'VEC3',5126,34962,True),
                                             'NORMAL':accessor(np.concatenate(normal),'VEC3',5126,34962)},
                              'indices':accessor(np.concatenate(indices),'SCALAR',5125,34963),'material':material_ids[rgb]})
        mesh_id=len(total['meshes']);total['meshes'].append({'primitives':primitive})
        if group in ('body','wheel-left','wheel-right'):
            total['nodes'][('body','wheel-left','wheel-right').index(group)]['mesh']=mesh_id
        else:
            part=int(group);node={'name':f'{MOVING[part][0]} #{part}','mesh':mesh_id}
            total['nodes'][0]['children'].append(len(total['nodes']));total['nodes'].append(node)
    total['buffers'].append({'byteLength':len(data)})
    doc=json.dumps(total,separators=(',',':')).encode()
    doc+=b' '*((-len(doc))%4)
    output.parent.mkdir(parents=True,exist_ok=True)
    with output.open('wb') as file:
        file.write(struct.pack('<4sII',b'glTF',2,28+len(doc)+len(data)))
        file.write(struct.pack('<I4s',len(doc),b'JSON'));file.write(doc)
        file.write(struct.pack('<I4s',len(data),b'BIN\0'));file.write(data)
    print(output, output.stat().st_size, flush=True)

if __name__ == '__main__':
    main(Path(sys.argv[1]),Path(sys.argv[2]))
