"""Compile the production adapter against independent native ownership contracts.

Models shared NIF properties, native private arrays, texture references, the
property list and cached slots, and callback boundaries. No FNV renderer runs.
"""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT = Path(__file__).resolve().parents[1]
source = "\n".join(line for line in (ROOT / "drivables/HorseCoatMaterial.cpp").read_text().splitlines()
                   if not line.startswith("#include"))
fixture = r'''
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <limits>
#include <strings.h>
#include <memory>
#include <vector>
#include <functional>
#include <string>
#include <map>
#include <cstdarg>
#include <algorithm>
using UInt32 = uintptr_t;
constexpr UInt32 kVtbl_BSShaderPPLightingProperty=1,kVtbl_BSShaderTextureSet=2,kVtbl_NiMaterialProperty=3;
constexpr UInt32 kVtbl_NiSourceTexture=4;
constexpr unsigned MAX_PATH=260;
#define _stricmp strcasecmp
#define _strnicmp strncasecmp
template<size_t N> void strcpy_s(char(&out)[N],const char* in){assert(strlen(in)<N);strcpy(out,in);}
struct Ref {UInt32 tag=0;int refs=0;bool dead=false;};
int calls=0,loads=0,clones=0;
bool tickBusy=false;
std::function<void(const char*)> boundary;
void Tick(const char* name){++calls;if(boundary&&!tickBusy){tickBusy=true;boundary(name);tickBusy=false;}}
void Add(Ref* r){if(r){assert(!r->dead);++r->refs;}}
void Drop(Ref* r);
template<class T> void Assign(T** slot,T* value){if(*slot!=value){Drop(*slot);*slot=value;Add(value);}}
void NiReplaceObject(void* slot,Ref* value){Assign((Ref**)slot,value);Tick("replace-pointer");}
struct TempNiRefObject {Ref* value;TempNiRefObject(Ref* r):value(r){Add(r);}~TempNiRefObject(){Drop(value);Tick("temporary-release");}};
struct NiFixedString {const char* path=nullptr;operator const char*()const{return path;}static NiFixedString Intern(const char*){return {};}};
struct NiTexture:Ref{void* textureData=nullptr;};
struct NiSourceTexture:NiTexture {NiFixedString ddsPath1;NiSourceTexture(){tag=kVtbl_NiSourceTexture;}} dry,normal,dust,wet,wetNormal,other;
struct BSShaderTextureSet:Ref {
 std::string paths[6];
 BSShaderTextureSet(){tag=kVtbl_BSShaderTextureSet;}
 const char* GetTextureFilename(UInt32 i){assert(!dead);Tick("get-filename");return paths[i].c_str();}
 void SetTextureFilename(UInt32 i,const char* p){assert(!dead);paths[i]=p;Tick("set-filename");}
 static BSShaderTextureSet* Create();
};
struct BSShaderPPLightingProperty:Ref {
 struct LightList {std::vector<struct Light*> values;bool Empty()const{return values.empty();}} illuminatingLights;
 void* lastLight=nullptr;
 void* m_controller=nullptr;
 BSShaderTextureSet* textureSet=nullptr;
 unsigned word0A8=2,word0AA=0,lastRenderPassState=7;
 unsigned flags1=1,flags2=0,shaderIndex=29;
 NiTexture* storage[6][2]={};NiTexture** srcTextures[6]={};
 BSShaderPPLightingProperty(){tag=kVtbl_BSShaderPPLightingProperty;for(int i=0;i<6;i++)srcTextures[i]=storage[i];}
 BSShaderPPLightingProperty* Clone();
};
struct BSShaderProperty {enum {kFlag1_Specular=1};};
struct NiMaterialProperty:Ref {void* m_controller=nullptr;unsigned isExternalEmit=0,m_uiRevID=0;float glossiness=92.16f,alpha=1,specularRGB[3]={.99997f,.99997f,.99997f};};
void Drop(Ref* r){
 if(!r)return;assert(r->refs>0&&!r->dead);if(--r->refs)return;r->dead=true;
 if(r->tag==kVtbl_BSShaderPPLightingProperty){auto* s=(BSShaderPPLightingProperty*)r;Drop(s->textureSet);for(auto& row:s->storage)for(auto* t:row)Drop(t);}
 Tick("destroy");
}
std::vector<std::unique_ptr<BSShaderTextureSet>> sets;
std::vector<std::unique_ptr<BSShaderPPLightingProperty>> shaders;
std::vector<std::unique_ptr<NiMaterialProperty>> materials;
bool sharedClone=false,missingTexture=false,sharedMaterial=false,failSet=false,failClone=false;
BSShaderTextureSet* BSShaderTextureSet::Create(){
 Tick("create-set");if(failSet)return nullptr;sets.emplace_back(new BSShaderTextureSet);return sets.back().get();
}
BSShaderPPLightingProperty* BSShaderPPLightingProperty::Clone(){
 assert(!dead);Tick("clone");++clones;if(failClone)return nullptr;
 shaders.emplace_back(new BSShaderPPLightingProperty);auto* s=shaders.back().get();
 s->textureSet=textureSet;Add(textureSet);s->flags1=flags1;s->flags2=flags2;
 for(int i=0;i<6;i++){for(int j=0;j<2;j++)Assign(&s->storage[i][j],srcTextures[i][j]);if(sharedClone)s->srcTextures[i]=srcTextures[i];}
 return s;
}
NiTexture* Texture(const std::string& path){
 if(path.empty())return nullptr;if(path=="dust.dds")return &dust;if(path=="wet.dds")return &wet;
 if(path=="wet_n.dds")return &wetNormal;if(path=="other.dds")return &other;
 if(path.find("horse_body_")!=std::string::npos&&path.size()>6&&path.compare(path.size()-6,6,"_n.dds")==0)return &normal;
 if(path.find("horse_body_")!=std::string::npos)return &dry;return nullptr;
}
void ThisCall(unsigned a,BSShaderPPLightingProperty* s,std::nullptr_t,std::nullptr_t){
 assert(a==0xB66AD0&&!s->dead);++loads;
 for(int i=0;i<6;i++)Assign(&s->srcTextures[i][0],missingTexture?nullptr:Texture(s->textureSet->paths[i]));
 Tick("load");
}
struct NiGeometry;
struct NiAVObject:Ref {NiGeometry* GetNiGeometry();};
struct NiGeometry:NiAVObject {BSShaderPPLightingProperty* shaderProp=nullptr,*listed=nullptr;NiMaterialProperty* materialProp=nullptr,*listedMaterial=nullptr;};
struct Light {bool alive=true;std::vector<NiGeometry*> geometries;};
void AttachLight(Light& light,NiGeometry& body){
 assert(light.alive);auto& list=body.shaderProp->illuminatingLights.values;
 if(std::find(list.begin(),list.end(),&light)==list.end())list.push_back(&light);
 if(std::find(light.geometries.begin(),light.geometries.end(),&body)==light.geometries.end()){light.geometries.push_back(&body);Add(&body);}
}
void RemoveLight(BSShaderPPLightingProperty* shader,Light* light){
 assert(light->alive&&!shader->lastLight);auto& list=shader->illuminatingLights.values;
 list.erase(std::remove(list.begin(),list.end(),light),list.end());
}
void DestroyLight(Light& light){
 assert(light.alive);for(auto* body:light.geometries){RemoveLight(body->shaderProp,&light);Drop(body);}
 light.geometries.clear();light.alive=false;
}
void Render(NiGeometry& body){for(auto* light:body.shaderProp->illuminatingLights.values)assert(light->alive);}
NiGeometry* NiAVObject::GetNiGeometry(){assert(!dead);return (NiGeometry*)this;}
struct NiNode:Ref {NiGeometry* body=nullptr;NiAVObject* GetObjectByName(NiFixedString*){assert(!dead);Tick("find-body");return body;}};
struct TESForm {UInt32 refID=0;bool actor=true,reference=true;bool GetIsReference(){return reference;}bool IsActor(){return actor;}};
struct TESObjectREFR:TESForm {bool deleted=false;TESForm* baseForm=nullptr;NiNode* root=nullptr;bool IsDeleted(){return deleted;}NiNode* GetRefNiNode(){return root;}};
TESForm base;
constexpr unsigned N=65;
TESObjectREFR horses[N];NiGeometry bodies[N];NiNode roots[N];
BSShaderTextureSet sharedSet;
BSShaderPPLightingProperty sharedShader,foreignShader;
NiMaterialProperty material,foreignMaterial;
TESForm* LookupForm(UInt32 id){Tick("lookup");return id>=1&&id<=N?&horses[id-1]:nullptr;}
namespace Drivables::HorseAppearance {bool IsBase(UInt32 id){return id==99;}}
std::vector<std::string> logs;
void Log(const char* fmt,...){char line[4096];va_list args;va_start(args,fmt);vsnprintf(line,sizeof(line),fmt,args);va_end(args);logs.emplace_back(line);}
void ThisCall(unsigned a,NiGeometry* body,BSShaderPPLightingProperty* shader){
 assert(!body->dead);
 if(a==0x654640){assert(body->listed==shader);Assign(&body->listed,(BSShaderPPLightingProperty*)nullptr);Tick("detach-shader");}
 else {assert(a==0x439410&&!body->listed);Assign(&body->listed,shader);Tick("attach-shader");}
}
void ThisCall(unsigned a,NiGeometry* body,NiMaterialProperty* mat){
 assert(!body->dead);
 if(a==0x654640){assert(body->listedMaterial==mat);Assign(&body->listedMaterial,(NiMaterialProperty*)nullptr);Tick("detach-material");}
 else {assert(a==0x439410&&!body->listedMaterial);Assign(&body->listedMaterial,mat);Tick("attach-material");}
}
void ThisCall(unsigned a,NiGeometry* body){
 assert(a==0xA5A040&&!body->dead);Assign(&body->shaderProp,body->listed);Assign(&body->materialProp,body->listedMaterial);Tick("refresh");
}
template<class T> T ThisCall(unsigned a,NiGeometry* body,UInt32 slot){
 assert(a==0xA59D30&&(slot==3||slot==2)&&!body->dead);Tick("get-property");return slot==3?(T)body->listed:(T)body->listedMaterial;
}
void CdeclCall(unsigned a,NiGeometry* body){
 if(a==0xB5B0E0){
  assert(!body->dead);auto* shader=body->shaderProp;assert(shader==body->listed&&!shader->lastLight);
  while(!shader->illuminatingLights.Empty()){
   auto* light=shader->illuminatingLights.values.front();RemoveLight(shader,light);
   auto& geometries=light->geometries;auto pos=std::find(geometries.begin(),geometries.end(),body);
   if(pos!=geometries.end()){geometries.erase(pos);Drop(body);}
  }
  Tick("remove-lights");return;
 }
 assert(a==0xB57C60&&!body->dead);auto* original=body->listedMaterial;
 if(!original||original->m_controller||sharedMaterial)return;
 TempNiRefObject held(original);ThisCall(0x654640,body,original);
 materials.emplace_back(new NiMaterialProperty(*original));auto* fresh=materials.back().get();fresh->refs=0;fresh->m_uiRevID=5;
 if(!body->listedMaterial)ThisCall(0x439410,body,fresh);
 Tick("unique");
}
'''
checks = r'''
using namespace Drivables::HorseCoatMaterial;
const char* kOriginal="textures\\drivables\\hap_horse\\horse_body_d.dds";
void Init(){
 base.refID=99;sharedSet.refs=1;sharedShader.refs=1;foreignShader.refs=1;material.tag=foreignMaterial.tag=kVtbl_NiMaterialProperty;material.refs=foreignMaterial.refs=1;
 sharedSet.paths[0]=kOriginal;sharedSet.paths[1]="textures\\drivables\\hap_horse\\horse_body_n.dds";
 for(auto* t:{&dry,&normal,&dust,&wet,&wetNormal,&other})t->refs=1;
 dry.ddsPath1={kOriginal};dust.ddsPath1={"dust.dds"};wet.ddsPath1={"wet.dds"};
 dust.textureData=&dust;wet.textureData=&wet;
 sharedShader.textureSet=&sharedSet;Add(&sharedSet);
 Assign<NiTexture>(&sharedShader.storage[0][0],&dry);Assign<NiTexture>(&sharedShader.storage[1][0],&normal);Assign<NiTexture>(&sharedShader.storage[3][1],&other);
 for(unsigned i=0;i<N;i++){
  horses[i].refID=i+1;horses[i].baseForm=&base;horses[i].root=&roots[i];roots[i].body=&bodies[i];bodies[i].refs=roots[i].refs=1;
  Assign(&bodies[i].materialProp,&material);Assign(&bodies[i].listedMaterial,&material);
  Assign(&bodies[i].listed,&sharedShader);Assign(&bodies[i].shaderProp,&sharedShader);
 }
}
void Clean(){
 boundary={};Reset();assert(!s_busy&&!s_cancel&&!s_reset&&!s_active);
 for(auto& e:s_entries)assert(!e.refID&&!e.original&&!e.shader&&!e.material&&!e.originalMaterial);
 for(unsigned i=0;i<N;i++){
  horses[i].root=&roots[i];horses[i].actor=horses[i].reference=true;horses[i].deleted=false;
  Assign(&bodies[i].listed,&sharedShader);Assign(&bodies[i].shaderProp,&sharedShader);
  Assign(&bodies[i].listedMaterial,&material);Assign(&bodies[i].materialProp,&material);
  assert(roots[i].refs==1&&bodies[i].refs==1);
 }
 for(auto& s:shaders)assert(s->refs==0);for(auto& s:sets)assert(s->refs==0);for(auto& m:materials)assert(m->refs==0);
 assert(sharedShader.refs==1+2*N&&sharedSet.refs==2&&material.refs==1+2*N);
 assert(dry.refs==2&&normal.refs==2&&other.refs==2&&dust.refs==1&&wet.refs==1&&wetNormal.refs==1);
 assert(foreignShader.refs==1&&foreignMaterial.refs==1);
 sets.clear();shaders.clear();materials.clear();
}
void Reenter(){
 assert(s_busy);assert(!Apply(2,"dust.dds",nullptr,1));assert(Coat(2)==-1&&!Current(2)&&!Audit(2));
}
void ResetEveryBoundary(const std::function<void()>& setup,const std::function<void()>& action){
 setup();std::vector<std::string> observed;boundary=[&](const char* s){observed.emplace_back(s);};action();boundary={};Clean();
 for(size_t target=0;target<observed.size();target++){
  setup();size_t n=0;bool fired=false;
  boundary=[&](const char*){if(n++==target){fired=true;Reset();Reenter();}};
  action();boundary={};assert(fired);assert(!Current(1));Clean();
 }
 printf("reset/reentry: %zu native boundaries passed\n",observed.size());
}
int main(){
 Init();
 Light retiredLight;AttachLight(retiredLight,bodies[0]);
 assert(Apply(1,"dust.dds",nullptr,0));DestroyLight(retiredLight);
 Reset();Render(bodies[0]);Clean();
 Light originalLight;AttachLight(originalLight,bodies[0]);AttachLight(originalLight,bodies[1]);
 assert(Apply(1,"dust.dds",nullptr,0));
 assert(sharedShader.illuminatingLights.Empty()&&sharedShader.lastRenderPassState==0);
 assert(originalLight.geometries.size()==1&&originalLight.geometries[0]==&bodies[1]);
 Light privateLight;AttachLight(privateLight,bodies[0]);
 auto* suspended=bodies[0].shaderProp;
 assert(Apply(1,"wet.dds","wet_n.dds",1));
 assert(suspended->illuminatingLights.Empty()&&privateLight.geometries.empty());
 DestroyLight(originalLight);DestroyLight(privateLight);
 Light replacementLight;AttachLight(replacementLight,bodies[0]);
 Reset();assert(replacementLight.geometries.empty());DestroyLight(replacementLight);
 assert(bodies[0].shaderProp==&sharedShader&&sharedShader.lastRenderPassState==0);Render(bodies[0]);Render(bodies[1]);Clean();
 sharedShader.lastLight=&sharedShader;
 assert(!Apply(1,"dust.dds",nullptr,0)&&bodies[0].shaderProp==&sharedShader);
 sharedShader.lastLight=nullptr;Clean();
 boundary=[](const char* n){if(!strcmp(n,"remove-lights")){Assign(&bodies[0].listed,&foreignShader);Assign(&bodies[0].shaderProp,&foreignShader);}};
 assert(!Apply(1,"dust.dds",nullptr,0));boundary={};assert(bodies[0].shaderProp==&foreignShader);Clean();
 puts("coat lighting: reciprocal removal before detach, shared geometry, retired lights, repeated swaps, reset/restore, fenced refusal and foreign replacement passed");
 assert(Coat(1)==0&&!Current(1));assert(Apply(1,nullptr,nullptr,0)&&!Current(1));
 assert(Apply(1,"dust.dds",nullptr,0)&&Current(1)&&Audit(1)&&Coat(1)==0);
 assert(logs.size()>=3&&logs[logs.size()-3].find("texture switch-before")!=std::string::npos);
 assert(logs[logs.size()-2].find("requested=\"dust.dds\" loaded=\"dust.dds\"")!=std::string::npos);
 assert(bodies[0].shaderProp!=&sharedShader&&bodies[0].materialProp==&material);
 assert(bodies[1].shaderProp==&sharedShader&&bodies[2].shaderProp==&sharedShader);
 int loadCount=loads,cloneCount=clones;
 auto unchangedLogs=logs.size();
 assert(Apply(1,std::string("dust.dds").c_str(),nullptr,0));assert(loads==loadCount&&clones==cloneCount&&logs.size()==unchangedLogs);
 assert(Apply(1,"dust.dds",nullptr,.5f)&&Audit(1));auto* isolated=bodies[0].materialProp;
 assert(isolated!=&material&&fabs(isolated->glossiness-(92.16f+(180-92.16f)*.5f))<.0001f);
 assert(fabs(isolated->specularRGB[0]-.99997f*1.375f)<.00001f);
 unsigned revision=isolated->m_uiRevID;
 assert(Apply(1,"dust.dds",nullptr,.505f)&&isolated->m_uiRevID==revision);
 assert(Apply(1,"dust.dds",nullptr,1)&&isolated->glossiness==180&&Audit(1));
 assert(Apply(2,"wet.dds","wet_n.dds",1)&&Audit(2));
 assert(bodies[1].shaderProp!=bodies[0].shaderProp&&bodies[1].materialProp!=isolated);
 assert(bodies[2].shaderProp==&sharedShader&&material.glossiness==92.16f&&sharedSet.paths[0]==kOriginal);
 for(int i=0;i<8;i++)assert(Apply(1,i%2?"dust.dds":"wet.dds",i%2?nullptr:"wet_n.dds",i%2?0:.8f)&&Audit(1));
 assert(Apply(1,nullptr,nullptr,0)&&!Current(1)&&bodies[0].materialProp==&material);Clean();
 logs.clear();dust.ddsPath1={"unexpected-loaded.dds"};
 assert(Apply(1,"dust.dds",nullptr,0));
 assert(logs[logs.size()-2].find("requested=\"dust.dds\" loaded=\"unexpected-loaded.dds\"")!=std::string::npos);
 Clear(1);assert(logs[logs.size()-2].find("texture clear-before")!=std::string::npos);
 assert(logs.back().find("texture clear-after")!=std::string::npos);
 assert(logs.back().find(std::string("loaded=\"")+kOriginal+"\"")!=std::string::npos);
 auto clearedLogs=logs.size();Clear(1);assert(logs.size()==clearedLogs);
 dust.ddsPath1={"dust.dds"};Clean();
 const char* coats[]={"horse_body_d.dds","horse_body_black_d.dds","horse_body_gray_d.dds","horse_body_gray2_d.dds","horse_body_palomino_d.dds","horse_body_white_d.dds","horse_body_ghoul_d.dds","horse_body_ghoul2_d.dds","horse_body_ghoul3_d.dds"};
 const std::string sharedNormal=sharedSet.paths[1],ghoulNormal="textures\\drivables\\hap_horse\\horse_body_ghoul_n.dds";
 const char* ownNormals[]={"horse_body_ghoul_n.dds","horse_body_ghoul2_n.dds","horse_body_ghoul3_n.dds"};
 for(int i=0;i<9;i++){sharedSet.paths[0]=std::string("textures\\drivables\\hap_horse\\")+coats[i];sharedSet.paths[1]=i>=6?std::string("textures\\drivables\\hap_horse\\")+ownNormals[i-6]:sharedNormal;assert(Coat(1)==i);assert(Apply(1,"dust.dds",nullptr,0)&&Coat(1)==i);Clear(1);}
 sharedSet.paths[1]=sharedNormal;assert(Coat(1)<0);sharedSet.paths[0]=kOriginal;sharedSet.paths[1]=ghoulNormal;assert(Coat(1)<0);
 sharedSet.paths[1]=sharedNormal;
 sharedSet.paths[0]=kOriginal;Clean();
 assert(!Apply(1,"dust.dds",nullptr,std::numeric_limits<float>::quiet_NaN()));
 assert(!Apply(1,"dust.dds",nullptr,-1)&&!Apply(1,"dust.dds",nullptr,1.01f));
 assert(!Apply(1,"",nullptr,1)&&!Apply(1,std::string(260,'x').c_str(),nullptr,1));
 assert(!Apply(0,"dust.dds",nullptr,1)&&!Apply(999,"dust.dds",nullptr,1));
 horses[0].actor=false;assert(Coat(1)==-1&&!Apply(1,"dust.dds",nullptr,1));horses[0].actor=true;
 horses[0].reference=false;assert(Coat(1)==-1);horses[0].reference=true;horses[0].deleted=true;assert(Coat(1)==-1);horses[0].deleted=false;
 sharedShader.m_controller=&material;assert(!Apply(1,"dust.dds",nullptr,1));sharedShader.m_controller=nullptr;
 material.m_controller=&material;assert(!Apply(1,"dust.dds",nullptr,1));material.m_controller=nullptr;
 material.isExternalEmit=1;assert(!Apply(1,"dust.dds",nullptr,1));material.isExternalEmit=0;
 sharedShader.flags1=0;assert(!Apply(1,"wet.dds",nullptr,1));sharedShader.flags1=1;Clean();
 for(bool* failure:{&sharedClone,&missingTexture,&failSet,&failClone,&sharedMaterial}){
  *failure=true;assert(!Apply(1,"wet.dds","wet_n.dds",1));*failure=false;assert(!Current(1));Clean();
 }
 assert(Apply(1,"dust.dds",nullptr,0));auto* previous=bodies[0].shaderProp;
 missingTexture=true;assert(!Apply(1,"wet.dds","wet_n.dds",1));missingTexture=false;
 assert(bodies[0].shaderProp==previous&&Audit(1));Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));Assign(&bodies[0].listed,&foreignShader);Assign(&bodies[0].shaderProp,&foreignShader);
 Clear(1);assert(bodies[0].shaderProp==&foreignShader&&bodies[0].materialProp==&material);Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));Assign(&bodies[0].listedMaterial,&foreignMaterial);Assign(&bodies[0].materialProp,&foreignMaterial);
 Clear(1);assert(bodies[0].shaderProp==&sharedShader&&bodies[0].materialProp==&foreignMaterial);Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));auto* alien=sharedShader.Clone();Add(alien);
 Assign(&bodies[0].listed,alien);Assign(&bodies[0].shaderProp,alien);Drop(alien);
 assert(!Apply(1,"dust.dds",nullptr,0));assert(bodies[0].shaderProp==alien&&Find(1)->blocked);
 Clear(1);assert(!Apply(1,"dust.dds",nullptr,0)&&bodies[0].shaderProp==alien);
 Assign(&bodies[0].listed,&sharedShader);Assign(&bodies[0].shaderProp,&sharedShader);
 assert(!Apply(1,"dust.dds",nullptr,0));horses[0].root=&roots[2];
 assert(Apply(1,"dust.dds",nullptr,0)&&Audit(1));Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));auto* kept=bodies[0].shaderProp;
 Assign(&bodies[0].materialProp,&foreignMaterial);Clear(1);
 assert(bodies[0].materialProp==&foreignMaterial&&bodies[0].shaderProp==kept&&!Apply(1,"dust.dds",nullptr,0));Clean();
 boundary=[](const char* n){if(!strcmp(n,"detach-shader"))Assign(&bodies[0].listed,&foreignShader);};
 assert(!Apply(1,"wet.dds","wet_n.dds",1));boundary={};assert(bodies[0].shaderProp==&foreignShader&&Find(1)->blocked);Clean();
 boundary=[](const char* n){if(!strcmp(n,"detach-shader"))Assign(&bodies[0].materialProp,&foreignMaterial);};
 assert(!Apply(1,"wet.dds","wet_n.dds",1));boundary={};
 assert(bodies[0].materialProp==&foreignMaterial&&bodies[0].listed==&sharedShader&&bodies[0].shaderProp==&sharedShader);Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));sharedSet.paths[0]="mutated-at-same-address.dds";assert(!Audit(1)&&!Apply(1,"wet.dds","wet_n.dds",1));sharedSet.paths[0]=kOriginal;Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));auto* editedShader=bodies[0].shaderProp;
 editedShader->textureSet->paths[0]="mutated-private.dds";assert(!Audit(1)&&!Apply(1,"wet.dds","wet_n.dds",1));
 assert(bodies[0].shaderProp==editedShader&&editedShader->textureSet->paths[0]=="mutated-private.dds"&&bodies[0].materialProp==&material);
 Clear(1);assert(bodies[0].shaderProp==editedShader&&!Apply(1,"dust.dds",nullptr,0));Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));auto* editedMaterial=bodies[0].materialProp;
 editedMaterial->glossiness=45;Clear(1);
 assert(bodies[0].materialProp==editedMaterial&&editedMaterial->glossiness==45&&bodies[0].shaderProp==&sharedShader&&!Apply(1,"dust.dds",nullptr,0));Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));editedMaterial=bodies[0].materialProp;
 editedMaterial->m_controller=&material;Clear(1);assert(bodies[0].materialProp==editedMaterial&&bodies[0].shaderProp==&sharedShader);Clean();
 boundary=[](const char* n){if(!strcmp(n,"unique"))bodies[0].listedMaterial->glossiness=42;};
 assert(!Apply(1,"wet.dds","wet_n.dds",1));boundary={};
 assert(bodies[0].shaderProp==&sharedShader&&bodies[0].materialProp->glossiness==42);Clean();
 boundary=[](const char* n){if(!strcmp(n,"load"))sharedSet.paths[0]="changed-during-load";};assert(!Apply(1,"wet.dds","wet_n.dds",1));boundary={};sharedSet.paths[0]=kOriginal;Clean();
 boundary=[](const char* n){if(!strcmp(n,"load"))Assign<NiTexture>(&shaders.back()->srcTextures[3][0],&other);};assert(!Apply(1,"wet.dds","wet_n.dds",1));Clean();
 assert(Apply(1,"wet.dds","wet_n.dds",1));horses[0].root=&roots[2];assert(!Current(1)&&Coat(1)==-1);Clear(1);assert(bodies[2].shaderProp==&sharedShader);Clean();
 for(const char* at:{"clone","create-set","set-filename","load","attach-shader","unique","refresh"}){
  boundary=[&](const char* n){if(!strcmp(n,at))horses[0].root=&roots[2];};Apply(1,"wet.dds","wet_n.dds",1);boundary={};
  assert(!Current(1)&&bodies[2].shaderProp==&sharedShader&&bodies[2].materialProp==&material);Clean();
 }
 ResetEveryBoundary([](){},[](){Apply(1,"wet.dds","wet_n.dds",1);});
 ResetEveryBoundary([](){assert(Apply(1,"dust.dds",nullptr,0));},[](){Apply(1,"wet.dds","wet_n.dds",1);});
 ResetEveryBoundary([](){assert(Apply(1,"wet.dds","wet_n.dds",1));},[](){Apply(1,"wet.dds","wet_n.dds",.4f);});
	ResetEveryBoundary([](){assert(Apply(1,"wet.dds","wet_n.dds",1));},[](){Clear(1);});
 assert(Apply(1,"dust.dds",nullptr,0)&&Apply(2,"dust.dds",nullptr,0));
 boundary=[](const char* n){if(!strcmp(n,"detach-shader")){Clear(1);Clear(2);Reenter();}};Clear(2);boundary={};assert(!Current(1)&&!Current(2));Clean();
 for(unsigned i=1;i<=64;i++)assert(Apply(i,"dust.dds",nullptr,0));
 assert(!Apply(65,"dust.dds",nullptr,0)&&bodies[64].shaderProp==&sharedShader);Clean();
 puts("coat material: all nine coats, two-horse/template isolation, refcounts, private normals, thresholded sheen, live switching, 64-slot bound, input rejection, rollback, source/content mutation, independent foreign slots and replaced roots passed");
}
'''
with TemporaryDirectory(prefix="horse-coat-material-") as tmp:
    cpp, exe = Path(tmp) / "material.cpp", Path(tmp) / "material"
    cpp.write_text(f'#include "{ROOT}/drivables/HorseCoatBuildPolicy.h"\n' + fixture + source + checks)
    subprocess.run(["g++", "-std=c++17", "-O1", "-g", "-fsanitize=address,undefined",
                    "-fno-omit-frame-pointer", str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
