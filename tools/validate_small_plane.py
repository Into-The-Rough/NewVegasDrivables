"""Validate plane hull, moving parts, additive records and audio without the game."""
import configparser,json,math,struct,time,wave
from pathlib import Path
if not hasattr(time,'clock'):time.clock=time.perf_counter
import numpy as np
from pyffi.formats.nif import NifFormat as N
from bsa_archive import BSAReader
from encode_ogg_sounds import shipped_master
from build_vertibird_onebody import load,find
from make_esp import manifest_records,value_bytes,build_esp
from validate_profiles import PROFILE_KEYS
ROOT=Path(__file__).resolve().parents[1]
def main():
 ini=configparser.ConfigParser(interpolation=None);ini.optionxform=str;ini.read(ROOT/'config/NewVegasDrivables.ini');c=ini['Vehicle36']
 assert PROFILE_KEYS<=set(c)
 assert c['sForm']=='New Vegas Drivables.esm|000C1B' and c['sHulkID']=='000C1C'
 assert all(c.getint(k)==1 for k in ['bFixedWing','bOneBody','bHavokDrive','bFuel','bHasRadio','bParachuteSupply'])
 assert all(c.getint(k)==0 for k in ['bBoat','bNodeWheels','bBoost','bTyrePop','bAnimatedDoors','bDriveByWeapons'])
 assert c.getint('iNumCompanions')==1 and c['sDriverIdleID']=='24BA6D' and c['sPassengerIdleID']=='000E0E'
 manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text());records={int(r['form_id'],16):r for r in manifest_records(manifest)}
 assert 0xEDDC1 not in records, 'vanilla plane must remain untouched'
 assert (ROOT/'dist/New Vegas Drivables.esm').read_bytes()==build_esp(manifest)
 archives=[BSAReader(Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')/f) for f in ['Fallout - Textures.bsa','Fallout - Textures2.bsa']]
 live=None
 for fid in [0x01000C1B,0x01000C1C]:
  record=records[fid];assert record['signature']=='CONT';sub={s['type']:value_bytes(s) for s in record['subrecords']}
  path=ROOT/'mod/meshes'/sub['MODL'].decode().rstrip('\0').replace('\\','/');d=load(path);root=d.roots[0];nodes=list(root.tree());bounds=np.array(struct.unpack('<6h',sub['OBND'])).reshape(2,3)
  body=root.collision_object.body;assert len([n for n in nodes if isinstance(n,N.bhkRigidBody)])==1
  assert body.mass==c.getfloat('fMass') and int(body.motion_system)==3 and int(body.quality_type)==5
  assert int(body.havok_col_filter.layer)==int(body.havok_col_filter_copy.layer)==35
  assert body.shape.num_sub_shapes==9 and body.linear_damping==0
  for part in body.shape.sub_shapes:
   assert isinstance(part,N.bhkConvexVerticesShape) and part.num_vertices<=64
   v=np.array([v.as_list()[:3] for v in part.vertices]);p=np.array([n.as_list() for n in part.normals])
   assert np.isfinite(v).all() and np.all(p[:,:3]@v.T+p[:,3,None]<.001)
  for i in range(1,4):assert getattr(body.inertia,f'm_{i}{i}')>0
  def solid(point):
   point=np.array(point)/7
   return any(np.all(np.array([n.as_list() for n in part.normals])[:,:3]@point+
                     np.array([n.as_list() for n in part.normals])[:,3]<.001) for part in body.shape.sub_shapes)
  for side in [-1,1]:
   assert not solid([80,side*400,60]),'empty space beneath the outer wing cannot stop the plane'
   assert solid([80,side*400,115]),'the wing itself must still collide'
   assert not solid([155,side*110,75]),'the nacelle nose cannot have a low box corner'
   assert solid([120,side*110,115]),'the engine pod must still collide'
  assert solid([80,0,140]),'the cabin must still collide'
  for name in ['Bip01','Base','RotControl','PlanePropL','PlanePropR','PlaneGear0','PlaneGear1','PlaneGear2','PlaneWheel0','PlaneWheel1','PlaneWheel2','PlaneAileronL','PlaneAileronR','PlaneFlapL','PlaneFlapR','PlaneElevator','PlaneRudder']:
   assert find(root,name),name
  shaders=set();triangles=0
  for n in nodes:
   if isinstance(n,N.NiAVObject):
    assert (not n.controller or isinstance(n,N.NiParticleSystem)) and np.linalg.det(n.rotation.as_list())>.99
   if isinstance(n,N.NiTriBasedGeom):
    transform=n.get_transform(root);points=np.array([(v*transform).as_list() for v in n.data.vertices]);assert np.isfinite(points).all()
    if not n.name.startswith(b'HeadlightCone'):
     assert (points>=bounds[0]-.1).all() and (points<=bounds[1]+.1).all(),(n.name,points.min(0),points.max(0))
    normals=np.array([v.as_list() for v in n.data.normals]);assert np.isfinite(normals).all() and np.allclose(np.linalg.norm(normals,axis=1),1,atol=.015)
    faces=list(n.data.get_triangles());assert all(0<=i<len(points) for t in faces for i in t);triangles+=len(faces)
    for shader in n.properties:
     if isinstance(shader,(N.BSShaderPPLightingProperty,N.BSShaderNoLightingProperty)):
      assert id(shader) not in shaders,('shared shader',n.name);shaders.add(id(shader))
   paths=[]
   if isinstance(n,N.BSShaderTextureSet):paths=list(n.textures)
   if isinstance(n,N.BSShaderNoLightingProperty):paths=[n.file_name]
   for raw in paths:
    path=raw.decode().replace('\\','/').lower()
    if path:assert (ROOT/'mod'/path).is_file() or any(a.extract(path) is not None for a in archives),path
  print(sub['FULL'].decode().rstrip('\0'),triangles,'triangles; collision, transforms, bounds and textures passed')
  if fid==0x01000C1B:live=root
 for side in 'LR':
  assert find(live,'PlaneBlur'+side).flags&1 and not find(live,'PlaneBlade'+side).flags&1
  prop=find(live,'PlanePropMount'+side);axis=np.array([0,0,1])@np.array(prop.rotation.as_list());assert np.allclose(axis,[1,0,0])
  blur=find(live,'PlaneBlur'+side);assert any(isinstance(p,N.NiAlphaProperty) for p in blur.properties)
 for side,y in [('L',15),('R',-15)]:
  anchor=find(live,'Headlight'+side);fixture=find(live,'PlaneLandingLamp'+side)
  assert anchor in find(live,'Body').children and fixture in find(live,'Body').children
  assert np.allclose(anchor.translation.as_list(),[362.67,y,130])
  assert not anchor.flags&1 and not fixture.flags&1
  for kind in ['HeadlightCone','HeadlampGlow','HeadlampDead']:
   effect=find(live,kind+side)
   assert effect in anchor.children and effect.flags&1 and effect.controller is None
   assert effect.collision_object is None
   if kind=='HeadlightCone':
    points=np.array([(v*effect.get_transform(anchor)).as_list() for v in effect.data.vertices])
    assert points[:,0].max()>400 and points[:,0].min()>=0,'beam must shine forward from the nose'
 from add_vehicle_headlights import tri_list,face_x
 shell=tri_list(find(live,'PlaneMesh_body'),live)
 for side in 'LR':
  lens=find(live,'HeadlampDead'+side)
  for vertex in lens.data.vertices:
   x,y,z=(vertex*lens.get_transform(live)).as_list();surface=face_x(shell,y,z)
   assert surface is None or x>surface,'landing lamp lens buried in nose'
 print('landing lamps: visible lenses, private materials, hidden effects and forward beams passed')
 hull=find(live,'PlaneMesh_body');vertices=np.array([v.as_list() for v in hull.data.vertices]);faces=vertices[np.array(hull.data.get_triangles())]
 panes=[n for n in live.tree() if isinstance(n,N.NiTriBasedGeom) and n.name.startswith(b'PlaneGlass')]
 faces=np.concatenate([faces]+[np.array([(v*n.get_transform(live)).as_list() for v in n.data.vertices])[np.array(n.data.get_triangles())] for n in panes])
 def section(x,y):
  a=faces[:,1,:2]-faces[:,0,:2];b=faces[:,2,:2]-faces[:,0,:2];c=np.array([x,y])-faces[:,0,:2]
  det=a[:,0]*b[:,1]-a[:,1]*b[:,0];valid=abs(det)>1e-6;den=np.where(valid,det,1)
  u=(c[:,0]*b[:,1]-c[:,1]*b[:,0])/den;v=(a[:,0]*c[:,1]-a[:,1]*c[:,0])/den
  inside=valid&(u>=-1e-5)&(v>=-1e-5)&(u+v<=1.00001)
  z=faces[:,0,2]+u*(faces[:,1,2]-faces[:,0,2])+v*(faces[:,2,2]-faces[:,0,2])
  assert inside.any(),('no cabin shell',x,y)
  return z[inside].min(),z[inside].max()
 for name in ['PlaneFloor','PlanePilotSeat','PlanePilotBack','PlanePassengerSeat','PlanePassengerBack','PlanePanel','PlaneControlColumn','PlaneYoke']:
  n=find(live,name);transform=n.get_transform(live)
  for v in n.data.vertices:
   x,y,z=(v*transform).as_list();low,high=section(x,y)
   assert low-.1<=z<=high+.1,('cabin escapes fuselage',name,x,y,z,low,high)
 camera=find(live,'PlaneCamera').translation;low,high=section(camera.x,camera.y);assert low<camera.z<high
 assert c.getfloat('fExitSideOffset')>=570,'exit must clear the wings'
 print('cabin and camera contained by donor shell; exit clears wing span')
 seat=find(live,'PlaneSeat').translation
 assert np.allclose([seat.x,seat.y,seat.z],[c.getfloat(k) for k in ['fDriverSeatFwd','fDriverSeatSide','fDriverSeatZ']],atol=.001)
 from build_small_plane_driver_kf import OUTPUT,SKELETON
 from validate_motorcycle_rider_kf import animation_pose
 pose=animation_pose(load(SKELETON),load(OUTPUT).roots[0])
 cushion=find(live,'PlanePilotSeat');support=max((v*cushion.get_transform(live)).z for v in cushion.data.vertices)
 assert 4<c.getfloat('fDriverSeatZ')+pose(b'Bip01 Pelvis')[1][2]-support<10
 r=records[0x01000C1D];sub={s['type']:value_bytes(s) for s in r['subrecords']};assert struct.unpack('<I',sub['NAME'])[0]==0x01000C1B
 assert int(r['flags'],16)==0x400 and not {'XOWN','SCRI'}&set(sub)
 assert struct.unpack('<II',sub['XESP'])==(0x01000C44,0)
 pose=struct.unpack('<6f',sub['DATA']);assert np.allclose(pose,[37560.61328125,-119335.1171875,6055.07177734375,0,0,0.2617993652820587+math.pi/2])
 audio=configparser.ConfigParser(interpolation=None);audio.optionxform=str;audio.read(ROOT/'config/NewVegasDrivablesAudio.ini');profile=audio['AudioProfile.smallplane'];assert profile['sVehicleProfile']=='Vehicle36'
 import hashlib
 for report in ['build_report.json','arcade_build_report.json']:
  for output in json.loads((ROOT/'mod/sound/fx/drivables/smallplane'/report).read_text())['outputs']:
   #a sample that ships as its ogg twin keeps its wav in the sound backup
   path=shipped_master('sound/fx/drivables/smallplane/'+output['file'])
   assert hashlib.sha256(path.read_bytes()).hexdigest()==output['sha256']
   with wave.open(str(path),'rb') as w:
    assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,22050)
    samples=np.frombuffer(w.readframes(w.getnframes()),dtype='<i2').astype(float)/32767
   assert len(samples)>0 and np.max(np.abs(samples))<.95
   if '_lp' in path.name:assert abs(samples[0]-samples[-1])<.015
 #the gear proxy carries the collision the retractable hull cannot
 assert c.get('sGearCollisionID')=='000C3D'
 import hashlib
 from build_gear_collision import gear_geometry,AIRCRAFT
 gearReport=json.loads((ROOT/'mod/meshes/drivables/smallplane/gear_collision_report.json').read_text())
 proxy=ROOT/'mod/meshes/drivables/smallplane/smallplane_gear_collision.nif'
 assert hashlib.sha256(proxy.read_bytes()).hexdigest()==gearReport['sha256']
 shell=N.Data()
 with proxy.open('rb') as stream: shell.read(stream)
 shellBodies=[b for r in shell.roots for b in r.tree() if type(b).__name__.startswith('bhkRigidBody')]
 assert len(shellBodies)==1
 shellBody=shellBodies[0]
 #static layer and zero mass, so it never enters the flight model's own physics
 assert shellBody.havok_col_filter.layer==1 and shellBody.mass==0 and shellBody.motion_system==4
 assert not (shellBody.havok_col_filter.flags_and_part_number&0x40)
 assert not [b for r in shell.roots for b in r.tree() if type(b).__name__ in ('NiTriShape','NiTriStrips')]
 shellFaces=[np.array([[q.x,q.y,q.z,q.w*7] for q in ch.normals]) for ch in shellBody.shape.sub_shapes]
 assert len(shellFaces)==gearReport['sub_shapes']
 gearParts=gear_geometry('small')
 assert sorted(gearParts)==sorted(AIRCRAFT['small']['parts'])
 record=records[0x01000C3D]
 assert record['signature']=='MSTT' and record['editor_id']=='DrvSmallPlaneGearCollision'
 gearSub={x['type']:value_bytes(x) for x in record['subrecords']}
 assert gearSub['MODL'].decode().rstrip('\0')=='drivables\\smallplane\\smallplane_gear_collision.nif'
 assert list(struct.unpack('<6h',gearSub['OBND']))==gearReport['bounds']
 #walking through the gear is the fault this closes, so every part has to be solid
 for name,points in gearParts.items():
  hit=sum(1 for q in points if any(np.all(f[:,:3]@q+f[:,3]<=4.0) for f in shellFaces))
  assert hit>=len(points)*.9,(name,hit,len(points))
 for name in ['wind_rush_lp.wav','airframe_rattle_lp.wav','impact/belly_scrape_lp.wav']:
  assert shipped_master('sound/fx/drivables/vertibird/'+name)
 print('fleet profile, seats, propeller axis, audio and Searchlight placement passed')
 from validate_small_plane_effects import validate
 validate()
if __name__=='__main__':main()
