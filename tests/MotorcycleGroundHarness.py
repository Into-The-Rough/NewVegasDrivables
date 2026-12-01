"""Replay the reported overhead hit through production suspension sampling."""
from pathlib import Path
import re
import subprocess
import tempfile
import ContactSamplingHarness as fixture

root = Path(__file__).resolve().parents[1]
prefix = fixture.prefix[:fixture.prefix.index('namespace Drivables::SceneQueries {')]
boundary = r'''
namespace Drivables {
struct Hit {float z;bool foreign=false;};
std::vector<Hit> hits;
unsigned calls=0,rejected=0;
}
namespace Drivables::SceneQueries {
bool ProbeGroundSelected(const Context&,const GroundRequest& request,const GroundOutputs& out){
 ++calls;GroundHitSelection::Result selected;
 for(unsigned i=0;i<hits.size();++i){
  auto rejection=request.policy && (request.policy->visualWheelSupport || request.policy->axleSupport)
   ? GroundHitSelection::ClassifyVisualWheelSupport(hits[i].z,request.policy->axleZ,request.policy->visualWheelSupport && hits[i].foreign)
   : GroundHitSelection::kAccept;
  GroundHitSelection::Consider(selected,i,(request.position.z+120-hits[i].z)/470,rejection);
 }
 rejected+=selected.aboveAxle+selected.foreignVehicle;
 if(selected.index<0)return false;
 *out.height=hits[selected.index].z;if(out.material)*out.material=0;
 if(out.baseForm)*out.baseForm=nullptr;return true;
}
void ResolveGroundTraceMaterial(GroundContactTrace&){}
}
namespace Drivables {
'''
cases=r'''
void Cases(){
 s_cfg.motorcycle=s_cfg.bicycle=s_cfg.dynamicsTrace=1;
 s_cfg.dynamicsFrontDistance=71;s_cfg.dynamicsRearDistance=50;
 s_cfg.probeRearX=-50;s_cfg.probeRear2X=-60;
 s_cfg.wheelRadF=s_cfg.wheelRadR=23.6f;s_cfg.hkPatchFraction=.3f;
 s_cfg.hkPatchSamples=3;s_cfg.restLenF=s_cfg.restLenR=40;
 s_fAnchorF=s_fAnchorR=63.6f;for(auto& z:s_fGndZ)z=4347;
 TESObjectREFR vehicle;vehicle.position.z=4347;
 for(float heading:{0.f,1.f,3.f}){
  s_fAlpha=heading;hits={{4518.2f},{4347}};calls=rejected=0;SuspensionContactFrame f;
  SampleSuspensionContacts(&vehicle,nullptr,37,f);
  assert(calls==12 && rejected==12);
  for(unsigned w=0;w<4;++w)assert(f.hit[w] && f.ground[w]==4347);
 }
 hits={{4518.2f}};SuspensionContactFrame missing;SampleSuspensionContacts(&vehicle,nullptr,37,missing);
 for(unsigned w=0;w<4;++w)assert(!missing.hit[w] && !s_fPhHit[w]);
 hits={{4360,true},{4347}};SuspensionContactFrame neighbour;SampleSuspensionContacts(&vehicle,nullptr,37,neighbour);
 for(float z:neighbour.ground)assert(z==4347);
 hits={{4360},{4347}};SuspensionContactFrame kerb;SampleSuspensionContacts(&vehicle,nullptr,37,kerb);
 for(float z:kerb.ground)assert(z==4360);
 hits={{4518.2f},{4347}};s_cfg.motorcycle=false;SuspensionContactFrame ordinary;
 SampleSuspensionContacts(&vehicle,nullptr,37,ordinary);
 for(float z:ordinary.ground)assert(z==4518.2f);
 s_cfg.tracked=1;s_cfg.bicycle=0;s_cfg.dynamicsHalfTrack=97;
 NiNode root;vehicle.root=&root;root.m_transformWorld.translate={100,200,4347};root.m_transformWorld.scale=1;
 hits={{4550,true},{4347}};SuspensionContactFrame tank;
 for(float pitch:{0.f,.5f})for(float roll:{0.f,.3f}) {
  root.m_transformWorld.rotate.pitch=pitch;root.m_transformWorld.rotate.roll=roll;
  s_planePitchPrev=.8f;s_planeRollPrev=-.8f;
  SampleSuspensionContacts(&vehicle,nullptr,37,tank);
  //the footprint lies along the running face, its lowest sampled end stands on the floor
  float offsets[TyrePatch::kMaxSamples];TyrePatch::Offsets(TyrePatch::HalfLength(23.6f,.3f),3,offsets);
  for(unsigned w=0;w<4;++w){
   float ground=-1e9f;
   for(unsigned s=0;s<s_wheelProbeCount[w];++s){
    if(!s_wheelProbeHit[w][s])continue;
    assert(s_wheelProbeZ[w][s]==4347);
    ground=std::fmax(ground,4347-NiVector3(root.m_transformWorld.rotate.MultiplyVector(_mm_set_ps(0,0,0,offsets[s]))).z);
   }
   assert(!tank.hit[w] || tank.ground[w]==ground);
  }
 }
 root.m_transformWorld.rotate.pitch=root.m_transformWorld.rotate.roll=0;
 hits={{4360,true},{4347}};SampleSuspensionContacts(&vehicle,nullptr,37,tank);
 for(float z:tank.ground)assert(z==4360);
 s_cfg.tandemRear=1;hits={{4550,true},{4347}};
 SampleSuspensionContacts(&vehicle,nullptr,37,tank);
 for(float z:tank.ground)assert(z==4347);

}
'''
with tempfile.TemporaryDirectory(prefix='motorcycle-ground-') as directory:
 path=Path(directory);cpp=path/'harness.cpp'
 unit = '#include <vector>\n' + prefix + boundary + fixture.current + cases + '}\nint main(){Drivables::Cases();}\n'
 cpp.write_text(unit)
 for flags in (['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']):
  subprocess.run(['g++','-std=c++17','-I'+str(root),*flags,str(cpp),'-o',str(path/'harness')],check=True)
  subprocess.run([str(path/'harness')],check=True)
 mutant=re.sub(r'\(c\.motorcycle[^?;]*\) \? &wheelPolicy : nullptr','nullptr',unit,count=1)
 assert mutant != unit
 cpp.write_text(mutant)
 subprocess.run(['g++','-std=c++17','-I'+str(root),'-O2',str(cpp),'-o',str(path/'mutant')],check=True)
 assert subprocess.run([str(path/'mutant')],stdout=subprocess.PIPE,stderr=subprocess.PIPE).returncode != 0
print('motorcycle suspension: reported overhead surface rejected, lower runway selected, misses/kerbs/foreign vehicles and other profiles passed')
