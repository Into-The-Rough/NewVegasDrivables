"""Exercise production shader preparation and native effect admission without the game."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess
import sys

root = Path(__file__).resolve().parents[1]
source = Path(sys.argv[1]).read_text() if len(sys.argv) > 1 else (root / "drivables/VehicleDamageVisuals.cpp").read_text()
forms = (root / "nvse/GameForms.h").read_text()
netimmerse = (root / "internal/netimmerse.h").read_text()


def function(name):
    match = re.search(r"static (?:void|bool|TESEffectShader\*) " + name + r"\([^;{}]*\)\s*\{", source)
    assert match, name
    depth = 1
    for end in range(match.end(), len(source)):
        depth += (source[end] == "{") - (source[end] == "}")
        if not depth:
            return source[match.start():end + 1]
    raise AssertionError(name)


layout = re.search(r"struct EffectShaderData\s*\{.*?\n\};", forms, re.S)[0]
refresh = re.search(r"void SetEmitterGeometry\([^{}]*\)\s*\{[^{}]*\}", netimmerse)[0]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <map>
#include <vector>
#define __thiscall
using UInt8=uint8_t;
using UInt16=uint16_t;
using UInt32=uintptr_t;
struct NiVector3{float x,y,z;};
using ColorRGBA=uint32_t;
struct BGSDebris{};
'''
fixture += layout + r'''
constexpr UInt32 kFormType_TESEffectShader=0x4F;
constexpr UInt32 kVehicleWreckFlames=0x5F9B6;
constexpr UInt32 kInitTempEffectVtableOffset=0xC4;
struct TESForm {
 UInt32 typeID=kFormType_TESEffectShader,refID=0;
 static TESForm* CreateFormByType(UInt32);
 virtual void CopyFrom(const TESForm*)=0;
 virtual void SetRefID(UInt32,bool)=0;
 virtual ~TESForm()=default;
};
static bool failForm=false,missingSource=false,failEffect=false;
static unsigned made=0,copied=0,unregistered=0,constructed=0,destroyed=0,heapAllocs=0,heapFrees=0;
static std::map<UInt32,TESForm*> registered;
constexpr UInt32 kFormHeapAllocate=0x401000,kFormHeapFree=0x401030;
template<class T>T CdeclCall(UInt32 address,UInt32 size){assert(address==kFormHeapAllocate);++heapAllocs;return (T)new char[size];}
template<class T>T CdeclCall(UInt32 address,char* data){assert(address==kFormHeapFree);++heapFrees;delete[] data;}
struct String {char* m_data=nullptr;uint16_t m_dataLen=0,m_bufLen=0;};
static void Assign(String& target,const char* text){
 target.m_data=CdeclCall<char*>(kFormHeapAllocate,UInt32(strlen(text)+1));strcpy(target.m_data,text);
 target.m_dataLen=target.m_bufLen=uint16_t(strlen(text));
}
struct TESTexture {String ddsPath;};
struct TESEffectShader:TESForm {
 EffectShaderData shaderData{};
 TESTexture particleShaderTexture;
 ~TESEffectShader(){delete[] particleShaderTexture.ddsPath.m_data;}
 void CopyFrom(const TESForm* other) override {
  auto source=static_cast<const TESEffectShader*>(other);
  shaderData=source->shaderData;++copied;
  if(source->particleShaderTexture.ddsPath.m_data)Assign(particleShaderTexture.ddsPath,source->particleShaderTexture.ddsPath.m_data);
 }
 void SetRefID(UInt32 id,bool generate) override {
  assert(!id&&!generate&&registered.count(refID));registered.erase(refID);refID=id;++unregistered;
 }
};
static TESEffectShader sourceShader,smokeShader;
static TESEffectShader* privateShader=nullptr;
TESForm* TESForm::CreateFormByType(UInt32 type) {
 assert(type==kFormType_TESEffectShader);
 if(failForm)return nullptr;
 ++made;privateShader=new TESEffectShader;privateShader->refID=0xFF000001;
 registered[privateShader->refID]=privateShader;return privateShader;
}
static TESForm* LookupForm(UInt32 id) {
 if(id==kVehicleWreckFlames)return missingSource?nullptr:&sourceShader;
 return id==0x5F9B8?&smokeShader:nullptr;
}
struct NiFixedString {
 std::string value;
 static NiFixedString Intern(const char* name){return {name};}
};
struct NiAVObject {
 std::string name;
 bool geometry=false,lighting=true,collision=false;
 unsigned effectOwners=0;
 std::vector<NiAVObject*> children;
 NiAVObject* GetObjectByName(NiFixedString* key) {
  if(name==key->value)return this;
  for(auto child:children)if(child)if(auto found=child->GetObjectByName(key))return found;
  return nullptr;
 }
};
using NiNode=NiAVObject;
template<class T>struct Array {
 std::vector<T> data;
 unsigned Size()const{return data.size();}
 bool Empty()const{return data.empty();}
 T operator[](unsigned i)const{return data[i];}
};
struct OwnedSources:Array<NiAVObject*> {
 void Clear(){for(auto node:data){assert(node->effectOwners);--node->effectOwners;}data.clear();}
 void Add(NiAVObject* node){++node->effectOwners;data.push_back(node);}
 ~OwnedSources(){Clear();}
};
//native 0xba8320 rejects bip subtrees but admits lit geometry, including skinned shapes
static void NativeCollect(NiAVObject* node,OwnedSources& sources) {
 if(!node)return;
 if(node->geometry){if(node->lighting)sources.Add(node);return;}
 if(node->name.compare(0,3,"Bip")==0)return;
 for(auto child:node->children)NativeCollect(child,sources);
}
struct ParticleShaderProperty;
template<class T>T ThisCall(UInt32,ParticleShaderProperty*,NiAVObject*);
struct ParticleShaderProperty {
 enum{kEmitFromGeometry=0};
 unsigned emitterMode=0;
 OwnedSources emitterGeometry;
'''
fixture += refresh + r'''
};
static unsigned sourceRefreshes=0,nativeSourceCount=0,nativeMode=0;
static void NativeRefresh(ParticleShaderProperty* prop,NiAVObject* node) {
 prop->emitterGeometry.Clear();
 if(prop->emitterMode==0)NativeCollect(node,prop->emitterGeometry);
 else if(prop->emitterMode==1&&node->collision)prop->emitterGeometry.Add(node);
}
template<class T>T ThisCall(UInt32 address,ParticleShaderProperty* prop,NiAVObject* node) {
 assert(address==0xBA8560);++sourceRefreshes;NativeRefresh(prop,node);
}
struct TESObjectREFR {
 UInt32 refID=1;void* parentCell=this;bool hasNode=true;
 NiNode root{"Scene Root"},bip{"Bip01"},base{"Base"},rot{"RotControl"},body{"Body"};
 NiAVObject panel{"BuggyBody",true},bonnet{"BuggyBonnet",true};
 TESObjectREFR(){root.children={&bip};bip.children={&base};base.children={&rot};rot.children={&body};body.children={&panel,nullptr,&bonnet};}
 NiNode* GetRefNiNode(){return hasNode?&root:nullptr;}
};
struct MagicShaderHitEffect {
 UInt32* vtable;
 TESObjectREFR* target;
 TESEffectShader* shader;
 float duration;
 Array<ParticleShaderProperty*> shaderProps;
 void* shaderNode=nullptr;
};
static bool initResult=true,particleNode=true;
static unsigned particleSystems=2;
static bool nullProperty=false;
static std::vector<MagicShaderHitEffect*> active;
static bool InitEffect(MagicShaderHitEffect* effect) {
 assert(effect->target&&effect->shader);
 nativeSourceCount=0;
 for(unsigned i=0;i<particleSystems;++i){
  auto prop=new ParticleShaderProperty;prop->emitterMode=nativeMode;
  NativeRefresh(prop,effect->target->GetRefNiNode());
  nativeSourceCount+=prop->emitterGeometry.Size();effect->shaderProps.data.push_back(prop);
 }
 if(nullProperty)effect->shaderProps.data.push_back(nullptr);
 effect->shaderNode=particleNode?effect:nullptr;
 return initResult;
}
static void DestroyEffect(MagicShaderHitEffect* effect,bool free) {
 assert(free);++destroyed;for(auto prop:effect->shaderProps.data)delete prop;delete effect;
}
static UInt32 vtable[64];
struct ProcessManager{static ProcessManager* Get(){static ProcessManager manager;return &manager;}};
template<class T>T* Ni_Alloc(){return failEffect?nullptr:new T;}
template<class T>T ThisCall(UInt32 address,MagicShaderHitEffect* effect,TESObjectREFR* target,TESEffectShader* shader,float duration) {
 assert(address==0x81F580);++constructed;
 effect->vtable=vtable;effect->target=target;effect->shader=shader;effect->duration=duration;return effect;
}
template<class T>T ThisCall(UInt32 address,ProcessManager*,MagicShaderHitEffect* effect) {
 assert(address==0x973FD0);active.push_back(effect);
}
template<class T>T ThisCall(UInt32 address,ProcessManager*,TESObjectREFR* target,TESEffectShader* shader) {
 assert(address==0x974A50);
 for(auto it=active.begin();it!=active.end();) {
  if((*it)->target==target&&(*it)->shader==shader){DestroyEffect(*it,true);it=active.erase(it);}
  else ++it;
 }
}
template<class... A>void Log(const char*,A...){}
'''
sheets = "\n".join(re.search(r"constexpr const char\* " + name + r" = [^;]+;", source)[0] for name in ("kFlameSheet", "kSmokeSheet"))
production = sheets + "\n" + "\n".join(function(name) for name in (
    "SetGameString", "ConfigureVehicleSheet", "ConfigureVehicleFlames", "VehicleEffectShader", "PlayVehicleEffectShader", "StopVehicleEffectShader"))
tests = r'''
int main(){
 vtable[0]=(UInt32)DestroyEffect;vtable[kInitTempEffectVtableOffset/4]=(UInt32)InitEffect;
 sourceShader.refID=kVehicleWreckFlames;Assign(sourceShader.particleShaderTexture.ddsPath,"Effects/FXFlameSmallSub02.dds");
 Assign(smokeShader.particleShaderTexture.ddsPath,"Effects/FXSmokeSub01.dds");
 smokeShader.shaderData.textureCountU=4;smokeShader.shaderData.textureCountV=4;heapAllocs=0;
 sourceShader.shaderData.flags=0x28;
 sourceShader.shaderData.addonModels=(BGSDebris*)1;
 sourceShader.shaderData.particleBirthPersistRatio=15;sourceShader.shaderData.particleLifetime=.35f;
 sourceShader.shaderData.colorKey2=0xFF9C17;sourceShader.shaderData.textureCountU=4;sourceShader.shaderData.textureCountV=2;
 TESObjectREFR car,other;other.refID=2;
 missingSource=true;assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));missingSource=false;
 sourceShader.typeID=0;assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));sourceShader.typeID=kFormType_TESEffectShader;
 failForm=true;assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));failForm=false;assert(!made);
 auto smoke=VehicleEffectShader(0x5F9B8);
 assert(smoke&&smoke!=&smokeShader&&made==1&&copied==1&&unregistered==1&&registered.empty()&&!smoke->refID);
 assert(!strcmp(smoke->particleShaderTexture.ddsPath.m_data,kSmokeSheet)&&smoke->particleShaderTexture.ddsPath.m_dataLen==strlen(kSmokeSheet));
 assert(smoke->shaderData.textureCountU==2&&smoke->shaderData.textureCountV==2&&heapFrees==1);
 assert(!strcmp(smokeShader.particleShaderTexture.ddsPath.m_data,"Effects/FXSmokeSub01.dds")&&smokeShader.shaderData.textureCountU==4);
 assert(VehicleEffectShader(0x5F9B8)==smoke&&made==1);
 assert(PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));
 assert(nativeSourceCount==0);
 assert(car.panel.effectOwners==particleSystems&&car.bonnet.effectOwners==particleSystems);
 for(auto prop:active[0]->shaderProps.data){
  assert(prop->emitterGeometry.Size()==2);
  assert(prop->emitterGeometry[0]==&car.panel&&prop->emitterGeometry[1]==&car.bonnet);
 }
 assert(sourceRefreshes==particleSystems);
 assert(made==2&&copied==2&&unregistered==2&&registered.empty()&&heapFrees==2);
 assert(privateShader!=&sourceShader&&!privateShader->refID&&active.size()==1&&active[0]->shader==privateShader);
 auto& data=privateShader->shaderData;
 assert((data.flags&1)&&!(data.flags&8)&&(data.flags&0x20)&&!data.addonModels);
 assert(data.particleBirthPersistRatio>=60&&data.particleBirthPersistRatio<=128);
 assert(data.particleBirthFullRatio<=128&&data.particleLifetime>.35f);
 assert(data.particleBirthFullRatio==data.particleBirthPersistRatio&&data.particleBirthRampUpTime<.5f);
 assert(data.initialVelocity.z>0&&data.acceleration.z>0&&data.scaleKey1>=30&&data.scaleKey2>0);
 assert(data.colorKey1Alpha==0&&data.colorKey2Alpha>0&&data.colorKey3Alpha==0);
 assert(data.colorKey1Time<data.colorKey2Time&&data.colorKey2Time<data.colorKey3Time);
 assert(data.textureCountU==2&&data.textureCountV==2&&data.colorKey2==0xFF9C17);
 assert(!strcmp(privateShader->particleShaderTexture.ddsPath.m_data,kFlameSheet));
 assert(!strcmp(sourceShader.particleShaderTexture.ddsPath.m_data,"Effects/FXFlameSmallSub02.dds"));
 assert(sourceShader.shaderData.textureCountU==4&&sourceShader.shaderData.textureCountV==2);
 assert(sourceShader.shaderData.flags==0x28&&sourceShader.shaderData.addonModels==(BGSDebris*)1);
 assert(sourceShader.shaderData.particleBirthPersistRatio==15&&sourceShader.shaderData.particleLifetime==.35f);
 assert(sourceShader.refID==kVehicleWreckFlames);
 assert(PlayVehicleEffectShader(&other,kVehicleWreckFlames,8)&&made==2&&copied==2);
 StopVehicleEffectShader(&car,kVehicleWreckFlames);assert(active.size()==1&&active[0]->target==&other);
 assert(!car.panel.effectOwners&&!car.bonnet.effectOwners&&other.panel.effectOwners==particleSystems);
 StopVehicleEffectShader(&other,kVehicleWreckFlames);assert(active.empty());
 assert(!other.panel.effectOwners&&!other.bonnet.effectOwners);
 unsigned refreshes=sourceRefreshes;
 car.body.name="Chassis";
 assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&active.empty()&&sourceRefreshes==refreshes);
 car.bip.name="VehicleRig";
 assert(PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&nativeSourceCount==4&&sourceRefreshes==refreshes);
 StopVehicleEffectShader(&car,kVehicleWreckFlames);
 car.body.name="Body";
 assert(PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&sourceRefreshes==refreshes+particleSystems);
 assert(car.panel.effectOwners==particleSystems&&car.bonnet.effectOwners==particleSystems);
 StopVehicleEffectShader(&car,kVehicleWreckFlames);car.bip.name="Bip01";
 NiAVObject outside{"UnrelatedRootGeometry",true};car.root.children.push_back(&outside);
 assert(PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&nativeSourceCount==2);
 assert(!outside.effectOwners&&car.panel.effectOwners==particleSystems);
 StopVehicleEffectShader(&car,kVehicleWreckFlames);car.root.children.pop_back();refreshes=sourceRefreshes;
 nativeMode=1;car.root.collision=true;
 assert(PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&nativeSourceCount==2&&sourceRefreshes==refreshes);
 assert(car.root.effectOwners==2&&!car.panel.effectOwners);
 StopVehicleEffectShader(&car,kVehicleWreckFlames);assert(!car.root.effectOwners);
 car.root.collision=false;
 assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&sourceRefreshes==refreshes);nativeMode=0;
 car.panel.lighting=false;car.bonnet.lighting=false;
 unsigned failures=destroyed;
 assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&active.empty()&&destroyed==failures+1);
 assert(!car.panel.effectOwners&&!car.bonnet.effectOwners);
 car.panel.lighting=true;car.bonnet.lighting=true;
 nullProperty=true;
 assert(PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));StopVehicleEffectShader(&car,kVehicleWreckFlames);
 nullProperty=false;
 unsigned before=constructed;
 assert(!PlayVehicleEffectShader(nullptr,kVehicleWreckFlames,8));
 car.parentCell=nullptr;assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));car.parentCell=&car;
 car.hasNode=false;assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));car.hasNode=true;
 failEffect=true;assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8));failEffect=false;
 assert(constructed==before);
 for(unsigned mode=0;mode<3;++mode){
  initResult=mode!=0;particleSystems=mode==1?0:1;particleNode=mode!=2;
  before=destroyed;
  assert(!PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&active.empty()&&destroyed==before+1);
 }
 initResult=true;particleSystems=0;particleNode=false;
 assert(PlayVehicleEffectShader(&car,0x5F9B8,8));StopVehicleEffectShader(&car,0x5F9B8);
 particleSystems=1;particleNode=true;
 assert(PlayVehicleEffectShader(&car,0x5F9B8,8)&&nativeSourceCount==0&&car.panel.effectOwners==1);
 StopVehicleEffectShader(&car,0x5F9B8);assert(!car.panel.effectOwners);
 assert(PlayVehicleEffectShader(&car,kVehicleWreckFlames,8)&&made==2);
 StopVehicleEffectShader(&car,kVehicleWreckFlames);
 assert(active.empty()&&constructed==destroyed);delete privateShader;delete smoke;
 assert(!car.panel.effectOwners&&!car.bonnet.effectOwners&&!car.root.effectOwners);
 puts("PASS production fire shader: Bip01 source exclusion, Body binding, all particle batches, owned geometry cleanup, native source/mode preservation, empty-source refusal, smoke binding, private shader isolation, native stop and retry");
}
'''
with TemporaryDirectory(prefix="vehicle-fire-shader-") as directory:
    path = Path(directory)
    cpp = path / "test.cpp"
    cpp.write_text(fixture + production + tests)
    for name, flags in (("release", ["-O2"]),
                        ("sanitized", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])):
        binary = path / name
        subprocess.run(["g++", "-std=c++17", *flags, str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
