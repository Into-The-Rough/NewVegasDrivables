"""Author the rear ramp and hollow parked-access collision from the supplied meshes."""
from collections import defaultdict
import hashlib
from pathlib import Path
import numpy as np
from pyffi.formats.nif import NifFormat as N
from build_alien_craft import clone_block,load
from build_phys_proxy import convex_shape

ROOT=Path(__file__).resolve().parents[1]
SCALE=.85
AXES=np.array([[0,1,0],[-1,0,0],[0,0,1]],dtype=float)
OPEN_ANGLE=-90.
OPEN_ROTATION=np.array([[0.,0.,-1.],[0.,1.,0.],[1.,0.,0.]])
#the donor models only the exposed lower belt, the hidden upper run is closed here
BELT=[(-229.375,80.6),(230.25,80.6),(229.6875,67.03),(224.625,49.515625),
    (166.6875,9.486328),(145.5625,3.15332),(-137.1875,3.15332),(-159.375,7.4453125),
    (-228.25,35.625),(-229.375,58.546875)]
BELT_THICKNESS=6.25*SCALE
BELLY=29.390625*SCALE
GLACIS=((197.5,29.390625),(249.,50.65625))


def triangle_key(points):
    return tuple(sorted(map(tuple,np.round(points,3))))


def source_transform(points):
    result=np.asarray(points)@AXES.T
    result[:,0]-=25
    return result*SCALE


def measure(sources):
    by_file={s['file']:s for s in sources}
    bare=by_file['MarineAPCNoDoors.nif'];vertices=np.array(bare['vertices'])
    fixed={triangle_key(vertices[t]) for t in bare['triangles']}
    rest=by_file['MarineAPCClosed.nif'];opened=by_file['MarineAPCOpen.nif']
    rest_points=np.array(rest['vertices']);open_points=np.array(opened['vertices'])
    stationary={triangle_key(rest_points[t]) for t in rest['triangles']} & {triangle_key(open_points[t]) for t in opened['triangles']}
    fixed|=stationary
    parts=[]
    for filename in ('MarineAPCClosed.nif','MarineAPCOpen.nif'):
        source=by_file[filename];points=np.array(source['vertices']);triangles=np.array(source['triangles'])
        mask=np.array([triangle_key(points[t]) not in fixed and points[t,2].mean()<190 for t in triangles])
        assert mask.sum()==228
        used=np.unique(triangles[mask]);uv=np.array(source['uvs']);matches=defaultdict(list)
        for i in used:matches[tuple(uv[i])].append(points[i])
        matches={key:np.unique(values,axis=0) for key,values in matches.items()}
        parts.append((used,matches,source_transform(points[used])))
    keys=[key for key in parts[0][1] if key in parts[1][1] and len(parts[0][1][key])==len(parts[1][1][key])==1]
    closed=source_transform([parts[0][1][key][0] for key in keys])
    opened=source_transform([parts[1][1][key][0] for key in keys])
    translation=np.mean(opened-closed@OPEN_ROTATION.T,axis=0)
    translation[1]=0
    pivot=np.linalg.lstsq(np.eye(3)-OPEN_ROTATION,translation,rcond=None)[0]
    error=np.linalg.norm((closed-pivot)@OPEN_ROTATION.T+pivot-opened,axis=1)
    assert len(keys)>=70 and error.max()<.12
    return dict(indices=parts[0][0].tolist(),pivot=pivot.tolist(),open_degrees=OPEN_ANGLE,
        source_open_fit_max_error=float(error.max()),source_open_fit_points=len(keys),
        closed_points=parts[0][2].tolist(),open_reference_points=parts[1][2].tolist())


def box(low,high):
    return np.array([[x,y,z] for x in (low[0],high[0]) for y in (low[1],high[1]) for z in (low[2],high[2])])


def floor_lines():
    #the bottom plate, the glacis and the belt underside runs under 45 degrees, extended past the sprocket and idler
    (gx0,gz0),(gx1,gz1)=[((x-25)*SCALE,z*SCALE) for x,z in GLACIS]
    lines=[(0.,BELLY,0.),(gx0,gz0,(gz1-gz0)/(gx1-gx0))]
    points=np.array([((x-25)*SCALE,z*SCALE) for x,z in BELT])
    for a,b in zip(points,np.roll(points,-1,axis=0)):
        d=b-a;normal=np.array([-d[1],d[0]])/np.linalg.norm(d)
        if normal[1]< -np.sqrt(.5):
            p=a+normal*BELT_THICKNESS/2;lines.append((p[0],p[1],d[1]/d[0]))
    return lines


def floor_z(x):
    return np.max([z+slope*(np.asarray(x,dtype=float)-x0) for x0,z,slope in floor_lines()],axis=0)


def floor_stations(x0,x1):
    stations=[x0,x1];lines=floor_lines()
    for i,(ax,az,a) in enumerate(lines):
        for bx,bz,b in lines[i+1:]:
            if a==b:continue
            x=(bz-az+a*ax-b*bx)/(a-b)
            if x0<x<x1 and abs(az+a*(x-ax)-floor_z(x))<1e-6:stations.append(x)
    return sorted(stations)


def lift(points):
    points=np.array(points,dtype=float);points[:,2]=np.maximum(points[:,2],floor_z(points[:,0]))
    return points


