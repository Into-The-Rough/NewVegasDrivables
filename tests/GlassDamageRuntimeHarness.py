"""Replay the complete glass owner and lifecycle against its frozen implementation."""
from pathlib import Path
import argparse
import subprocess
import sys
import tempfile

ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools'))
from core_inventory import inventory
BASELINE='886bd48f'

def function(source,name):
    f=next(f for f in inventory(source)['functions'] if f['short']==name)
    return '\n'.join(source.splitlines()[f['start']-1:f['end']])+'\n'

parser=argparse.ArgumentParser()
parser.add_argument('--native',action='store_true')
args=parser.parse_args()
baseline=subprocess.check_output(['git','show',BASELINE+':Drivables.cpp'],cwd=ROOT,text=True)
combat=subprocess.check_output(['git','show',BASELINE+':drivables/VehicleCombat.cpp'],cwd=ROOT,text=True)
fixture=r'''
#include <cstdio>
#include <cstdarg>
#include <cstdint>
#include <map>
#include <vector>
#include <string>
#include <cmath>
#include <cfloat>
#include <limits>
#include <cassert>
#ifdef _MSC_VER
using UInt32=unsigned long;
#else
using UInt32=unsigned;
#define __cdecl
#endif
using UInt8=unsigned char;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiBound {NiVector3 center;float radius=20;};
struct NiAVObject {
 std::string name;UInt32 m_flags=0;bool geometry=true;NiBound bound;NiBound* m_kWorldBound=&bound;
 std::map<std::string,NiAVObject*> children;
 NiAVObject* GetNiGeometry(){return geometry?this:nullptr;}
 const char* GetName(){return name.c_str();}
 void SetHidden(bool hidden){m_flags=(m_flags&~1)|(UInt8)hidden;}
};
constexpr unsigned kFormType_TESObjectREFR=1;
struct TESForm {UInt32 refID=0;unsigned typeID=kFormType_TESObjectREFR;};
struct TESObjectREFR : TESForm {TESForm* baseForm=nullptr;NiAVObject* root=nullptr;TESObjectREFR(UInt32 id,TESForm* base,NiAVObject* node):baseForm(base),root(node){refID=id;}};
std::map<UInt32,TESForm*> references;
TESForm* LookupForm(UInt32 id){auto found=references.find(id);return found==references.end()?nullptr:found->second;}
#include "drivables/VehicleGlass.h"
#include "drivables/GlassDamageRuntime.h"
namespace Drivables {
namespace VehicleAddonParts {
 const VehicleGlass::ShapeContract* GlassShapes(unsigned,unsigned& count){count=VehicleGlass::kShapeCount;return VehicleGlass::kShapes;}
 bool GlassUsesMeshPicking(unsigned form){return VehicleGlass::UsesMeshPicking(form);}
}
struct Config {const char* sndGlass="profile";} s_cfgGlobal;
std::map<UInt32,Config> profiles;
std::map<UInt32,UInt32> profileIDs;
void Log(const char* format,...){va_list args;va_start(args,format);vprintf(format,args);putchar('\n');va_end(args);}
UInt8* __cdecl Find(UInt8* root,const char* name){
 Log("find %s",name);if(!root)return nullptr;auto& children=((NiAVObject*)root)->children;
 auto it=children.find(name);return it==children.end()?nullptr:(UInt8*)it->second;
}
const auto kAddr_GetObjectByName=(std::uintptr_t)&Find;
UInt8* GetVehicleNode(TESObjectREFR* ref){Log("root %u",ref?ref->refID:0);return ref?(UInt8*)ref->root:nullptr;}
Config* ProfileForForm(UInt32 id){Log("profile %u",id);auto p=profiles.find(id);return p==profiles.end()?nullptr:&p->second;}
namespace OneBody {UInt32 ProfileFormForRef(TESObjectREFR* ref){Log("hull %u",ref->refID);auto p=profileIDs.find(ref->refID);return p==profileIDs.end()?0:p->second;}}
void NoteSeenVehicle(UInt32 id){Log("seen %u",id);}
void (*onUpdate)()=nullptr;
void UpdateSceneObject(UInt8* shape){Log("update %s %u",((NiAVObject*)shape)->GetName(),((NiAVObject*)shape)->m_flags);if(onUpdate)onUpdate();}
void PlayVehicleSound(const char* sound,float=1){Log("sound %s",sound);}
TESObjectREFR* nearVehicle=nullptr;
TESObjectREFR* NearestKnownVehicle(const NiVector3& pos,float radius){Log("near %.2f %.2f %.2f %.2f",pos.x,pos.y,pos.z,radius);return nearVehicle;}
const char* DefaultGlassSound(){return s_cfgGlobal.sndGlass;}
}
'''
old=fixture+'namespace Drivables {\nstd::map<UInt32,UInt8> s_glassStateMap;\nUInt32 s_glassDbg=0;\nstruct VehicleGlassPanel {NiAVObject* shape;UInt8 bit;};\n'
for name in ['VehicleGlassState','CollectGlassPanels','GlassMask','ApplyGlassPanels','ApplyGlassState','ShatterGlassMask','ShatterGlassPanel','ShatterGlass']:
    old+=function(baseline,name).replace('static void ApplyGlassState','void ApplyGlassState').replace('static UInt8 VehicleGlassState','UInt8 VehicleGlassState')
