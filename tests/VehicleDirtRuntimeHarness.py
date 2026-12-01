#!/usr/bin/env python3
"""exercise the production dust runtime against driving, rain, crush, wash, saves and 3d lifetime changes."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'drivables/VehicleDirt.cpp').read_text()
body = source[source.index('namespace Drivables::VehicleDirt'):]
fixture = r'''
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>
using UInt32 = uintptr_t;
struct BSShaderProperty { enum {kType_PPLighting=8}; unsigned shaderType=8; unsigned lastRenderPassState=99; };
struct NiMaterialProperty { float alpha=1; void* m_controller=nullptr; unsigned m_uiRevID=0; };
NiMaterialProperty sharedMaterial;
unsigned materialClones=0;
struct NiNode; struct NiGeometry;
struct NiAVObject {
 const char* name=""; virtual ~NiAVObject(){}
 const char* GetName(){return name;}
 virtual NiGeometry* GetNiGeometry(){return nullptr;}
 virtual NiNode* GetNiNode(){return nullptr;}
};
struct NiGeometry:NiAVObject {
 BSShaderProperty own; BSShaderProperty* shaderProp=&own;
 NiMaterialProperty* materialProp=&sharedMaterial; NiMaterialProperty* attached=&sharedMaterial;
 std::vector<std::unique_ptr<NiMaterialProperty>> materials;
 bool hidden=true; unsigned writes=0;
 void SetHidden(bool value){hidden=value;++writes;}
 NiGeometry* GetNiGeometry() override {return this;}
};
struct Children { NiAVObject** data=nullptr; unsigned count=0; unsigned Size(){return count;} NiAVObject* operator[](unsigned i){return data[i];} };
struct NiNode:NiAVObject {
 std::vector<NiAVObject*> kids; Children m_children;
 NiNode* GetNiNode() override {return this;}
 void Add(NiAVObject* child){kids.push_back(child);m_children.data=kids.data();m_children.count=(unsigned)kids.size();}
};
//0xb57c60 replaces the property-list material, updateproperties refreshes the geometry cache
void CdeclCall(UInt32 address,NiGeometry* shape){
 if(address!=0xB57C60||shape->materialProp->m_controller)std::abort();
 shape->materials.push_back(std::make_unique<NiMaterialProperty>(*shape->materialProp));
 shape->attached=shape->materials.back().get();++materialClones;
}
void ThisCall(UInt32 address,NiGeometry* shape){if(address!=0xA5A040)std::abort();shape->materialProp=shape->attached;}
struct TESObjectCELL { bool interior=false; bool IsInterior(){return interior;} };
struct TESForm { UInt32 refID=0; bool reference=true; bool GetIsReference(){return reference;} };
struct TESObjectREFR:TESForm { bool deleted=false,drivable=true; NiNode* root=nullptr; TESObjectCELL* parentCell=nullptr; bool IsDeleted(){return deleted;} NiNode* GetRefNiNode(){return root;} };
std::map<UInt32,TESForm*> forms;
TESForm* LookupForm(UInt32 id){auto f=forms.find(id);return f==forms.end()?nullptr:f->second;}
bool raining=false; UInt32 crushed=0; std::map<UInt32,UInt32> migrated;
struct NVSESerializationInterface {
 std::vector<UInt32> words; size_t at=0; bool open=true; std::map<UInt32,UInt32> resolve;
 bool OpenRecord(UInt32 type,UInt32 version){return open&&type=='DRDU'&&version==1;}
 void WriteRecord32(UInt32 value){words.push_back(value);}
 UInt32 ReadRecord32(){return at<words.size()?words[at++]:0;}
 bool ResolveRefID(UInt32 saved,UInt32* out){auto r=resolve.find(saved);if(r==resolve.end())return false;*out=r->second;return true;}
};
namespace Drivables {
 void Log(const char*,...){}
 bool IsDrivableRef(UInt32 id){auto* f=LookupForm(id);return f&&f->GetIsReference()&&!((TESObjectREFR*)f)->deleted&&((TESObjectREFR*)f)->drivable;}
 namespace HorseCoatWeather { bool Raining(){return raining;} }
 namespace CarCrush { bool IsBound(UInt32 id){return id&&id==crushed;} }
 namespace OneBody { UInt32 MigratedHullFor(UInt32 id){auto m=migrated.find(id);return m==migrated.end()?0:m->second;} }
}
#include "drivables/VehicleDirtPolicy.h"
#include "drivables/VehicleDirt.h"
'''
tests = r'''
using namespace Drivables::VehicleDirt;
namespace Policy = Drivables::VehicleDirtPolicy;
void Check(bool ok,const char* name){if(!ok){printf("FAIL %s\n",name);std::exit(1);}printf("PASS %s\n",name);}
struct Car {
 TESObjectREFR ref; TESObjectCELL cell; NiNode root,door; NiGeometry paint,dust,doorDust;
 Car(UInt32 id){
  ref.refID=id;ref.root=&root;ref.parentCell=&cell;forms[id]=&ref;
  root.name="Car";door.name="DoorFL";paint.name="CorvegaBodyBody_Body";
  dust.name="DrvDirtCorvegaBodyBody_Body";doorDust.name="DrvDirtCorvegaBodyBody_DoorFL";
  root.Add(&paint);root.Add(&door);root.Add(&dust);door.Add(&doorDust);
 }
};
//mirrors the runtime's audit phase so each audit covers exactly fifteen updates of dt
unsigned phase=0;
void Step(float dt,bool enabled){Update(dt,enabled);if(++phase>=15)phase=0;}
void Audit(float dt=.05f,bool enabled=true){while(phase)Step(0,enabled);for(unsigned i=0;i<15;++i)Step(dt,enabled);}
//one dusty run along x at 1000 units a second
void Run(UInt32 id,float distance,unsigned dusty=4,unsigned grounded=4,float start=0){
 for(float x=start;x<=start+distance+.01f;x+=50) Drive(id,x,0,0,dusty,grounded,.05f);
}
bool Shows(Car& car,float amount){
 for(NiGeometry* skin:{&car.dust,&car.doorDust}){
  if(amount<=0){if(!skin->hidden)return false;continue;}
  if(skin->hidden||std::fabs(skin->materialProp->alpha-amount)>.002f)return false;
 }
 return true;
}
int main(){
 Car first(42),second(43);
 Check(!Supports(nullptr)&&Supports(&first.ref),"a model with DrvDirt shapes takes dust");
 Run(42,9000,0);Audit();
 Check(Amount(42)==0&&Shows(first,0)&&materialClones==0,"tarmac leaves a car clean and allocates nothing");
 Run(42,18000,4,4,20000);Audit();
 Check(std::fabs(Amount(42)-.1f)<.002f,"18000 units of dusty ground lays a tenth of full dust");
 Check(Shows(first,Amount(42)),"skins under the body and the door show the amount");
 Check(materialClones==2&&sharedMaterial.alpha==1&&Shows(second,0),"each skin gets a private material, the shared one and other cars stay clean");
 Check(first.paint.writes==0,"paint shapes are never touched");
 Check(first.dust.own.lastRenderPassState==0,"opacity change invalidates native render passes");
 unsigned writes=first.dust.writes;
 for(unsigned i=0;i<14;++i)Step(.05f,true);
 Check(first.dust.writes==writes,"the audit runs every fifteenth update");
 Audit();Check(first.dust.writes==writes&&materialClones==2,"an unchanged amount writes nothing");
 float before=Amount(42);
 Drive(42,1e6f,0,0,4,4,.05f);Drive(42,1e6f+50,0,0,4,4,.05f);
 Check(std::fabs(Amount(42)-before-50/Policy::kDirtyDistance)<1e-5f,"a teleport adds nothing, driving on from there does");
 before=Amount(42);Run(42,18000,2,4,40000);
 Check(std::fabs(Amount(42)-before-.05f)<.002f,"two dusty wheels of four gather half as fast");
 before=Amount(42);Run(42,9000,0,0,60000);
 Check(Amount(42)==before,"airborne wheels gather nothing");
 before=Amount(42);raining=true;Audit(.9f);
 Check(std::fabs(Amount(42)-(before-13.5f/Policy::kRainWashSeconds))<.002f&&Shows(first,Amount(42)),"rain outdoors washes over game time");
 before=Amount(42);first.cell.interior=true;Audit(.9f);
 Check(Amount(42)==before,"rain does not reach a car indoors");
 first.cell.interior=false;raining=false;
 before=Amount(42);crushed=42;Audit();
 Check(Shows(first,0)&&Amount(42)==before,"a crushed car sheds its skin but keeps its dust");
 crushed=0;Audit();Check(Shows(first,Amount(42)),"its dust returns once the crush lets go");
 Audit(.05f,false);Check(Shows(first,0)&&Amount(42)==before,"switching dust off hides every skin");
 Run(42,9000,4,4,80000);Check(Amount(42)==before,"no dust gathers while switched off");
 Audit();Check(Shows(first,Amount(42)),"switching it back on restores the look");
 first.doorDust.materialProp->m_controller=&first;float saved=first.doorDust.materialProp->alpha;
 Run(42,9000,4,4,100000);Audit();
 Check(first.doorDust.materialProp->alpha==saved&&Shows(first,0)==false&&std::fabs(first.dust.materialProp->alpha-Amount(42))<.002f,
  "an animated material is left alone and the other skins still update");
 first.doorDust.materialProp->m_controller=nullptr;
 NiNode reloaded;NiGeometry fresh;fresh.name="DrvDirtCorvegaBodyBody_Body";reloaded.name="Car";reloaded.Add(&fresh);
 first.ref.root=&reloaded;unsigned clones=materialClones;Audit();
 Check(!fresh.hidden&&std::fabs(fresh.materialProp->alpha-Amount(42))<.002f&&materialClones==clones+1,"reloaded 3d gets its own material and the retained amount");
 first.ref.root=&first.root;Audit();
 Check(!Wash(43),"washing a clean car does nothing");
 Check(Wash(42)&&Amount(42)==0,"wash clears the dust");phase=15;
 Audit();Check(Shows(first,0),"the skins hide on the next audit");
 Run(42,90000,4,4,200000);Run(43,36000,4,4,0);
 float a=Amount(42),b=Amount(43);
 NVSESerializationInterface out;Save(&out);
 Check(out.words.size()==5,"save writes a count and a pair per dusty car");
 Reset();phase=0;Check(Amount(42)==0&&Amount(43)==0,"reset drops every car's dust");
 NVSESerializationInterface in;in.words=out.words;in.resolve[42]=42;in.resolve[43]=44;migrated[44]=43;
 Load(&in,1,(unsigned)in.words.size()*4);
 Check(std::fabs(Amount(42)-a)<.0002f&&std::fabs(Amount(43)-b)<.0002f,"load restores dust through ref and hull migration");
 Reset();phase=0;NVSESerializationInterface bad;bad.words=out.words;bad.resolve[42]=42;
 Load(&bad,1,(unsigned)bad.words.size()*4+4);Check(Amount(42)==0,"a record of the wrong length is rejected");
 bad.at=0;Load(&bad,2,(unsigned)bad.words.size()*4);Check(Amount(42)==0,"an unknown record version is rejected");
 Reset();phase=0;first.ref.deleted=true;Run(42,9000);Audit();Check(Shows(first,0),"a deleted reference is left alone");
 Reset();phase=0;Car debug(50),other(51);
 unsigned priorClones=materialClones;
 Check(SetForDebug(50,100)&&Amount(50)==1&&Shows(debug,0)&&materialClones==priorClones,
  "debug queues full dirt without touching the scene in the console");
 Update(0,true);Check(Shows(debug,1)&&Shows(other,0),"next update paints only the selected car");
 Check(SetForDebug(50,50),"debug accepts half dirt");Update(0,true);
 Check(Shows(debug,.5f)&&Amount(50)==.5f,"debug half dirt uses the normal material path");
 Check(SetForDebug(50,0),"debug accepts clean");Update(0,true);
 Check(Shows(debug,0)&&Amount(50)==0,"debug zero immediately hides the layer");
 Check(!SetForDebug(50,NAN)&&!SetForDebug(50,INFINITY)&&!SetForDebug(50,-1)&&!SetForDebug(50,101)
  &&Amount(50)==0,"invalid debug percentages leave state unchanged");
 Check(!SetForDebug(0,100)&&!SetForDebug(999,100),"null and missing debug references fail");
 debug.ref.deleted=true;Check(!SetForDebug(50,100),"deleted debug target fails");debug.ref.deleted=false;
 debug.ref.reference=false;Check(!SetForDebug(50,100),"non-reference debug target fails");debug.ref.reference=true;
 debug.ref.drivable=false;Check(!SetForDebug(50,100),"non-vehicle debug target fails");debug.ref.drivable=true;
 debug.ref.root=nullptr;Check(!SetForDebug(50,100),"unloaded debug target fails");debug.ref.root=&debug.root;
 NiNode empty;debug.ref.root=&empty;Check(!SetForDebug(50,100),"a vehicle without dirt shapes fails");debug.ref.root=&debug.root;
 crushed=50;Check(!SetForDebug(50,100),"crushed debug target fails");crushed=0;
 Check(SetForDebug(50,75),"debug accepts three-quarter dirt");
 NVSESerializationInterface debugSave;Save(&debugSave);
 Check(debugSave.words.size()==3&&debugSave.words[1]==50&&debugSave.words[2]==7500,
  "debug dirt uses the existing save format");
 Reset();phase=0;debugSave.resolve[50]=50;Load(&debugSave,1,12);Audit();
 Check(Amount(50)==.75f&&Shows(debug,.75f),"debug dirt survives normal save and load");
 Check(Wash(50),"normal wash clears debug dirt");Update(0,true);Check(Shows(debug,0),"washed debug dirt hides");
 Reset();phase=0;
 for(unsigned i=0;i<Policy::kMaxSaved;++i)Drive(1000+i,0,0,0,0,0,.05f);
 Check(!SetForDebug(50,100)&&Amount(50)==0,"debug respects the saved-entry cap");
 Reset();phase=0;Check(SetForDebug(50,25),"existing debug entry starts at quarter dirt");
 for(unsigned i=0;i<Policy::kMaxSaved-1;++i)Drive(1000+i,0,0,0,0,0,.05f);
 Check(SetForDebug(50,100)&&Amount(50)==1,"an existing debug entry can change at capacity");
 printf("PASS vehicle dust runtime\n");
}
'''
with TemporaryDirectory(prefix='vehicle-dust-contract-') as temp:
    cpp = Path(temp)/'test.cpp'
    exe = Path(temp)/'test'
    cpp.write_text(fixture+body+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-pthread','-I',str(ROOT),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
