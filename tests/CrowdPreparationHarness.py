"""Exercise production crowd loading, clone budgets and cancellation with engine ownership stubs."""
from pathlib import Path
import re
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


figures = (ROOT / 'drivables/CrowdFigures.cpp').read_text()
sprites = (ROOT / 'drivables/CrowdSprites.cpp').read_text()
race = (ROOT / 'drivables/RaceCrowd.cpp').read_text()
prefix = figures[figures.index('namespace Drivables::CrowdFigures'):figures.index('\tstatic void AddRef')]
prefix = re.sub(r'constexpr UInt32 (kUnloadFile|kClone)', r'const uintptr_t \1', prefix)
for address, callback in [('0x445300', 'Unload'), ('0xA5D680', 'Clone'), ('0xAA13E0', 'Allocate'), ('0xA5ECB0', 'Construct'), ('0xA59C60', 'UpdateNodeStub')]:
    prefix = prefix.replace(address, f'(uintptr_t)&{callback}')
source = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <new>
#include <string>
#include <vector>
#define __thiscall
#define __cdecl
using UInt32=uint32_t;using UInt8=uint8_t;using LONG=int32_t;
static unsigned loadCalls=0,cloneCalls=0,allocated=0,freed=0;
static int cache[16]{};
static bool loaderReady=true,missingNode=false,missingBone=false,failClone=false;
static std::function<void()> onLoad,onClone;
static LONG InterlockedIncrement(volatile LONG* n){return ++*n;}
static LONG InterlockedDecrement(volatile LONG* n){return --*n;}
static void Log(const char*,...){}
struct NiVector3 {float x=0,y=0,z=0;};
struct NiMatrix33 {float cr[3][3]{{1,0,0},{0,1,0},{0,0,1}};};
struct NiTransform {NiMatrix33 rotate;NiVector3 translate;float scale=1;};
struct NiUpdateData {};
struct NiFixedString {std::string text;static NiFixedString Intern(const char* s){return {s};}};
struct NiNode;
struct NiRefObject {LONG m_uiRefCount=0;virtual void Free()=0;virtual ~NiRefObject()=default;};
static void Retain(NiRefObject* p){++p->m_uiRefCount;}
static void Drop(NiRefObject* p){assert(p->m_uiRefCount>0);if(!--p->m_uiRefCount)p->Free();}
struct NiAVObject:NiRefObject {
 enum {kNiFlag_Hidden=1,kNiFlag_IgnoreFade=2};
 NiNode* m_parent=nullptr;UInt32 m_flags=0;NiTransform m_transformLocal;
 virtual NiNode* GetNiNode(){return nullptr;}
 NiAVObject* GetObjectByName(NiFixedString*){return missingBone?nullptr:this;}
};
struct NiNode:NiAVObject {
 std::vector<NiAVObject*> children;
 NiNode(){++allocated;} ~NiNode(){++freed;}
 NiNode* GetNiNode() override{return this;}
 void AddObject(NiAVObject* p,bool){assert(!p->m_parent);Retain(p);p->m_parent=this;children.push_back(p);}
 void RemoveObject(NiAVObject* p){auto i=std::find(children.begin(),children.end(),p);assert(i!=children.end());children.erase(i);p->m_parent=nullptr;Drop(p);}
 void Free() override{while(!children.empty())RemoveObject(children.back());this->~NiNode();std::free(this);}
};
static NiNode* NewNode(){return new(std::malloc(sizeof(NiNode))) NiNode;}
static unsigned Index(const char* path){unsigned n=99;assert(std::sscanf(path,"meshes\\drivables\\crowd\\figure_%u.nif",&n)==1&&n<16);return n;}
struct ModelLoader {
 static ModelLoader* GetSingleton(){static ModelLoader loader;return loaderReady?&loader:nullptr;}
 NiNode* LoadModel(const char* path,UInt32 base,bool flag,bool flag2,bool noHold){
  assert(base==0&&flag&&!flag2&&!noHold);++loadCalls;++cache[Index(path)];if(onLoad)onLoad();return missingNode?nullptr:NewNode();
 }
};
static void Unload(void*,const char* path,UInt8 remove,int count){assert(remove==1&&count==1);assert(cache[Index(path)]==1);--cache[Index(path)];}
static NiAVObject* Clone(NiAVObject*){++cloneCalls;if(onClone)onClone();return failClone?nullptr:NewNode();}
static void* Allocate(UInt32 bytes){assert(bytes>=sizeof(NiNode));return std::malloc(bytes);}
static NiNode* Construct(void* p,int n){assert(n==0);return new(p)NiNode;}
static void UpdateNodeStub(NiAVObject*,NiUpdateData*){}
static int fopen_s(FILE** out,const char* path,const char* mode){std::string p=path;std::replace(p.begin(),p.end(),'\\','/');*out=std::fopen(p.c_str(),mode);return *out?0:1;}
'''
source += f'#include "{ROOT / "drivables/CrowdFigures.h"}"\n' + prefix
for name in ['static void AddRef(', 'static void ReleaseRef(', 'static void UpdateNode(', 'static void Path(', 'static bool MapBones(', 'static void FromMatrix(', 'static bool ReadTracks(', 'static bool Load(', 'bool Prepare(', 'bool Attach(', 'int Acquire(', 'void Release(', 'void Clear(']:
    source += function(figures, name) + '\n'
source += r'''
}
namespace SpriteFixture {
constexpr unsigned kSheets=5;
static unsigned s_prepared=0,cold=0,warm=0;
static int fail=-1;
struct SheetType {unsigned id;bool loaded=false;bool Prepare(){if(!loaded){++cold;if((int)id==fail)return false;loaded=true;}else ++warm;return true;}bool Attach(NiNode* p){return p&&Prepare();}void Clear(){loaded=false;}};
static SheetType sheets[5]{{0},{1},{2},{3},{4}},s_shadow{5};
static SheetType* s_sheets[5]{&sheets[0],&sheets[1],&sheets[2],&sheets[3],&sheets[4]};
static SheetType& Sheet(unsigned i){return sheets[i];}
'''
source += function(sprites, 'bool Prepare(') + function(sprites, 'bool Attach(') + function(sprites, 'void Clear(') + '\n}\n'
source += r'''
static void Clean(){for(int n:cache)assert(n==0);assert(allocated==freed);}
int main(){
 using namespace Drivables::CrowdFigures;
 assert(!Attach(nullptr)&&loadCalls==0);
 auto parent=NewNode();Retain(parent);
 loaderReady=false;assert(!Attach(parent)&&loadCalls==0);loaderReady=true;
 assert(!Attach(parent)&&loadCalls==0&&s_tracksRead);
 unsigned figures=s_figureCount;assert(figures==12);
 for(unsigned i=0;i<figures;++i){unsigned before=loadCalls;bool done=Attach(parent);assert(loadCalls==before+1);assert(done==(i+1==figures));}
 unsigned before=loadCalls;assert(Attach(parent)&&loadCalls==before);
 unsigned clones=cloneCalls;
 for(unsigned i=0;i<160;++i){int slot=Acquire(0);assert((slot>=0)==(i<kNewSlotsPerFrame));}
 assert(cloneCalls==clones+kNewSlotsPerFrame);
 Release(0);assert(Acquire(0)==0&&cloneCalls==clones+kNewSlotsPerFrame);
 assert(Attach(parent));failClone=true;clones=cloneCalls;
 for(unsigned i=0;i<100;++i)assert(Acquire(1)==-1);
 assert(cloneCalls==clones+kNewSlotsPerFrame);failClone=false;
 for(unsigned frame=0;frame<40;++frame){Attach(parent);for(unsigned i=0;i<100;++i)Acquire(i%figures);}
 assert(s_slots.size()==kMaxSlots);Clear();Drop(parent);Clean();
 for(unsigned stop=0;stop<=figures+1;++stop){parent=NewNode();Retain(parent);for(unsigned i=0;i<stop;++i)Attach(parent);Clear();Drop(parent);Clean();}
 for(unsigned failure=0;failure<2;++failure){parent=NewNode();Retain(parent);Attach(parent);missingNode=failure==0;missingBone=failure==1;assert(!Attach(parent)&&s_failed);before=loadCalls;for(unsigned i=0;i<10;++i)assert(!Attach(parent));assert(loadCalls==before);Clear();Drop(parent);Clean();missingNode=missingBone=false;}
 parent=NewNode();Retain(parent);
 using namespace SpriteFixture;
 for(unsigned i=0;i<=kSheets;++i){unsigned was=cold;assert(!SpriteFixture::Attach(parent)&&cold==was+1);}
 before=cold;assert(SpriteFixture::Attach(parent)&&cold==before);SpriteFixture::Clear();
 fail=2;for(unsigned i=0;i<10;++i)assert(!SpriteFixture::Attach(parent));assert(sheets[0].loaded&&sheets[1].loaded&&!sheets[3].loaded);SpriteFixture::Clear();fail=-1;
 Drop(parent);Clean();
 before=loadCalls;clones=cloneCalls;assert(Drivables::CrowdFigures::Prepare());
 assert(loadCalls==before+figures&&cloneCalls==clones&&!s_root&&s_slots.empty());
 before=loadCalls;assert(Drivables::CrowdFigures::Prepare()&&loadCalls==before);
 parent=NewNode();Retain(parent);assert(Drivables::CrowdFigures::Attach(parent)&&loadCalls==before);
 Drivables::CrowdFigures::Clear();Drop(parent);Clean();
 loaderReady=false;before=loadCalls;assert(!Drivables::CrowdFigures::Prepare()&&loadCalls==before);loaderReady=true;
 missingNode=true;assert(!Drivables::CrowdFigures::Prepare());before=loadCalls;
 assert(!Drivables::CrowdFigures::Prepare()&&loadCalls==before);missingNode=false;
 Drivables::CrowdFigures::Clear();Clean();
 before=cold;assert(SpriteFixture::Prepare()&&cold==before+kSheets+1);
 before=cold;assert(SpriteFixture::Prepare()&&cold==before);
 parent=NewNode();Retain(parent);assert(SpriteFixture::Attach(parent)&&cold==before);
 SpriteFixture::Clear();Drop(parent);Clean();
 std::puts("PASS: actual track data, one model per update, no warm reload, bounded clone attempts, slot reuse/capacity, partial cancellation and failed-model cache ownership; one sprite sheet per update");
}
'''
# Exercise the production coordinator through its preparation phase, with a reset inside either loader.
coordinator = function(race, 'void Update(').split('\n\t\tCrowdScene scene;')[0] + '\n}\n'
for boundary in ('CrowdFigures::Acquire', 'CrowdFigures::Finish', 'CrowdActors::Update'):
    after = race[race.index(boundary):]
    assert 'if (s_clearPending) return;' in after[:250]
coordinator_source = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using UInt32=unsigned;
struct NiNode{unsigned holds=0;};
static void OnDrop();
static void NiReplaceObject(NiNode** slot,NiNode* p){bool dropping=*slot&&!p;if(*slot)--(*slot)->holds;*slot=p;if(p)++p->holds;if(dropping)OnDrop();}
struct Cell{};static NiNode node;static Cell cell;
static NiNode* DynamicNode(Cell*){return &node;}
namespace RaceCore{struct Track{float length=100;unsigned count=10;};}
namespace Racing{static bool loaded=true;static RaceCore::Track course;static const RaceCore::Track* LoadedCourse(){return loaded?&course:nullptr;}static unsigned CourseCount(){return 2;}static unsigned CourseWorld(unsigned i){return i?456:123;}}
struct TESWorldSpace{unsigned refID=123;};static TESWorldSpace world;
struct PlayerCharacter{Cell* parentCell=&cell;static PlayerCharacter* GetSingleton(){static PlayerCharacter pc;return &pc;}TESWorldSpace* GetParentWorld(){return &world;}};
struct TES{static TES* GetSingleton(){return nullptr;}};
static const RaceCore::Track* s_course=nullptr;
static float s_courseLength=0,s_figureCutoff=0;
static unsigned s_courseCount=0,s_density=1,s_builtDensity=0,s_lastVehicleId=0,s_preparedWorld=0;
static bool s_updating=false,s_clearPending=false;
static unsigned clears=0,grounds=0,loads=0,cancel=0;
static std::vector<int> s_crowd;
static void Clear();static void Update(float);static void Prepare();
static unsigned GetTickCount(){return 1;}static void Log(const char*,...){}
static void OnDrop(){if(cancel==3)Clear();}
static unsigned hides=0;static bool attachFails=false;
static void ReleaseAll(){}
static void Hide(){++hides;}
namespace CrowdSprites{static bool Prepare(){assert(s_updating);++loads;::Prepare();if(cancel==1){::Clear();Update(.01f);assert(s_updating&&s_clearPending);}return true;}static bool Attach(NiNode* p){assert(p->holds==1);return Prepare()&&!attachFails;}static void Clear(){++clears;}}
namespace CrowdFigures{static bool Prepare(){assert(s_updating);++loads;::Prepare();if(cancel==2){::Clear();Update(.01f);assert(s_updating&&s_clearPending);}return true;}static bool Attach(NiNode* p){assert(p->holds==1);return Prepare();}static void Clear(){++clears;}}
namespace CrowdActors{static void Clear(){++clears;}}
static void Ground(){++grounds;}
static void Build(const RaceCore::Track&){s_builtDensity=s_density;}
'''
coordinator_source += function(race, 'static void ClearNow(') + function(race, 'struct Guard {') + ';\n' + function(race, 'void Clear(') + function(race, 'void Prepare(') + coordinator
coordinator_source += r'''
int main(){for(cancel=0;cancel<=3;++cancel){Clear();clears=loads=grounds=0;Update(.01f);assert(loads==0);Update(.01f);assert(!s_updating&&!s_clearPending&&node.holds==0);if(cancel){assert(clears==3&&grounds==(cancel==3?1u:0u)&&s_course==nullptr);assert(loads==(cancel==3?2u:cancel));}else assert(loads==2&&grounds==1&&clears==0);}
 for(cancel=0;cancel<=2;++cancel){Clear();clears=loads=grounds=0;Prepare();assert(!s_updating&&!s_clearPending&&node.holds==0&&grounds==0);if(cancel){assert(clears==3&&loads==cancel&&!s_preparedWorld);}else assert(loads==2&&clears==0&&s_preparedWorld==123);}
 cancel=0;Clear();loads=0;world.refID=999;Prepare();assert(loads==0&&!s_preparedWorld);
 world.refID=123;Prepare();assert(loads==2&&s_preparedWorld==123);clears=0;Racing::loaded=false;
 Update(.01f);assert(clears==0&&s_preparedWorld==123);world.refID=999;Update(.01f);assert(clears==3&&!s_preparedWorld);
 world.refID=123;Prepare();clears=0;s_course=&Racing::course;Update(.01f);assert(clears==0&&s_preparedWorld==123);Clear();assert(!s_preparedWorld);
 Racing::loaded=true;world.refID=123;Clear();Prepare();Update(.01f);s_crowd.assign(3,0);hides=grounds=0;Update(.01f);assert(hides==0&&grounds==1);
 clears=0;Racing::loaded=false;Update(.01f);assert(clears==0&&hides==1&&s_crowd.size()==3&&s_preparedWorld==123);Racing::loaded=true;
 attachFails=true;grounds=0;Update(.01f);assert(hides==2&&grounds==0&&node.holds==0);attachFails=false;Update(.01f);assert(hides==2&&grounds==1);
 s_density=2;Update(.01f);assert(hides==3);s_density=1;Clear();
 std::puts("PASS: production preparation guard defers reset, blocks recursion, waits for course selection, skips unrelated worlds and releases prepared assets on departure, hides a crowd it cannot update");}
'''
with tempfile.TemporaryDirectory(prefix='crowd-prepare-') as temporary:
    folder=Path(temporary)
    data=folder/'Data/meshes/drivables/crowd';data.mkdir(parents=True)
    (data/'crowd_tracks.bin').write_bytes((ROOT/'mod/meshes/drivables/crowd/crowd_tracks.bin').read_bytes())
    for name,code in [('assets',source),('coordinator',coordinator_source)]:
        cpp=folder/(name+'.cpp');cpp.write_text(code)
        for flags in [('-O2',),('-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer')]:
            exe=folder/name
            subprocess.run(['g++','-std=c++17',*flags,str(cpp),'-o',str(exe)],check=True)
            subprocess.run([str(exe)],cwd=folder,check=True)
