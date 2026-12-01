"""Fit the pilot station and expose the inner faces of the light-plane cabin."""
import argparse
from pathlib import Path
import numpy as np
from scipy.spatial import ConvexHull
from build_boat02 import box, geometry
from build_vertibird_onebody import load, find, make_node

ROOT = Path(__file__).resolve().parents[1]
WINDOWS = {'Front': tuple(range(553,579)), 'L': (298,299), 'R': (314,1124)}
MODEL = ROOT/'mod/meshes/drivables/smallplane/smallplane_onebody.nif'


def install(root):
    if find(root,'PlanePilotFit'):
        return
    body = find(root,'Body')
    for name in ('PlanePilotSeat','PlanePilotBack'):
        shape = find(root,name)
        shape.translation.x -= 14
        shape.translation.y -= 5
        shape.translation.z -= 2
    yoke = find(root,'PlaneYoke')
    for v in yoke.data.vertices:
        v.y = 18+(v.y-23)*14/11
    yoke.data.update_center_radius()
    find(root,'PlaneControlColumn').translation.y -= 5
    props = list(find(root,'PlaneFloor').properties)
    shell = find(root,'PlaneMesh_body')
    points = np.array([(v*shell.get_transform(body)).as_list() for v in shell.data.vertices])
    faces = np.array(list(shell.data.get_triangles()))
    donor = load(ROOT/'mod/meshes/drivables/vertibird/vertibird_onebody.nif')
    glass_props = list(find(donor.roots[0],'VertibirdGlassL').properties)
    window_indices = {i for indices in WINDOWS.values() for i in indices}
    for name,indices in WINDOWS.items():
        selected = faces[list(indices)]
        used = sorted(set(selected.flatten()))
        mapping = {old:new for new,old in enumerate(used)}
        body.add_child(geometry('PlaneGlass'+name,points[used],
            [[mapping[int(i)] for i in tri] for tri in selected],glass_props))
    shell.data.set_triangles([tri.tolist() for i,tri in enumerate(faces) if i not in window_indices])
    faces = np.array(list(shell.data.get_triangles()))
    centre = points[faces].mean(axis=1)
    selected = faces[(centre[:,0]>90)&(centre[:,0]<215)&(abs(centre[:,1])<55)&(centre[:,2]>99)]
    used = sorted(set(selected.flatten()))
    mapping = {old:new for new,old in enumerate(used)}
    lining = geometry('PlaneCabinLining',points[used],
        [[mapping[int(i)] for i in tri[::-1]] for tri in selected],list(shell.properties))
    for uv,index in zip(lining.data.uv_sets[0],used):
        uv.u,uv.v = shell.data.uv_sets[0][index].as_list()
    lining.update_tangent_space()
    body.add_child(lining)
    edge = [(95,52,170),(123.4,47.3,165.9),(174.6,43.9,157.3),
            (179.6,43.6,156.9),(188.3,41.9,156.2),(199.7,40.6,155.1),
            (204,30.5,159.2),(204.8,18.4,162.3),(203.8,0,164.4)]
    perimeter = edge+[(x,-y,z) for x,y,z in reversed(edge[:-1])]
    vertices,triangles = [],[]
    for a,b in zip(perimeter,perimeter[1:]+perimeter[:1]):
        quad = np.array([a,b,(b[0],b[1],99),(a[0],a[1],99)])
        normal = np.cross(quad[1]-quad[0],quad[2]-quad[0])
        if np.dot(normal,np.array((150,0,140))-quad.mean(axis=0)) < 0:
            quad = quad[::-1]
        start = len(vertices)
        vertices.extend(quad)
        triangles.extend([(start,start+1,start+2),(start,start+2,start+3)])
    start = len(vertices)
    vertices.append((150,0,99))
    vertices.extend((x,y,99) for x,y,z in reversed(perimeter))
    triangles.extend((start,start+1+i,start+1+(i+1)%len(perimeter)) for i in range(len(perimeter)))
    body.add_child(geometry('PlaneLowerCabin',vertices,triangles,props))
    section = [(52,99),(-52,99)]
    for tri in points[faces]:
        for a,b in zip(tri,np.roll(tri,-1,axis=0)):
            if (a[0]-95)*(b[0]-95) < 0:
                p = a+(b-a)*(95-a[0])/(b[0]-a[0])
                if abs(p[1]) < 60 and p[2] >= 99:
                    section.append(tuple(p[1:]))
    section = np.unique(np.round(section,5),axis=0)
    outline = [(95,*section[i]) for i in ConvexHull(section).vertices]
    body.add_child(geometry('PlaneRearBulkhead',outline,
        [(0,i,i+1) for i in range(1,len(outline)-1)],props))
    for side,y in [('L',30),('R',6)]:
        body.add_child(box('PlanePedal'+side,(179,y,100),(8,5,1),props))
    find(root,'PlaneSeat').translation.x = 136
    find(root,'PlaneSeat').translation.y = 18
    find(root,'PlaneSeat').translation.z = 55.8
    body.add_child(make_node('PlanePilotFit',(136,18,55.8)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--source',type=Path,default=MODEL)
    parser.add_argument('--output',type=Path,default=MODEL)
    args = parser.parse_args()
    data = load(args.source)
    install(data.roots[0])
    with args.output.open('wb') as stream:
        data.write(stream)
