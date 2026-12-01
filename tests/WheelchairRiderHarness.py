"""Exercise the shipped chair and vanilla skeleton through production contact IK."""
from pathlib import Path
import argparse
import json
import subprocess
import sys
import tempfile
import numpy as np
from scipy.spatial import ConvexHull

root = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(root/'tools'))
from validate_wheelchair_rider_kf import load_nif, animation_pose, connected_bounds, NifFormat

parser = argparse.ArgumentParser()
parser.add_argument('--export', type=Path)
args = parser.parse_args()

def block(text, marker):
    start = text.index(marker)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

def surface_distance(points,triangles):
 a,b,c=triangles[:,0],triangles[:,1],triangles[:,2]
 ab=b-a;ac=c-a;normal=np.cross(ab,ac);normal/=np.linalg.norm(normal,axis=1)[:,None]
 answer=[]
 for p in points:
  height=((p-a)*normal).sum(1);q=p-height[:,None]*normal
  inside=np.ones(len(a),bool)
  distances=[]
  for u,v in ((a,b),(b,c),(c,a)):
   edge=v-u;inside &= (np.cross(edge,q-u)*normal).sum(1)>=-1e-7
   t=np.clip(((p-u)*edge).sum(1)/(edge*edge).sum(1),0,1)
   distances.append(np.linalg.norm(p-u-t[:,None]*edge,axis=1))
  answer.append(np.minimum(np.where(inside,abs(height),np.inf),np.minimum.reduce(distances)).min())
 return np.array(answer)

def intersects(triangle, points, hull):
    edges=np.roll(triangle,1,axis=0)-triangle
    faces=points[hull.simplices]
    hull_edges=(np.roll(faces,1,axis=1)-faces).reshape(-1,3)
    axes=np.concatenate((hull.equations[:,:3],np.cross(edges[0],edges[1])[None],
                         np.cross(edges[:,None],hull_edges).reshape(-1,3)))
    axes=axes[np.linalg.norm(axes,axis=1)>1e-7]
    a=triangle@axes.T;b=points[hull.vertices]@axes.T
    return not ((a.max(0)<b.min(0)-1e-6)|(b.max(0)<a.min(0)-1e-6)).any()

ledger_path = root/'tests/RiderBoneLedgerHarness.py'
context = {'__file__': str(ledger_path)}
exec(compile(ledger_path.read_text().split('with tempfile.TemporaryDirectory()')[0], str(ledger_path), 'exec'), context)
fixture = context['code'].split('using namespace Drivables;\nstatic float Ortho')[0]
fixture = fixture.replace('struct Transform {', 'struct Transform {float scale=1;')
fixture = fixture.replace('operator const float*()', 'NiMatrix33& MultiplyMatrices(const NiMatrix33&); operator const float*()')
fixture += '\nNiMatrix33& NiMatrix33::MultiplyMatrices(const NiMatrix33& rhs) {NiMatrix33 copy=rhs; Multiply(this,this,&copy); return *this;}\n'
fixture += '\nusing NiTransform=Transform;\n#include "dynamics/WheelchairPose.h"\n'
fixture += '#include "dynamics/CycleContact.h"\n'
rider = (root/'drivables/RiderAnim.cpp').read_text()
fixture += 'namespace Drivables {\n' + block(rider, 'static float SolveBicycleRiderLeg(') + '\n'
fixture += block(rider, 'float SolveRiderLeg(') + '\n}\n'
module = (root/'drivables/WheelchairRider.cpp').read_text()
fixture += module[module.index('namespace Drivables::WheelchairRider'):]