for name in ['GlassHitCheck','GlassHitCheckNearby']:old+=function(combat,name)
#the frozen owner assumed the whole fleet catalog fitted in one vehicle's array
old=old.replace('static_assert(VehicleGlass::kShapeCount <= VehicleGlass::kPanelCapacity);','')
old+=function(baseline,'MoveVehicleState')
old+=r'''
namespace GlassDamage {
void Forget(UInt32 id){s_glassStateMap.erase(id);}
void Transfer(UInt32 source,UInt32 destination){MoveVehicleState(s_glassStateMap,source,destination);}
UInt32 Clear(UInt32* refs,UInt32 capacity){UInt32 count=0;for(auto& e:s_glassStateMap)if(e.second&&count<capacity)refs[count++]=e.first;s_glassStateMap.clear();return count;}
void ResetLogs(){s_glassDbg=0;}
}
}
'''
owner=(ROOT/'drivables/GlassDamageRuntime.cpp').read_text()
kits=(ROOT/'drivables/HungParts.cpp').read_text()
preview=function(kits,'Preview')
assert preview.index('Follow(s_preview, body)') < preview.index('Ride(s_preview, body, true)') < preview.index('UpdateSceneObject')
films=r'''
namespace Drivables::VehicleAddonParts {
 UInt8 GlassBitForShape(unsigned, const char* name){return VehicleGlass::BitForShape(name);}
}
namespace Drivables::ScrapyardCrusher { bool active=false; bool Pressing(TESObjectREFR*) { return active; } }
namespace Drivables::HungParts {
 using VehicleGlass::kFilmPrefix;
 struct Kit {UInt32 base,filmCount;NiAVObject* films[3];} kit{};
 Kit* Find(UInt32 id){return id==100 ? &kit : nullptr;}
'''+function(kits,'RefreshFilms')+'}\n'
new=fixture+films+'\n'.join(line for line in owner.splitlines() if not line.startswith('#include'))
scenarios=r'''
using namespace Drivables;
void Dump(){Log("logs %u",s_glassDbg);for(auto& e:s_glassStateMap)Log("mask %u %u",e.first,e.second);}
int main(){
 NiAVObject root;NiAVObject panels[VehicleGlass::kShapeCount];TESForm base{77};TESObjectREFR veh{100,&base,&root};references[100]=&veh;
 s_cfgGlobal.sndGlass="global";profiles[77]={"base"};profiles[99]={"hull"};
 for(unsigned i=0;std::string(VehicleGlass::kShapes[i].name).rfind("DeSotoGlass",0)!=0;++i){panels[i].name=VehicleGlass::kShapes[i].name;panels[i].bound.center={(float)(i*50),0,0};panels[i].m_flags=8;root.children[panels[i].name]=&panels[i];}
 for(unsigned requested: {0u,1u,2u,4u,7u,255u}){
  GlassDamage::Forget(veh.refID);for(auto& p:panels)p.m_flags=8;
  bool changed=ShatterGlassPanel(&veh,(UInt8)requested,"panel");Log("changed %u",changed);Dump();
  Log("again %u",ShatterGlassPanel(&veh,(UInt8)requested,"repeat"));ApplyGlassState(&veh,0);Dump();
 }
 GlassDamage::Forget(100);profileIDs[100]=99;ShatterGlass(&veh,"all");Dump();
 GlassDamage::Forget(100);profileIDs.clear();profiles.clear();ShatterGlass(&veh,"global");Dump();
 GlassDamage::Forget(100);for(auto& p:panels)p.m_flags=0;
 panels[0].geometry=false;panels[1].m_kWorldBound=nullptr;panels[2].bound.center={0,0,0};panels[3].bound.center={0,0,0};
 root.children.erase(panels[4].name);
 Log("hit %u",GlassHitCheck(&veh,{0,0,0}));Dump();Log("hit %u",GlassHitCheck(&veh,{150,0,0}));Dump();
 for(unsigned i=0;i<23;++i)Log("miss %u",GlassHitCheck(&veh,{9000,0,0}));Dump();GlassDamage::ResetLogs();Log("resetmiss %u",GlassHitCheck(&veh,{9000,0,0}));Dump();
 Log("nan %u",GlassHitCheck(&veh,{std::numeric_limits<float>::quiet_NaN(),0,0}));
 for(UInt32 id:{0xAF3ul,0xB10ul}){profileIDs[100]=id;Log("mesh %u",GlassHitCheck(&veh,{0,0,0}));}
 profileIDs.clear();base.refID=0xAF3;Log("basemesh %u",GlassHitCheck(&veh,{0,0,0}));base.refID=77;
 nearVehicle=&veh;Log("nearhit %u",GlassHitCheckNearby({0,0,0}));nearVehicle=nullptr;Log("nearmiss %u",GlassHitCheckNearby({0,0,0}));
 Log("null %u",ShatterGlassPanel(nullptr,1,"null"));veh.baseForm=nullptr;Log("baseless %u",ShatterGlassPanel(&veh,1,"null"));veh.baseForm=&base;
 veh.root=nullptr;ApplyGlassState(&veh,0);Log("no root %u",ShatterGlassPanel(&veh,255,"missing"));veh.root=&root;
 for(unsigned capacity:{0u,1u,5u,16u,40u}){
  s_glassStateMap.clear();for(UInt32 id=30;id>0;--id)s_glassStateMap[id]=(UInt8)(id%4);
  GlassDamage::Transfer(30,8);GlassDamage::Transfer(300,8);GlassDamage::Transfer(29,29);GlassDamage::Forget(28);Dump();
  UInt32 ids[40]={};UInt32 count=GlassDamage::Clear(ids,capacity);Log("clear %u",count);for(UInt32 i=0;i<count;++i)Log("id %u",ids[i]);Dump();
 }
 auto shapeRun=[](const char* prefix,unsigned& first,unsigned& end){
  std::string head(prefix);first=0;
  while(first<VehicleGlass::kShapeCount&&std::string(VehicleGlass::kShapes[first].name).rfind(head,0)!=0)++first;
  end=first;while(end<VehicleGlass::kShapeCount&&std::string(VehicleGlass::kShapes[end].name).rfind(head,0)==0)++end;
  assert(end>first);
 };
 unsigned desotoFirst,desotoEnd,interceptorFirst,interceptorEnd;
 shapeRun("DeSotoGlass",desotoFirst,desotoEnd);shapeRun("InterceptorGlass",interceptorFirst,interceptorEnd);
 assert(std::string(VehicleGlass::kShapes[interceptorFirst].name)=="InterceptorGlassFront");
 const unsigned sideFirst=interceptorFirst+1;
 root.children.clear();s_glassStateMap.clear();base.refID=0x2D000C8C;
 for(unsigned i=desotoFirst;i<desotoEnd;++i){panels[i].name=VehicleGlass::kShapes[i].name;panels[i].m_flags=0;root.children[panels[i].name]=&panels[i];}
 for(unsigned selected=desotoFirst;selected<desotoEnd;++selected){
  GlassDamage::Forget(100);ApplyGlassState(&veh,0);
  assert(ShatterGlassPanel(&veh,VehicleGlass::kShapes[selected].bit,"desoto"));
  for(unsigned i=desotoFirst;i<desotoEnd;++i)assert(bool(panels[i].m_flags&1)==(i==selected));
 }
 ApplyGlassState(&veh,0);for(unsigned i=desotoFirst;i<desotoEnd;++i)assert(!(panels[i].m_flags&1));
 ShatterGlass(&veh,"desoto all");for(unsigned i=desotoFirst;i<desotoEnd;++i)assert(panels[i].m_flags&1);
 root.children.clear();s_glassStateMap.clear();base.refID=0x2D000C8A;
 NiAVObject glass,lamps;glass.name="InterceptorGlassFront";lamps.name="InterceptorLights";
 root.children[glass.name]=&glass;root.children[lamps.name]=&lamps;
 assert(ShatterGlassPanel(&veh,VehicleGlass::kPrimary,"interceptor"));
 assert((glass.m_flags&1)&&!(lamps.m_flags&1)&&VehicleGlassState(100)==1);
 assert(!ShatterGlassPanel(&veh,VehicleGlass::kPrimary,"repeat"));
 GlassDamage::Forget(100);ApplyGlassState(&veh,0);
 assert(!(glass.m_flags&1)&&!(lamps.m_flags&1)&&!VehicleGlassState(100));
 for(unsigned i=sideFirst;i<interceptorEnd;++i){panels[i].name=VehicleGlass::kShapes[i].name;panels[i].m_flags=0;root.children[panels[i].name]=&panels[i];}
 for(unsigned selected=sideFirst;selected<interceptorEnd;++selected){
  GlassDamage::Forget(100);ApplyGlassState(&veh,0);
  UInt8 bit=VehicleGlass::kShapes[selected].bit;
  assert(ShatterGlassPanel(&veh,bit,"interceptor side"));
  assert(VehicleGlassState(100)==bit&&!(glass.m_flags&1)&&!(lamps.m_flags&1));
  for(unsigned i=sideFirst;i<interceptorEnd;++i)assert(bool(panels[i].m_flags&1)==(i==selected));
  GlassDamage::Transfer(100,101);GlassDamage::Transfer(101,100);
  assert(VehicleGlassState(100)==bit);
 }
 GlassDamage::Forget(100);ApplyGlassState(&veh,0);
 for(unsigned i=sideFirst;i<interceptorEnd;++i)assert(!(panels[i].m_flags&1));
}
'''
lifetime=r'''
using namespace Drivables;
NiAVObject* discarded=nullptr;NiAVObject* replaced=nullptr;TESObjectREFR* active=nullptr;
void RemoveVehicle(){references.erase(active->refID);delete discarded;discarded=nullptr;onUpdate=nullptr;}
void ReplaceChild(){
 std::string name=discarded->name;delete discarded;discarded=nullptr;
 replaced=new NiAVObject();replaced->name=name;active->root->children[name]=replaced;onUpdate=nullptr;
}
int main(){
 NiAVObject root,first;first.name="Type73606Glass";root.children[first.name]=&first;
 TESForm base{77};TESObjectREFR vehicle{100,&base,&root};active=&vehicle;references[100]=&vehicle;
 NiAVObject tint,side,untinted;
 tint.name="KitTint_Type73606Glass";side.name="KitTint_HighwaymanGlassLeft";untinted.name="Other";
 HungParts::kit={77,3,{&tint,&side,&untinted}};
 assert(ShatterGlassPanel(&vehicle, VehicleGlass::kPrimary,"film"));
 assert((tint.m_flags&1)&&!side.m_flags&&!untinted.m_flags);
 GlassDamage::Forget(100);
 ApplyGlassState(&vehicle,0);
 assert(!tint.m_flags&&!side.m_flags);
 ScrapyardCrusher::active=true;
 ApplyGlassState(&vehicle,VehicleGlassState(100));
 assert((first.m_flags&1)&&(tint.m_flags&1)&&(side.m_flags&1)&&!VehicleGlassState(100));
 HungParts::RefreshFilms(&vehicle,0);
 assert((tint.m_flags&1)&&(side.m_flags&1));
 ScrapyardCrusher::active=false;
 ApplyGlassState(&vehicle,VehicleGlassState(100));
 assert(!first.m_flags&&!tint.m_flags&&!side.m_flags);
 HungParts::kit.base=99;
 ApplyGlassState(&vehicle,VehicleGlass::kPrimary);
 assert(!tint.m_flags);
 ApplyGlassState(&vehicle,0);
 HungParts::kit.base=77;
 discarded=new NiAVObject();discarded->name="HighwaymanGlassLeft";root.children[discarded->name]=discarded;
 onUpdate=RemoveVehicle;ApplyGlassState(&vehicle,7);assert(!discarded&&(first.m_flags&1));
 root.children.erase("HighwaymanGlassLeft");first.m_flags=0;references[100]=&vehicle;
 discarded=new NiAVObject();discarded->name="HighwaymanGlassLeft";root.children[discarded->name]=discarded;
 onUpdate=ReplaceChild;ApplyGlassState(&vehicle,7);
 assert(replaced&&(replaced->m_flags&1));delete replaced;
 puts("glass callback deletion and replacement contracts passed");
}
'''
work=ROOT/'build/core_to_5000/glass_damage';work.mkdir(parents=True,exist_ok=True)
with tempfile.TemporaryDirectory(prefix='glass-',dir=work if args.native else None) as folder:
    folder=Path(folder)
    modes=[('win32',['/O2','/fp:precise']),('win32_rtc',['/Od','/RTC1'])] if args.native else [('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]
    for mode,flags in modes:
        outputs=[]
        for name,code in [('baseline',old),('owner',new),('lifetime',new)]:
            cpp=folder/(name+'.cpp');exe=folder/(name+'-'+mode+('.exe' if args.native else ''));cpp.write_text(code+(lifetime if name=="lifetime" else scenarios))
            if args.native:
                def windows(path):return subprocess.check_output(['wslpath','-w',str(path)],text=True).strip()
                bat=folder/(name+'-'+mode+'.bat')
                command=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+windows(ROOT),windows(cpp),'/Fe:'+windows(exe)])
                bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+command+'\nexit /b %errorlevel%\n')
                subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',windows(bat)],cwd=folder,check=True)
            else:subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
            output=subprocess.check_output([str(exe)])
            if name=="lifetime": print(mode+": glass callback deletion/replacement passed")
            else: outputs.append(output)
        outputs=[b"\n".join(line for line in output.splitlines() if not line.startswith((b"find ",b"root ",b"hull "))) for output in outputs]
        if outputs[0]!=outputs[1]:
            import difflib
            raise AssertionError(''.join(difflib.unified_diff(outputs[0].decode().splitlines(True),outputs[1].decode().splitlines(True)))[:12000])
        print(mode+': state and effects replay matches '+BASELINE+' ('+str(len(outputs[0].splitlines()))+' records)')
