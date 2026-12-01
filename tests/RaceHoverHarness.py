"""Exercise independent projected car labels through native UI/LOS boundary adapters."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess
import xml.etree.ElementTree as ET

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/Racing.cpp').read_text()
a=source.index('static void UpdateHoverFade(');b=source.index('static void UpdateSpeech(',a)
production=source[a:b]
fade_state=source[source.index('\tstruct HoverFade '):source.index('\n\tstatic float s_hoverReportWait')]
fixture=r'''
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cstdint>
#include <string>
#include <algorithm>
using UInt32=std::uint32_t;using UInt8=unsigned char;
constexpr unsigned kEntrants=8;
struct NiVector3 {float x=0,y=0,z=0;};
struct NiNode {struct {NiVector3 translate;} m_transformWorld;};
struct TESObjectREFR {UInt32 refID=0;NiNode* node=nullptr;NiNode* GetRefNiNode(){return node;}};
struct PlayerCharacter : TESObjectREFR {static PlayerCharacter* GetSingleton();};
PlayerCharacter player;PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
unsigned filters=0;
UInt32 VehicleFilterInfo(TESObjectREFR* actor,UInt8 layer){assert(actor==&player && layer==37);++filters;return 0x12340000|layer;}
struct Tile {bool visible=false;float x=0,y=0,alpha=0;std::string name;};
Tile rootTile,groupTile,labels[8];
struct HUDMainMenu {Tile* tile=&rootTile;static HUDMainMenu* Get();};
HUDMainMenu hud;HUDMainMenu* HUDMainMenu::Get(){return &hud;}
bool tilePresent=true,labelPresent[8],active=true,camera=true,rayHit[8],rayComplete[8],projected=true;
unsigned picks=0,strings=0,projections=0,carPicks[8];
float s_hoverReportWait=0;unsigned s_hoverReports=0;UInt32 s_hoverFilter=0;
TESObjectREFR* targets[8];
NiVector3 screens[8],worldResults[8],rayEnds[8];
struct Racer {UInt32 vehicle=0,driver=0;const char* name="";bool remote=false,returning=false;};
unsigned s_entrants=8;Racer s_racers[8];TESObjectREFR cars[8];NiNode nodes[8];
float s_hoverPoll=0;
bool s_projectionAttempted=false;
using ProjectScreen=bool(*)(const NiVector3*,NiVector3&,int);
ProjectScreen s_projectScreen=nullptr;
bool Project(const NiVector3* world,NiVector3& out,int mode){
 assert(mode==2);++projections;
 for(unsigned i=0;i<8;++i)if(world->x==nodes[i].m_transformWorld.translate.x){
  worldResults[i]=*world;out=screens[i];
  if(world->z-nodes[i].m_transformWorld.translate.z>100)out.y-=.025f;
  return projected && out.z>=0 && out.x>=0 && out.x<=1 && out.y>=0 && out.y<=1;
 }
 assert(false);return false;
}
using HMODULE=void*;
HMODULE GetModuleHandleA(const char* s){assert(!strcmp(s,"johnnyguitar.dll"));return (void*)1;}
ProjectScreen GetProcAddress(HMODULE h,const char* s){assert(h && !strcmp(s,"JG_WorldToScreen"));return Project;}
template<class... A>void Log(const char*,A...){}
bool Active(){return active;}
float Clamp(float x,float lo,float hi){return std::fmax(lo,std::fmin(x,hi));}
Tile* TileChild(Tile* parent,const char* name){
 if(parent==&rootTile){assert(!strcmp(name,"drvRaceNames"));return tilePresent?&groupTile:nullptr;}
 assert(parent==&groupTile && !strncmp(name,"drvRaceHover",12));
 unsigned i=name[12]-'0';assert(i>0 && i<8 && !name[13]);return labelPresent[i]?&labels[i]:nullptr;
}
void TileFloat(UInt8* raw,const char* name,float v){
 Tile& label=*(Tile*)raw;
 if(!strcmp(name,"visible"))label.visible=v!=0;
 else if(!strcmp(name,"_raceX"))label.x=v;
 else if(!strcmp(name,"_raceY"))label.y=v;
 else if(!strcmp(name,"alpha")){assert(v>=0 && v<=255);label.alpha=v;}
 else assert(false);
}
void TileString(UInt8* raw,const char* name,const char* value){assert(!strcmp(name,"string"));++strings;((Tile*)raw)->name=value;}
TESObjectREFR* Ref(UInt32 id){for(auto& car:cars)if(car.refID==id)return &car;return nullptr;}
bool CameraAimRay(NiVector3& origin,NiVector3& dir){origin={1,2,3};dir={0,1,0};return camera;}
bool ProbeRay(float x,float y,float z,float ex,float ey,float ez,UInt32 filter,float* fraction,UInt32*,TESObjectREFR** owner,int*,UInt8**,NiVector3*,bool skip,bool* complete){
 assert(x==1 && y==2 && z==3 && filter==0x12340025 && !skip && fraction && complete);
 for(unsigned i=1;i<8;++i)if(ex==nodes[i].m_transformWorld.translate.x){
  ++picks;++carPicks[i];rayEnds[i]={ex,ey,ez};*owner=targets[i];*complete=rayComplete[i];
  *fraction=rayHit[i]?.5f:1;return rayHit[i];
 }
 assert(false);return false;
}
'''
tests=r'''
void waitFrames(unsigned count,float dt=.01f){for(unsigned i=0;i<count;++i)HoverName(true,dt);}
void poll(){s_hoverPoll=0;HoverName(true,0);}
void freshLook(){HoverName(false,0);HoverName(true,0);waitFrames(50);}
void allHidden(){for(unsigned i=1;i<8;++i)assert(!labels[i].visible && labels[i].alpha==0);}
int main(){
 for(unsigned i=0;i<8;++i){
  s_racers[i]={100+i,200+i,i==7?"Chet":"Easy Pete"};cars[i].refID=100+i;cars[i].node=&nodes[i];
  nodes[i].m_transformWorld.translate={100.f+i,200,300};screens[i]={.9f,.9f,0};labelPresent[i]=rayComplete[i]=true;
 }
 screens[7]={.52f,.52f,0};HoverName(true,0);waitFrames(19);
 assert(!labels[7].visible && labels[7].alpha==0 && strings==0);
 waitFrames(2);assert(labels[7].visible && labels[7].alpha>0 && labels[7].alpha<255);
 float alpha=labels[7].alpha;waitFrames(7);assert(labels[7].alpha>alpha);waitFrames(15);assert(labels[7].alpha==255);
 assert(labels[7].name=="Chet" && labels[7].x==.52f && labels[7].y==.52f-.025f && worldResults[7].z==470 && strings==1);
 assert(rayEnds[7].x==107 && rayEnds[7].y==200 && rayEnds[7].z==470);
 nodes[7].m_transformWorld.translate.z+=10;unsigned p=picks,calls=projections;
 HoverName(true,0);assert(worldResults[7].z==480 && picks==p && strings==1 && projections==calls+1);
 //a second car appears without stealing the first car's label or resetting its lifetime.
 screens[1]={.47f,.52f,0};poll();waitFrames(19);assert(!labels[1].visible && labels[7].alpha==255);
 waitFrames(2);assert(labels[1].visible && labels[1].alpha<255 && labels[7].alpha==255);
 waitFrames(135);assert(labels[7].alpha==255 && labels[1].alpha==255);
 waitFrames(10);assert(labels[7].alpha>0 && labels[7].alpha<255 && labels[1].alpha==255);
 waitFrames(24);assert(!labels[7].visible && labels[1].visible);
 waitFrames(60);allHidden();unsigned oldStrings=strings;waitFrames(500);allHidden();assert(strings==oldStrings);
 //looking away rearms just that car, even while another remains suppressed.
 screens[7]={.9f,.9f,0};poll();waitFrames(10);screens[7]={.52f,.52f,0};poll();
 waitFrames(19);allHidden();waitFrames(2);assert(labels[7].visible && !labels[1].visible);
 waitFrames(20);screens[7]={.9f,.9f,0};poll();waitFrames(1);
 assert(labels[7].visible && labels[7].alpha<255);waitFrames(30);allHidden();
 //all seven labels have separate anchors, names and sightlines; the player is excluded.
 for(unsigned i=0;i<8;++i)screens[i]={.45f+.01f*i,.52f,0};
 freshLook();for(unsigned i=1;i<8;++i){assert(labels[i].visible && labels[i].x==screens[i].x && labels[i].name==s_racers[i].name);}
 assert(!labels[0].visible && carPicks[0]==0);
 p=picks;unsigned f=filters;s_hoverPoll=1.f/15;waitFrames(60,1.f/60);
 assert(picks-p<=7*15 && picks-p>=7*12 && filters-f<=(unsigned)15 && (picks-p)==7*(filters-f));
 //one obstructed or unavailable ray cannot hide the other labels.
 rayHit[1]=true;targets[1]=&cars[2];poll();assert(!labels[1].visible && labels[7].visible);
 rayHit[2]=true;targets[2]=nullptr;poll();assert(!labels[2].visible && labels[7].visible);
 rayComplete[3]=false;poll();assert(!labels[3].visible && labels[7].visible);
 targets[1]=&cars[1];freshLook();assert(labels[1].visible && !labels[2].visible && !labels[3].visible && labels[7].visible);
 TESObjectREFR driver;driver.refID=201;targets[1]=&driver;freshLook();assert(labels[1].visible);
 for(unsigned i=1;i<8;++i){rayHit[i]=false;rayComplete[i]=true;targets[i]=nullptr;}
 //missing HUD children are isolated; their recreated tile gets a fresh dwell.
 labelPresent[3]=false;freshLook();assert(labels[1].visible && !s_hoverLabels[2].vehicle);
 labels[3]={};labelPresent[3]=true;poll();waitFrames(19);assert(!labels[3].visible && labels[1].visible);
 waitFrames(21);assert(labels[3].visible);
 //reusing a racer slot cannot transfer the previous car's label or focus age.
 cars[1].refID=s_racers[1].vehicle=501;s_racers[1].name="Boone";HoverName(true,0);assert(!labels[1].visible && labels[7].visible);
 waitFrames(19);assert(!labels[1].visible);waitFrames(21);assert(labels[1].visible && labels[1].name=="Boone");
 //unused slots hide immediately without defeating the 15 Hz poll limit.
 s_entrants=2;HoverName(true,0);for(unsigned i=2;i<8;++i)assert(!labels[i].visible);
 p=picks;f=filters;s_hoverPoll=1.f/15;waitFrames(60,1.f/60);assert(picks-p<=15 && picks-p==filters-f);
 s_entrants=8;
 for(unsigned i=2;i<8;++i)screens[i]={.9f,.9f,0};
 freshLook();assert(labels[1].visible);
 projected=false;HoverName(true,.01f);allHidden();projected=true;
 screens[1].x=NAN;freshLook();allHidden();screens[1].x=1.1f;freshLook();allHidden();
 screens[1]={.5f,.5f,-1};freshLook();allHidden();screens[1]={.5f,.5f,0};
 cars[1].node=nullptr;freshLook();allHidden();cars[1].node=&nodes[1];
 s_racers[1].remote=true;freshLook();allHidden();s_racers[1].remote=false;
 s_racers[1].returning=true;freshLook();allHidden();s_racers[1].returning=false;
 nodes[1].m_transformWorld.translate.y=21000;freshLook();allHidden();
 nodes[1].m_transformWorld.translate.y=NAN;freshLook();allHidden();nodes[1].m_transformWorld.translate.y=200;
 screens[1]={.64f,.5f,0};freshLook();allHidden();screens[1]={.5f,.32f,0};freshLook();allHidden();
 screens[1]={.55f,.38f,0};freshLook();assert(labels[1].visible);
 s_racers[1].remote=true;HoverName(true,.001f);allHidden();s_racers[1].remote=false;
 freshLook();assert(labels[1].visible);p=picks;HoverName(false,.1f);allHidden();assert(picks==p);
 active=false;HoverName(true,.1f);allHidden();assert(picks==p);
 active=true;camera=false;freshLook();allHidden();assert(picks==p);camera=true;
 tilePresent=false;HoverName(true,.1f);for(auto& h:s_hoverLabels)assert(!h.vehicle && !h.fade.focus);assert(picks==p);
 tilePresent=true;hud.tile=nullptr;HoverName(true,.1f);assert(picks==p);hud.tile=&rootTile;
 //brief glances do not add together; fade timing is stable at different frame rates.
 for(float dt:{1.0f/30,1.0f/60,1.0f/144}){
  HoverFade fade;UpdateHoverFade(fade,100,0);float elapsed=0;
  while(elapsed+dt<.18f){UpdateHoverFade(fade,100,dt);elapsed+=dt;assert(fade.alpha==0);}
  UpdateHoverFade(fade,0,0);UpdateHoverFade(fade,100,0);assert(fade.dwell==0 && !fade.shown);elapsed=0;
  while(elapsed<.5f){UpdateHoverFade(fade,100,dt);elapsed+=dt;}assert(fade.alpha==1);
  while(elapsed<2.35f){UpdateHoverFade(fade,100,dt);elapsed+=dt;}assert(fade.alpha==0 && !fade.shown);
  for(unsigned i=0;i<600;++i)UpdateHoverFade(fade,100,dt);assert(!fade.shown);
 }
 puts("PASS seven simultaneous independent labels, per-car dwell/fade/expiry/rearm, isolated LOS and HUD failures, slot reuse, reduced fields, bounded ray cadence, 30/60/144 Hz timing, projection/menu/unload cases");
}
'''
with TemporaryDirectory(prefix='race-hover-') as tmp:
    cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test'
    cpp.write_text(fixture+fade_state+production+tests)
    subprocess.run(['g++','-std=c++17','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
xml=(root/'mod/menus/prefabs/Drivables/DrivablesDashboard.xml').read_text()
xml=re.sub(r'&(?!amp;|lt;|gt;|quot;|apos;)[A-Za-z_][A-Za-z_0-9]*;', '1',xml)
tree=ET.fromstring('<root>'+xml+'</root>')
groups=tree.findall('.//rect[@name="drvRaceNames"]');assert len(groups)==1
group=groups[0];assert group.find('locus').text.strip()=='1'
assert len(group.findall('text'))==7
for name in re.findall(r'"(drvRaceHover\d+)"',fade_state):
    labels=group.findall(f'text[@name="{name}"]');assert len(labels)==1
    label=labels[0];assert label.find('visible').text.strip()=='0'
    assert label.find('_raceX') is not None and label.find('_raceY') is not None
    assert float(label.find('zoom').text)==85
assert not tree.findall('.//text[@name="drvRaceHover"]')
print('PASS HUD XML fragment, seven hidden text tiles with screen anchors and 85-percent text zoom')
