"""Validate the fighter's profile, records, articulated collision and donor audio."""
import configparser,json,struct,wave
from pathlib import Path
import numpy as np
from build_vertibird_onebody import load,find
from pyffi.formats.nif import NifFormat as N
from make_esp import manifest_records,value_bytes,build_esp
from bsa_archive import BSAReader
from encode_ogg_sounds import shipped_master

ROOT=Path(__file__).resolve().parents[1]


def validate_records(manifest,config):
    records={r.get('editor_id'):r for r in manifest_records(manifest)}
    c=config['Vehicle51']
    assert c['sForm']=='New Vegas Drivables.esm|000DA0'
    assert c['sHulkID']=='000DA1' and c['sGearCollisionID']=='000DA2'
    assert c['sWeaponID']=='000DA4' and c.getint('iWeaponTier')==0
    assert c.getint('bNukeBay')==1 and c.getint('iNukeCapacity')==12 and c.getfloat('fNukeMinHeight')==36
    rack=records['DrvVertibirdNukeRack'];round=records['DrvVertibirdNukeRackProjectile']
    assert int(rack['form_id'],16)==0x01000BB4 and int(round['form_id'],16)==0x01000BB5
    assert rack['signature']=='WEAP' and round['signature']=='PROJ'
    field=lambda r,key:value_bytes(next(s for s in r['subrecords'] if s['type']==key))
    assert struct.unpack_from('<I',field(rack,'DNAM'),36)[0]==int(round['form_id'],16)
    assert struct.unpack_from('<f',field(round,'DATA'),4)[0]==1
    assert struct.unpack_from('<I',field(round,'DATA'),36)[0]==0x00014C06,'native mini-nuke explosion must remain fitted'
    assert c.getfloat('fGunInterval')==.02 and c['sAudioProfile']=='fighter_jet'
    assert c.getint('bFixedWing')==c.getint('bOneBody')==c.getint('bHavokDrive')==1
    assert c.getint('iNumCompanions')==0 and c.getfloat('fHullHealth')==2400
    assert c.getint('bFuel')==1 and c.getfloat('fFuelCap')==150 and c.getfloat('fFuelBase')==1.5
    assert not c.getint('bFuelCells',fallback=0) and not c.getint('bReactorCoolant',fallback=0)
    names=['DrvFighterJet','DrvFighterJetHulk','DrvFighterJetGearCollision','DrvNellisFighterJetREF',
        'DrvFighterJet30mmCannon','DrvFighterJet30mmProjectile']
    for fid,name in enumerate(names,0x01000DA0):assert int(records[name]['form_id'],16)==fid
    ref=records['DrvNellisFighterJetREF'];assert int(ref['flags'],16)&0x400 and not int(ref['flags'],16)&0x800
    assert struct.unpack('<I',value_bytes(next(s for s in ref['subrecords'] if s['type']=='NAME')))[0]==0x01000DA0
    weapon=records[names[4]];dnam=value_bytes(next(s for s in weapon['subrecords'] if s['type']=='DNAM'))
    assert struct.unpack_from('<I',dnam,36)[0]==0x01000DA5 and dnam[42]==1
    assert struct.unpack_from('<h',value_bytes(next(s for s in weapon['subrecords'] if s['type']=='DATA')),12)[0]==30
    assert any(s['type']=='NNAM' and value_bytes(s)==b'ProjectileNode\0' for s in weapon['subrecords'])
    assert not any(int(r['form_id'],16)==0xF2043 for r in records.values()),'vanilla exhibit base was overwritten'


def sight(eye, direction, triangles):
    e1=triangles[:,1]-triangles[:,0];e2=triangles[:,2]-triangles[:,0]
    h=np.cross(direction,e2);det=(e1*h).sum(1);valid=abs(det)>1e-7
    inv=np.divide(1,det,out=np.zeros_like(det),where=valid)
    delta=np.array(eye)-triangles[:,0];u=inv*(delta*h).sum(1)
    q=np.cross(delta,e1);v=inv*(q*direction).sum(1);distance=inv*(q*e2).sum(1)
    #single-sided shapes only rasterise faces turned towards the eye
    front=np.cross(e1,e2)@np.array(direction,dtype=float)<0
    return valid&(u>=0)&(v>=0)&(u+v<=1)&(distance>.1)&front


def validate_cockpit(root, eye):
    drawn=[]
    for node in root.tree():
        if not isinstance(node,N.NiTriBasedGeom) or node.flags&1 or node.name==b'PlaneMesh_glass':continue
        matrix=node.get_transform(root)
        points=np.array([(p*matrix).as_list() for p in node.data.vertices])
        triangles=points[np.array(list(node.data.get_triangles()))];drawn.append(triangles)
        for direction in [(1,0,0),(1,.3,.1),(1,-.3,.1),(1,0,.3)]:
            assert not sight(eye,direction,triangles).any(),('opaque mesh blocks cockpit sightline',node.name,direction)
    drawn=np.concatenate(drawn)
    for pitch in range(-36,-90,-6):
        for yaw in range(-120,121,12):
            p,y=np.radians(pitch),np.radians(yaw)
            direction=(np.cos(p)*np.cos(y),np.cos(p)*np.sin(y),np.sin(p))
            assert sight(eye,direction,drawn).any(),('cockpit sees through culled faces',pitch,yaw)
    glass=find(root,'PlaneMesh_glass')
    assert any(isinstance(p,N.NiAlphaProperty) for p in glass.properties),'canopy must blend'


