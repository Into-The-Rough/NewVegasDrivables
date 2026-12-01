"""Exercise the production draw body with missing/reset textures and invalid projections."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/HordePickups.cpp').read_text()
source=source[source.index('\tvoid Draw('):source.rindex('\n}')]
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>
#include "third_party/imgui/imgui.h"
#include "drivables/GameTextures.h"
#include "drivables/HordePickupPolicy.h"
using namespace Drivables::HordePickupPolicy;
using namespace Drivables;
struct NiVector3{float x,y,z;};
struct View{Slot slots[Count];float boost=0;} s_view;
int s_lock=0;
void AcquireSRWLockShared(int* p){assert(!*p);*p=1;}
void ReleaseSRWLockShared(int* p){assert(*p);*p=0;}
const char* kNames[]={"REPAIR","SPEED BOOST","WIPEOUT","CRYO","PYRO"};
std::vector<ImTextureID> images;
std::vector<ImU32> colors;
std::vector<std::string> labels,paths;
unsigned generation=100;bool available=true;
namespace Drivables::GameTextures {
 Texture Get(const char* path){assert(!s_lock);paths.emplace_back(path);
  unsigned i=std::strstr(path,"repair")?1:std::strstr(path,"boost")?2:std::strstr(path,"wipeout")?3:std::strstr(path,"cryo")?4:5;
  return available?Texture{generation+i,256,256}:Texture{};
 }
}
namespace ImGui{void MemFree(void* p){std::free(p);}}
ImDrawList::ImDrawList(ImDrawListSharedData*) {}
ImDrawList::~ImDrawList() {}
void ImDrawListSplitter::ClearFreeMemory(){assert(_Channels.empty());}
void ImDrawList::AddImage(ImTextureRef texture,const ImVec2& lo,const ImVec2& hi,
 const ImVec2& uv0,const ImVec2& uv1,ImU32 color){
 assert(!s_lock && texture.GetTexID());assert(std::isfinite(lo.x)&&std::isfinite(lo.y));
 assert(std::fabs(hi.x-lo.x-64)<.001f && std::fabs(hi.y-lo.y-64)<.001f);
 assert(uv0.x==0&&uv0.y==0&&uv1.x==1&&uv1.y==1);
 images.push_back(texture.GetTexID());colors.push_back(color);
}
namespace Drivables::ThermalView{bool WorldToScreen(const NiVector3& p,float* x,float* y){assert(!s_lock);*x=p.x;*y=p.y;return p.z>=0;}}
namespace Drivables::MenuDraw{struct Canvas{float scale;};}
namespace GameFonts{constexpr int kLarge=1;}
namespace Drivables::NativeUI{enum class Align{Centre};void Text(ImDrawList*,const MenuDraw::Canvas&,int,float,float,float,ImU32,const char* text,Align){assert(!s_lock);labels.emplace_back(text);}}
template<size_t N,typename... A>int sprintf_s(char(&s)[N],const char* fmt,A...args){return std::snprintf(s,N,fmt,args...);}
'''
tests=r'''
void Clear(){images.clear();colors.clear();labels.clear();paths.clear();}
int main(){
 ImDrawList list(nullptr);auto draw=&list;
 for(auto& slot:s_view.slots){slot.live=true;slot.at={.5f,.5f,0};}
 Draw(draw,{1920,960});assert(images.size()==15&&labels.size()==5&&paths.size()==5);
 assert(paths[0]=="interface\\drivables\\horde\\repair.dds");
 assert(paths[1]=="interface\\drivables\\horde\\boost.dds");
 assert(paths[2]=="interface\\drivables\\horde\\wipeout.dds");
 assert(colors[2]==IM_COL32(95,255,125,255));
 assert(colors[5]==IM_COL32(70,200,255,255));
 assert(colors[8]==IM_COL32(255,170,45,255));
 assert(colors[11]==IM_COL32(195,165,255,255));assert(colors[14]==IM_COL32(255,80,65,255));
 assert(paths[3].find("cryo.dds")!=std::string::npos&&paths[4].find("pyro.dds")!=std::string::npos);
 for(unsigned i=0;i<15;++i)assert(images[i]==101+i/3);
 Clear();available=false;Draw(draw,{1920,960});assert(images.empty()&&labels.size()==5);
 Clear();available=true;generation=200;Draw(draw,{1920,960});assert(images[0]==201&&images[8]==203);
 Clear();s_view.slots[0].at.x=std::numeric_limits<float>::quiet_NaN();
 s_view.slots[1].at.x=1.5f;s_view.slots[2].at.z=-1;s_view.slots[3].live=s_view.slots[4].live=false;
 Draw(draw,{1920,960});assert(images.empty()&&labels.empty()&&paths.empty());
 s_view.boost=4;Draw(draw,{1920,960});assert(labels.size()==1&&labels[0]=="SPEED BOOST  4.0s");
 Clear();Draw(nullptr,{1920,960});Draw(draw,{0,960});Draw(draw,{1920,0});Draw(draw,{1920,std::numeric_limits<float>::quiet_NaN()});
 assert(images.empty()&&labels.empty()&&paths.empty()&&!s_lock);
 puts("horde draw: icon mapping, usage colours, bounded draws, missing/reset textures, projection rejection, display guards and unlocked submission passed");
}
'''
with TemporaryDirectory(prefix='horde-draw-') as tmp:
    cpp=Path(tmp)/'draw.cpp';cpp.write_text(fixture+source+tests);exe=Path(tmp)/'draw'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