skeleton = load_nif(root/'assets/work/wheelchair/rider_sources/vanilla_skeleton.nif')
clip = load_nif(root/'assets/work/wheelchair/rider_sources/wheelchair_chair_template.kf')
original = load_nif(root/'assets/work/wheelchair/rider_sources/vanilla_dynamicidle_chairsit.kf')
original_links = {link.get_node_name():link for link in original.roots[0].controlled_blocks}
#0xa50f60 normalizes the decoded spline quaternion through 0xa4ff00
for link in clip.roots[0].controlled_blocks:
    interp=link.interpolator
    if not isinstance(interp,NifFormat.NiTransformInterpolator): continue
    old=original_links[link.get_node_name()].interpolator
    if not interp.data.translations.num_keys and old.translation.x < -1e20:
        interp.translation.x=interp.translation.y=interp.translation.z=-3.402823466e38
    quats=[interp.rotation]
    if interp.data: quats.extend(key.value for key in interp.data.quaternion_keys)
    for q in quats:
        length=np.linalg.norm([q.w,q.x,q.y,q.z])
        if 0<length<2:
            q.w,q.x,q.y,q.z=np.array([q.w,q.x,q.y,q.z])/length
pose = animation_pose(skeleton, clip.roots[0])
nodes = [n for n in skeleton.get_global_iterator() if isinstance(n, NifFormat.NiAVObject) and n.name]
index = {n.name: i for i,n in enumerate(nodes)}
parents = {c.name: p.name for p in nodes if isinstance(p,NifFormat.NiNode) for c in p.children if c}
axis = np.array([[0,1,0],[-1,0,0],[0,0,1]])
world = {n.name: (axis@np.array(pose(n.name)[0]),axis@np.array(pose(n.name)[1])) for n in nodes}
rows = []
for n in nodes:
    r,p = world[n.name]
    if n.name in parents and n.name != b'Bip01 NonAccum':
        pr,pp = world[parents[n.name]];r,p = pr.T@r,pr.T@(p-pp);parent = index[parents[n.name]]
    else:
        parent = -1
    rows.append([parent,*r.flat,*p])
fields = [('nodes', 'spine', 'Spine'),('nodes','spine1','Spine1'),('nodes','spine2','Spine2'),
          ('nodes','neck','Neck'),('nodes','head','Head'),('legNodes','pelvis','Pelvis')]
for table,part in [('nodes','Clavicle'),('nodes','UpperArm'),('nodes','Forearm'),('nodes','Hand'),
                   ('legNodes','Thigh'),('legNodes','Calf'),('legNodes','Foot'),('legNodes','Toe0')]:
    for side in 'LR':
        field = {'UpperArm':'upperArm','Toe0':'toe'}.get(part,part.lower())+side
        fields.append((table,field,side+' '+part))
