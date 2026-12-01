"""Exercise production rider lookup caches with a competing animation graph."""
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/RiderAnim.cpp').read_text()
header = (ROOT/'drivables/RiderAnim.h').read_text()

def extract(start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]

types = header[header.index('\tstruct BicycleRiderNodes'):header.index('\tconstexpr UInt32 kRiderUpperNodes')]
production = extract('\tstatic bool BicycleRiderNodesReady(', '\tstatic RiderIK::Vec3 ToIK(')
production += extract('\tstatic bool BicycleLegNodesReady(', '\tstatic void RefreshBicycleRiderNodes(')
stub = r'''
#include <cassert>
#include <string>
#include <cstdint>
#include <unordered_map>
using UInt32 = std::uint32_t;
#include "drivables/SeatNodeEpoch.h"
UInt32 Drivables::SeatNodeEpoch::g_current = 1;
using namespace Drivables;
struct NiFixedString {std::string name;static NiFixedString Intern(const char* name){return {name};}};
struct NiAVObject {int owner;};
struct NiNode {
 std::unordered_map<std::string,NiAVObject> bones;
 unsigned queries=0;
 NiAVObject* GetObjectByName(NiFixedString* key){++queries;auto it=bones.find(key->name);return it==bones.end()?nullptr:&it->second;}
};
NiAVObject foreign{99};
void Log(const char*,...){}
//the engine walk resolved through the actor root it was given, a null root answers with another context's node
static void FindNodes(NiNode* root,const char* const* names,const char**,UInt32 count,NiAVObject** out){
 for(UInt32 i=0;i<count;++i){NiFixedString key=NiFixedString::Intern(names[i]);out[i]=root?root->GetObjectByName(&key):&foreign;}
}
'''+types+r'''
struct BicycleRider {
 BicycleRiderNodes nodes={};BicycleLegNodes legNodes={};
 NiNode *nodesRoot=nullptr,*legSceneRoot=nullptr;
 bool nodesResolved=false,legNodesResolved=false;
 UInt32 nodesEpoch=0,legEpoch=0;
};
'''
main = r'''
int main(){
 NiNode roots[3];
 const char* names[]={"Spine","Spine1","Spine2","L Clavicle","R Clavicle",
 "L UpperArm","R UpperArm","L Forearm","R Forearm","L Hand","R Hand",
 "Pelvis","L Thigh","R Thigh","L Calf","R Calf","L Foot","R Foot","L Toe0","R Toe0"};
 for(int i=0;i<2;i++)for(auto name:names)roots[i].bones[std::string("Bip01 ")+name]={i};
 BicycleRider r;
 for(int pass=0;pass<12;++pass){auto& root=roots[pass%2];
  assert(ResolveBicycleRiderNodes(r,&root));assert(ResolveBicycleLegNodes(r,&root));
  assert(r.nodes.spine->owner==pass%2&&r.nodes.handL->owner==pass%2&&r.nodes.handR->owner==pass%2);
  assert(r.legNodes.pelvis->owner==pass%2&&r.legNodes.footL->owner==pass%2&&r.legNodes.footR->owner==pass%2);
  unsigned queries=root.queries;
  for(int cached=0;cached<100;++cached){assert(ResolveBicycleRiderNodes(r,&root));assert(ResolveBicycleLegNodes(r,&root));}
  assert(root.queries==queries);
 }
 assert(!ResolveBicycleRiderNodes(r,&roots[2]));assert(!ResolveBicycleLegNodes(r,&roots[2]));
 assert(!r.nodes.spine&&!r.legNodes.footL);
}
'''
work = ROOT/'build/motorcycle_root_fix'
work.mkdir(parents=True, exist_ok=True)
cpp, exe = work/'lookup.cpp', work/'lookup'
cpp.write_text(stub+production+main)
subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
subprocess.run([str(exe)], check=True)
cpp.write_text(stub+production.replace('FindNodes(root, s_names', 'FindNodes(nullptr, s_names')+main)
subprocess.run(['g++', '-std=c++17', '-O2', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
assert subprocess.run([str(exe)], capture_output=True).returncode != 0
print('rider nodes: actor-scoped lookup, cached frames, replaced/incomplete skeletons PASS; foreign animation-context regression rejected')