def side_wedge(x0,x1,inner0,inner1,sign,high=183.5):
    return np.array([[x,sign*y,z] for x in floor_stations(x0,x1) for y in (np.interp(x,(x0,x1),(inner0,inner1)),130.)
        for z in (float(floor_z(x)),high)])


def hollow_parts():
    floor=40.625*SCALE;ceiling=208.5*SCALE;bulkhead=(62.5625-25)*SCALE
    rear=(-234.875-25)*SCALE;wide=105.4375*SCALE;narrow=46.875*SCALE
    parts=[('floor',np.array([[x,y,z] for x in floor_stations(-220.75,bulkhead) for y in (-130,130) for z in (float(floor_z(x)),floor)])),
        ('ceiling',box((rear,-130,ceiling),(bulkhead,130,183.5))),
        ('front',np.array([[x,y,z] for y in (-130,130) for x,z in
            ([(x,float(floor_z(x))) for x in floor_stations(bulkhead,215)]+[(232,155),(170,203),(bulkhead,203)])])),
        ('rear_lintel',box((-227.5,-96.25*SCALE,186.625*SCALE),(rear,96.25*SCALE,183.5)))]
    for sign,side in ((1,'left'),(-1,'right')):
        y0,y1=sorted((sign*73.1875*SCALE,sign*106.375*SCALE))
        parts.append((side+'_bench',box(((-211.125-25)*SCALE,y0,83.8125*SCALE),((-32.90625-25)*SCALE,y1,87.875*SCALE))))
        parts.append((side+'_rear_jamb',side_wedge(-248,rear,96.25*SCALE,96.25*SCALE,sign)))
        parts.append((side+'_rear_return',side_wedge(rear,(-215.25-25)*SCALE,96.25*SCALE,wide,sign)))
        parts.append((side+'_cargo_wall',side_wedge((-215.25-25)*SCALE,(-33.9375-25)*SCALE,wide,wide,sign)))
        parts.append((side+'_front_taper',side_wedge((-33.9375-25)*SCALE,(-7.67578125-25)*SCALE,73.1875*SCALE,narrow,sign)))
        parts.append((side+'_front_wall',side_wedge((-7.67578125-25)*SCALE,bulkhead,narrow,narrow,sign)))
    return parts


def compound(parts):
    shape=N.bhkListShape();shape.material.material=5
    for i in range(6):shape.unknown_floats[i]=-0.0 if i in (2,5) else 0.
    for _,points in parts:
        child,_,_=convex_shape(points,5);shape.add_shape(child)
    for i in range(shape.num_unknown_ints):shape.unknown_ints[i]=0
    return shape


def write_hull_variants(directory,spec):
    template=ROOT/'mod/meshes/drivables/roadside/MailboxCollapsed.nif'
    results={}
    closed=lift(spec['closed_points']);pivot=np.array(spec['pivot'])
    for state,points in (('closed',closed),('open',(closed-pivot)@OPEN_ROTATION.T+pivot)):
        data=load(template);donor=data.roots[0].collision_object.body
        assert donor.mass==0 and donor.motion_system==7 and donor.quality_type==1 and donor.havok_col_filter.layer==1
        root=N.BSFadeNode();root.name=('MarineAPCHull'+state.title()).encode();root.flags=14;root.rotation.set_identity();root.scale=1
        body=clone_block(donor);body.shape=compound([*hollow_parts(),('rear_ramp',points)])
        collision=N.bhkCollisionObject();collision.target=root;collision.flags=1;collision.body=body;root.collision_object=collision
        flags=N.BSXFlags();flags.name=b'BSX';flags.integer_data=2;root.add_extra_data(flags)
        all_points=np.vstack([p for _,p in hollow_parts()]+[points])
        low=all_points.min(axis=0);high=all_points.max(axis=0)
        bound=N.BSBound();bound.name=b'BBX';bound.center.x,bound.center.y,bound.center.z=(low+high)/2;bound.dimensions.x,bound.dimensions.y,bound.dimensions.z=(high-low)/2;root.add_extra_data(bound)
        data.roots=[root];path=directory/f'marine_apc_hull_{state}.nif'
        with path.open('wb') as stream:data.write(stream)
        results[state]=dict(file=path.name,sha256=hashlib.sha256(path.read_bytes()).hexdigest(),minimum=low.tolist(),maximum=high.tolist())
    return results


def report(spec,variants):
    parts=hollow_parts()
    return dict(node='RearRamp',pivot=spec['pivot'],rest_rotation='identity',rotation_axis='local Y',open_degrees=OPEN_ANGLE,
        source_open_fit_max_error=spec['source_open_fit_max_error'],source_open_fit_points=spec['source_open_fit_points'],
        ramp_triangles=228,fixed_hinge_triangles=40,hull_shapes=len(parts)+1,hull_parts=[dict(name=name,points=points.tolist()) for name,points in parts],
        floor_z=40.625*SCALE,ceiling_z=208.5*SCALE,interior_headroom=(208.5-40.625)*SCALE,
        doorway_width=192.5*SCALE,lintel_z=186.625*SCALE,collision_variants=variants,
        player_clearance='requires verified controller dimensions; aperture is unchanged',
        threshold='floor collision bridges the short source hinge-to-floor gap; no visible geometry added')
