"""Exercise the shared eligibility registry and preview-to-loader ownership handoff."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

source = (Path(__file__).resolve().parents[1] / 'drivables/CarCrush.cpp').read_text()
def function(signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]
fixture = r'''
#include <cassert>
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include <string_view>
#include <strings.h>
#include <vector>
#define _strnicmp strncasecmp
using UInt32=unsigned;
struct TESForm { const char* path="Meshes/Clutter/Cars/Car01.NIF";const char* GetModelPath(){return path;} };
struct NiNode {} root,other;
struct TESObjectREFR {
 UInt32 refID=19;TESForm* baseForm=nullptr;NiNode* root=nullptr;bool actor=false,deleted=false,disabled=false;
 bool IsActor(){return actor;}bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}NiNode* GetRefNiNode(){return root;}
} ref;
using NiTriBasedGeomData=int;
struct Geometry { int data=0;int* GetStripsData(){return &data;}int* GetShapeData(){return &data;} } geometry;
struct Shape {Geometry* geometryData=&geometry;} shape;
struct View {struct{const char* name="body";unsigned numStrips=0;}header;};
namespace CarCrushCollisionMesh { struct Asset {std::vector<int>bodies{1};}; }
struct Asset {bool rejected=false;std::string model="clutter\\cars\\car01.nif",loadModel="donor",loadMarker="digest";std::vector<View> shapes{1};CarCrushCollisionMesh::Asset collision;} ;
std::vector<Asset>s_assets{1};bool s_ready=true,s_busy=false,s_reset=false;
bool occupied=false,pressed=false,claiming=false,drivable=false,missing=false,mismatch=false;
struct State {unsigned id=19;} s_states[1];
unsigned releases=0;std::function<void()> callback;
TESObjectREFR* live=&ref;
bool RideVehicleRidden(unsigned){return occupied;}bool IsCrushed(unsigned){return pressed;}bool IsClaiming(unsigned){return claiming;}
TESObjectREFR* Resolve(unsigned){return live;}
void Release(State& s){s={0};++releases;if(callback)callback();}
struct BusyGuard {~BusyGuard(){s_busy=false;}};
namespace OneBody {unsigned ProfileFormForRef(TESObjectREFR*){return drivable;}}
namespace VehicleGlass {unsigned BitForShape(const char*){return 0;}}
Shape* FindShape(NiNode*,const View&){return missing?nullptr:&shape;}
bool Mismatch(int* data,const View&,bool){return !data||mismatch;}
'''
checks = r'''
int main(){
 TESForm base;ref.baseForm=&base;ref.root=&root;
 assert(Loadable(&ref));const char* path=nullptr;const char* marker=nullptr;
 assert(ReleaseForLoading(19,&path,&marker)==&s_assets[0].collision&&releases==1&&!s_busy);
 assert(std::string(path)=="donor"&&std::string(marker)=="digest");
 base.path="clutter\\cars\\car01.nif";assert(Loadable(&ref));
 base.path="clutter/cars/car02.nif";assert(!Loadable(&ref));base.path="clutter/cars/car01.nif";
 for(auto flag:{&ref.actor,&ref.deleted,&ref.disabled,&occupied,&pressed,&claiming,&s_assets[0].rejected}){*flag=true;assert(!Loadable(&ref));*flag=false;}
 s_ready=false;assert(!Loadable(&ref));s_ready=true;assert(!Loadable(nullptr));
 for(unsigned mode=0;mode<4;++mode){
  s_states[0].id=19;s_reset=false;live=&ref;ref.root=&root;
  callback=[&]{assert(s_busy&&!ReleaseForLoading(19,&path,&marker));switch(mode){case 0:s_reset=true;break;case 1:live=nullptr;break;case 2:ref.root=&other;break;case 3:s_states[0].id=19;break;}};
  assert(!ReleaseForLoading(19,&path,&marker)&&!s_busy);
 }
 callback={};s_reset=false;live=&ref;ref.root=&root;s_states[0].id=0;
 missing=true;assert(!ReleaseForLoading(19,&path,&marker));drivable=true;assert(ReleaseForLoading(19,&path,&marker));
 missing=false;mismatch=true;assert(!ReleaseForLoading(19,&path,&marker));mismatch=false;
 s_assets[0].collision.bodies.clear();assert(!ReleaseForLoading(19,&path,&marker));
 puts("PASS: shared normalized model list, occupied/crushed/deleted refusal, preview retirement, recursive entry, reset/root/lifetime handoff and incompatible mesh refusal");
}
'''
with TemporaryDirectory() as tmp:
    cpp=Path(tmp)/'handoff.cpp';exe=Path(tmp)/'handoff'
    cpp.write_text(fixture+function('static Asset* AssetFor(')+function('bool Loadable(')+function('const CarCrushCollisionMesh::Asset* ReleaseForLoading(')+checks)
    subprocess.run(['g++','-std=c++20','-O1','-g','-fsanitize=address,undefined',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