def main():
    config=configparser.ConfigParser(interpolation=None);config.read(ROOT/'config/NewVegasDrivables.ini')
    manifest=json.loads((ROOT/'tools/esp_manifest.json').read_text());validate_records(manifest,config)
    assert build_esp(manifest)==(ROOT/'dist/New Vegas Drivables.esm').read_bytes()
    paths=ROOT/'mod/meshes/drivables/fighter_jet';report=json.loads((paths/'build_report.json').read_text())
    archives=[BSAReader(Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data')/p) for p in ('Fallout - Textures.bsa','Fallout - Textures2.bsa')]
    for filename in ['fighter_jet_onebody.nif','fighter_jet_wreck.nif']:
        data=load(paths/filename);root=data.roots[0];blocks=list(root.tree());body=root.collision_object.body
        assert body.mass==5200 and int(body.motion_system)==3 and int(body.quality_type)==5
        assert body.shape.num_sub_shapes==6 and int(body.havok_col_filter.layer)==35
        for part in body.shape.sub_shapes:
            assert isinstance(part,N.bhkConvexVerticesShape) and part.num_vertices<=64
            points=np.array([v.as_list()[:3] for v in part.vertices]);planes=np.array([n.as_list() for n in part.normals])
            assert np.isfinite(points).all() and np.max(planes[:,:3]@points.T+planes[:,3,None])<.001
        for name in ['Bip01','Base','RotControl','PlaneGear0','PlaneGear1','PlaneGear2',
                     'PlaneAileronL','PlaneAileronR','PlaneFlapL','PlaneFlapR','PlaneRudder','PlaneElevator',
                     'PlaneSeat','PlaneCamera','ProjectileNode','PlaneDialSpeed']:
            assert find(root,name),name
        seen=set()
        for node in blocks:
            if isinstance(node,N.NiTriBasedGeom):
                matrix=node.get_transform(root);v=np.array([(p*matrix).as_list() for p in node.data.vertices])
                assert np.isfinite(v).all()
                normals=np.array([p.as_list() for p in node.data.normals]);assert np.isfinite(normals).all()
                assert np.allclose(np.linalg.norm(normals,axis=1),1,atol=.02)
                for prop in node.properties:
                    if isinstance(prop,(N.BSShaderPPLightingProperty,N.BSShaderNoLightingProperty)):
                        assert id(prop) not in seen,('shared render pass',node.name);seen.add(id(prop))
            if isinstance(node,N.BSShaderTextureSet):
                for raw in node.textures:
                    if not raw:continue
                    path=raw.decode().lower()
                    assert (ROOT/'mod'/path.replace('\\','/')).exists() or any(path in a.files for a in archives),path
        seat=find(root,'PlaneSeat').translation.as_list();camera=find(root,'PlaneCamera').translation.as_list()
        assert np.allclose(seat,report['pilot']) and np.allclose(camera,report['camera'])
        c=config['Vehicle51']
        assert np.allclose(seat,[c.getfloat(k) for k in ('fDriverSeatFwd','fDriverSeatSide','fDriverSeatZ')])
        assert np.allclose(camera,[c.getfloat('fSeat1stFwd'),0,c.getfloat('fSeat1stZ')])
        validate_cockpit(root,camera)
        for i,wheel in enumerate(report['wheel_centres']):
            mesh=find(root,'PlaneMesh_wheel'+str(i));v=np.array([(p*mesh.get_transform(root)).as_list() for p in mesh.data.vertices])
            assert abs(v[:,2].min())<.1,'parked wheel must meet the ground'
            assert np.max(abs((v.max(0)+v.min(0))/2-wheel))<1
        if filename.endswith('onebody.nif'):assert find(root,'PlaneSmoke0')
    gear=load(paths/'fighter_jet_gear_collision.nif').roots[0].collision_object.body
    assert gear.mass==0 and gear.shape.num_sub_shapes==6
    assert (ROOT/'mod/menus/prefabs/Drivables/DrivablesFixedWingGunSight.xml').exists()
    assert 'DrivablesFixedWingGunSight.xml' in (ROOT/'mod/uio/public/DrivablesFixedWingGunSight.txt').read_text()
    audio='sound/fx/drivables/fighter_jet/'
    for name in ['idle_lp','cruise_lp','power_lp','start','shutdown','cannon_lp']:
        #a sample that ships as its ogg twin keeps its wav in the sound backup
        with wave.open(str(shipped_master(audio+name+'.wav')),'rb') as f:
            assert (f.getnchannels(),f.getsampwidth(),f.getframerate())==(1,2,44100)
            samples=np.frombuffer(f.readframes(f.getnframes()),dtype='<i2')
            assert np.max(abs(samples.astype(float)))<32760
            if name=='cannon_lp':
                floats=samples.astype(float)/32768
                lag=f.getframerate()//50
                assert abs(np.corrcoef(floats[:-lag],floats[lag:])[0,1])<.75,'cannon regressed to an identical repeated shot tone'
                assert abs(floats[0]-floats[-1])<.08,'cannon loop seam clicks'
    provenance=json.loads((ROOT/'mod'/audio/'build_report.json').read_text())['cannon']
    assert provenance['source']=='https://www.dvidshub.net/video/858493/422nd-tes-10-strafe'
    print('PASS fighter jet: profile, live placement, weapon links, wheels, convex collision, cockpit sightlines, gunsight, private shaders, textures and six mono audio files')

if __name__=='__main__':main()