assignments = '\n'.join(f'r.{t}.{f}=&bones[{index[("Bip01 "+n).encode()]}];' for t,f,n in fields)
fixture += r'''
using namespace Drivables;
int main(){
 unsigned count;assert(scanf("%u",&count)==1);std::vector<NiAVObject> bones(count);std::vector<Transform> base(count);
 for(unsigned i=0;i<count;i++){
  int parent;assert(scanf("%d",&parent)==1);
  if(parent>=0){bones[i].m_parent=&bones[parent];bones[parent].children.push_back(&bones[i]);}
  for(auto& row:base[i].rotate.cr)for(auto& v:row)assert(scanf("%f",&v)==1);
  auto& p=base[i].translate;assert(scanf("%f%f%f",&p.x,&p.y,&p.z)==3);
  if(parent<0){p.x+=WheelchairPose::kSeat.x;p.y+=WheelchairPose::kSeat.y;p.z+=WheelchairPose::kSeat.z;}
 }
 BicycleRider r;
''' + assignments + r'''
 NiAVObject frame;
 auto elbowCheck=[&](){
  for(auto pair:{std::pair{r.nodes.upperArmL,r.nodes.forearmL},std::pair{r.nodes.upperArmR,r.nodes.forearmR}}){
   auto& a=pair.first->m_transformWorld.rotate;
   auto& b=pair.second->m_transformWorld.rotate;
   float y=0,z=0;for(unsigned row=0;row<3;row++){y+=a.cr[row][1]*b.cr[row][0];z+=a.cr[row][2]*b.cr[row][0];}
   assert(y<0&&std::fabs(z)<.002f);
  }
 };
 for(unsigned sample=0;sample<241;sample++){
  r.ledger={};for(unsigned i=0;i<count;i++)bones[i].m_transformLocal=base[i];
  for(auto& bone:bones)if(!bone.m_parent)UpdateSceneObject((UInt8*)&bone);
  ++s_frame;r.nodesResolved=r.legNodesResolved=true;r.nodesEpoch=r.legEpoch=SeatNodeEpoch::g_current;
  BeginRiderBonePass(r);WheelchairRider::s_phase=sample/240.0f*WheelchairPose::kCycle;
  assert(WheelchairRider::Apply(r,&frame,0,0,false));
  std::vector<Transform> first(count);for(unsigned i=0;i<count;i++)first[i]=bones[i].m_transformWorld;
  BeginRiderBonePass(r);assert(WheelchairRider::Apply(r,&frame,0,0,false));
  for(unsigned i=0;i<count;i++){
   auto& t=bones[i].m_transformWorld;
   for(unsigned row=0;row<3;row++)for(unsigned col=0;col<3;col++)assert(std::fabs(t.rotate.cr[row][col]-first[i].rotate.cr[row][col])<.001f);
   float gap=RiderIK::Length({t.translate.x-first[i].translate.x,t.translate.y-first[i].translate.y,t.translate.z-first[i].translate.z});
   if(gap>=.001f){fprintf(stderr,"sample %u node %u repeat %.6f\n",sample,i,gap);return 1;}
   for(auto& row:t.rotate.cr)for(float v:row)printf("%.9g ",v);
   printf("%.9g %.9g %.9g\n",t.translate.x,t.translate.y,t.translate.z);
  }
 }
 //the contact solve follows yaw, slope and world translation
 for(unsigned turn=1;turn<=4;turn++){
  float angle=turn*.47f;
  NiMatrix33 yaw={cosf(angle),-sinf(angle),0,sinf(angle),cosf(angle),0,0,0,1};
  NiMatrix33 tilt={cosf(.3f),0,sinf(.3f),0,1,0,-sinf(.3f),0,cosf(.3f)};
  Multiply(&yaw,&frame.m_transformWorld.rotate,&tilt);frame.m_transformWorld.translate={-68000,5380,8400};
  r.ledger={};for(unsigned i=0;i<count;i++){
   bones[i].m_transformLocal=base[i];
   if(!bones[i].m_parent){
    Multiply(&frame.m_transformWorld.rotate,&bones[i].m_transformLocal.rotate,&base[i].rotate);
    auto p=Rotate(frame.m_transformWorld.rotate,base[i].translate);
    bones[i].m_transformLocal.translate={p.x-68000,p.y+5380,p.z+8400};
   }
  }
  for(auto& bone:bones)if(!bone.m_parent)UpdateSceneObject((UInt8*)&bone);
  ++s_frame;BeginRiderBonePass(r);assert(WheelchairRider::Apply(r,&frame,0,0,false));elbowCheck();
 }
 frame.m_transformWorld={};
 //armed riders retain the right arm from the animation
 r.ledger={};for(unsigned i=0;i<count;i++)bones[i].m_transformLocal=base[i];
 for(auto& bone:bones)if(!bone.m_parent)UpdateSceneObject((UInt8*)&bone);
 auto before=r.nodes.forearmR->m_transformLocal.rotate;
 ++s_frame;BeginRiderBonePass(r);WheelchairRider::Apply(r,&frame,40,.016f,true);
 assert(!memcmp(&before,&r.nodes.forearmR->m_transformLocal.rotate,sizeof(before)));
 float phase=WheelchairRider::s_phase;WheelchairRider::Apply(r,&frame,40,.016f,true);assert(phase==WheelchairRider::s_phase);
 WheelchairRider::Reset();assert(!WheelchairRider::s_phase&&!WheelchairRider::s_logged);
}
'''
inputs = str(len(nodes))+'\n'+'\n'.join(' '.join(map(str,row)) for row in rows)+'\n'
with tempfile.TemporaryDirectory(prefix='wheelchair-pose-') as tmp:
    cpp,exe=Path(tmp)/'pose.cpp',Path(tmp)/'pose'
    cpp.write_text(fixture)
    subprocess.run(['g++','-std=c++20','-O1','-g','-fsanitize=address,undefined','-no-pie','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    output=subprocess.run([str(exe)],input=inputs,text=True,capture_output=True)
    if output.returncode: raise RuntimeError(output.stderr)
    values=np.array([list(map(float,line.split())) for line in output.stdout.splitlines()]).reshape(241,len(nodes),12)

#the vanilla seated clip flexes each elbow in its upper arm's local xy plane
for side in 'LR':
    upper,fore,hand=[index[f'Bip01 {side} {part}'.encode()] for part in ('UpperArm','Forearm','Hand')]
    native=world[nodes[upper].name][0].T@(world[nodes[hand].name][1]-world[nodes[fore].name][1])
    assert native[1]<0 and abs(native[2])<.002, 'fixture does not match the vanilla elbow hinge'
    rotations=values[:,upper,:9].reshape(-1,3,3)
    lower=values[:,hand,9:]-values[:,fore,9:]
    local=np.einsum('fji,fj->fi',rotations,lower)
    local/=np.linalg.norm(local,axis=1)[:,None]
    assert local[:,1].max()<0, f'{side} elbow bends backward: {local[:,1].max()}'
    assert abs(local[:,2]).max()<.002, f'{side} elbow bends sideways: {abs(local[:,2]).max()}'
    assert (values[:,hand,9]-values[:,fore,9]).min()>0, f'{side} wrist falls behind the elbow'

#the skinned mesh uses the same bind offsets as the game
body=load_nif(root/'assets/work/wheelchair/rider_sources/vanilla_vaultsuit.nif')
verts=[];triangles=[]
hands=[load_nif(root/f'assets/work/wheelchair/rider_sources/vanilla_{side}hand.nif') for side in ('left','right')]
hand_ranges=[]
for shape in [shape for asset in [body,*hands] for shape in asset.get_global_iterator()]:
    if not isinstance(shape,NifFormat.NiTriShape) or shape.name not in (b'UpperBody',b'Arms',b'LeftHand:0',b'RightHand:0'): continue
    skin=shape.skin_instance;src=np.array([[v.x,v.y,v.z,1] for v in shape.data.vertices])
    dst=np.zeros((241,len(src),3))
    for bone,weights in zip(skin.bones,skin.data.bone_list):
        local=src@np.array(weights.get_transform().as_list())
        transforms=values[:,index[bone.name]]
        posed=np.einsum('fij,vj->fvi',transforms[:,:9].reshape(-1,3,3),local[:,:3])+transforms[:,None,9:]
        for weight in weights.vertex_weights: dst[:,weight.index]+=weight.weight*posed[:,weight.index]
    if b'Hand:' in shape.name: hand_ranges.append((shape.name,len(verts),len(verts)+len(src)))
    triangles.extend([[int(v)+len(verts) for v in t] for t in shape.data.get_triangles()])
    verts.extend(np.moveaxis(dst,1,0))
skin=np.moveaxis(np.array(verts),0,1)
chair=load_nif(root/'mod/meshes/drivables/wheelchair/wheelchair_onebody.nif')
chair_body=next(n for n in chair.get_global_iterator() if isinstance(n,NifFormat.NiTriShape) and n.name==b'WheelchairBody')
chair_vertices=np.array([[v.x,v.y,v.z] for v in chair_body.data.vertices])
pads=[b for b in connected_bounds(chair_body) if -16<b[0]<-15 and 5<b[1]<7 and 71<b[4]<72 and 75<b[5]<76]
assert len(pads)==2
pads.extend(b for b in connected_bounds(chair_body) if -25<b[0]<-24 and -22<b[1]<-21 and 74<b[4]<75 and 80<b[5]<81)
assert len(pads)==4
minimum=999
triangles_at_pose=skin[:,np.array(triangles)]
for bounds in pads:
    low=np.array(bounds[::2]);high=np.array(bounds[1::2])
    points=chair_vertices[((chair_vertices>=low-.001)&(chair_vertices<=high+.001)).all(1)]
    hull=ConvexHull(points)
    probe=points[hull.vertices].mean(0)+np.array([[0,0,.01],[0,.01,0],[.01,0,0]])
    assert intersects(probe,points,hull), 'armrest collision check missed an interior triangle'
    distance=np.linalg.norm(np.maximum(low-skin,np.maximum(skin-high,0)),axis=2)
    near=skin[distance<1]
    gap=surface_distance(near,points[hull.simplices]).min() if len(near) else distance.min()
    minimum=min(minimum,float(gap))
    candidates=triangles_at_pose[(triangles_at_pose.max(axis=2)>=low).all(axis=2)&(triangles_at_pose.min(axis=2)<=high).all(axis=2)]
    for triangle in candidates:
        assert not intersects(triangle,points,hull), f'skin triangle crosses armrest {bounds}: {triangle}'
plate_triangles=chair_vertices[np.array(list(chair_body.data.get_triangles()))]
centers=plate_triangles.mean(axis=1)
normals=np.cross(plate_triangles[:,1]-plate_triangles[:,0],plate_triangles[:,2]-plate_triangles[:,0])
areas=np.linalg.norm(normals,axis=1);normals/=areas[:,None]
for side in (-1,1):
    mask=(centers[:,0]>40)&(centers[:,0]<52)&(side*centers[:,1]>13)&(side*centers[:,1]<25)&(centers[:,2]<24)&(normals[:,2]>.8)
    face=np.flatnonzero(mask)[areas[mask].argmax()]
    normal=normals[face];height=normal@centers[face]
    shoe=skin[0][(skin[0,:,0]>40.54)&(skin[0,:,0]<51.62)&(side*skin[0,:,1]>13.18)&(side*skin[0,:,1]<24.63)&(skin[0,:,2]<40)]
    clearance=float(np.min(shoe@normal-height))
    assert 0<=clearance<.6, f'foot floats above or penetrates its plate: {clearance}'
#the palm must follow the metal handrim throughout the push, then release
for name,start,end in hand_ranges:
    side='L' if name.startswith(b'Left') else 'R'
    wheel=next(s for s in chair.get_global_iterator() if isinstance(s,NifFormat.NiTriShape)
               and s.name==f'WheelchairWheel{side}'.encode())
    vertices=np.array([[v.x,v.y,v.z] for v in wheel.data.vertices])
    rim=vertices[np.array(list(wheel.data.get_triangles()))]
    rim=rim[(abs(rim[:,:,1])>30.5).all(axis=1)]
    palm=skin[:,start+135]
    distance=surface_distance(palm,rim)
    assert distance[:131].max()<.6, f'{side} palm misses the handrim: {distance[:131].max()}'
    assert distance[185]>2, f'{side} hand does not release during recovery'
    assert palm[130,0]-palm[0,0]>7, f'{side} forward push is shorter than a palm'
print(f'wheelchair: 241 phases, natural elbow flexion, palm/rim contact, lifted recovery, repeated passes, footplate contact and armed arm ownership passed; skin/armrest clearance {minimum:.3f}')
if args.export:
    args.export.mkdir(parents=True,exist_ok=True)
    np.savez(args.export/'wheelchair-fit.npz',skin=skin,triangles=triangles,bones=values,names=[n.name.decode() for n in nodes])
assert minimum>.2, 'rider skin penetrates the padded armrest'
