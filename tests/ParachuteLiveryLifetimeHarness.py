"""Exercise production canopy ownership with native cache calls replaced at the boundary."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'drivables/ParachutePresentation.cpp').read_text()


def function(marker):
    start = source.index(marker)
    pos = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[pos] == '{') - (source[pos] == '}')
        pos += 1
    return source[start:pos]


body = '\n'.join(function(name) for name in (
    'static NiAVObject* LoadCanopyModel(', 'const char* ChuteModelPath()',
    'void SpliceCanopy(', 'void UnspliceCanopy()'))
body = body.replace('*(void**)0x11C3B3C', 'loaderAvailable ? &loaderToken : nullptr')
body = body.replace('0x445300', 'ReleaseModel')
stubs = r'''
#include <cassert>
#include <cstring>
#include <map>
#include <string>
#define __thiscall
#define __cdecl
using UInt32 = unsigned;
using UInt8 = unsigned char;
struct NiVector3 { float x,y,z; };
struct NiNode;
struct NiAVObject {
 NiNode* m_parent = nullptr;
 const char* GetName() { return "DrvChuteCanopy"; }
};
struct NiNode : NiAVObject {
 NiAVObject* attached = nullptr;
 void RemoveObject(NiAVObject* o) { assert(attached == o); attached=nullptr; o->m_parent=nullptr; }
 void AddObject(NiAVObject* o,bool) { assert(!attached&&!o->m_parent);attached=o;o->m_parent=this; }
};
struct PlayerCharacter {
 NiNode* root = nullptr;
 static PlayerCharacter* GetSingleton();
} player;
PlayerCharacter* PlayerCharacter::GetSingleton(){return &player;}
NiNode* PlayerSceneRoot(PlayerCharacter* p){return p->root;}
NiAVObject* FindCanopy(NiNode* root){return root?root->attached:nullptr;}
void UpdateSceneObject(UInt8*){}
void Log(const char*,...){}
const char* kAddr_InternString(const char* s){return s;}
void kAddr_NiNodeSetLocalTranslate(NiAVObject*,const NiVector3*){}
constexpr const char* kChutePath="plain";
unsigned s_chuteModelRefs=0;
const char* s_chuteModelPath=nullptr;
unsigned selections=0,loaderToken=0;
bool loaderAvailable=true,failFaction=false,failPlain=false;
const char* preferred="ncr";
std::map<std::string,unsigned> refs;
std::map<std::string,NiAVObject> models;
namespace ParachuteLivery {
 const char* SelectModel(){++selections;return preferred;}
}
template<class R> R ThisCall(unsigned addr,void* loader,const char* path,int a,int b,int c,int d,int e){
 assert(addr==0x447080&&loader==&loaderToken&&a==0&&b==1&&c==0&&d==0&&e==0);
 if ((!strcmp(path,"plain")&&failPlain)||(strcmp(path,"plain")&&failFaction)) return nullptr;
 ++refs[path];return &models[path];
}
void ReleaseModel(void* loader,const char* path,UInt8 release,unsigned count){
 assert(loader==&loaderToken&&release==1&&count==1&&refs[path]>0);--refs[path];
}
'''
tests = r'''
int main(){
 NiNode first,second;
 SpliceCanopy(&player);assert(selections==0);
 player.root=&first;SpliceCanopy(&player);
 assert(selections==1&&refs["ncr"]==1&&first.attached);
 preferred="legion";SpliceCanopy(&player);assert(selections==1&&refs["ncr"]==1);
 //the engine drops the old scene tree while the model cache keeps its reference
 first.RemoveObject(first.attached);player.root=&second;SpliceCanopy(&player);
 assert(selections==1&&refs["ncr"]==2&&refs["legion"]==0);
 UnspliceCanopy();assert(refs["ncr"]==0&&!s_chuteModelPath&&!second.attached);
 SpliceCanopy(&player);assert(selections==2&&refs["legion"]==1);
 loaderAvailable=false;UnspliceCanopy();assert(refs["legion"]==1&&s_chuteModelPath);
 loaderAvailable=true;UnspliceCanopy();assert(refs["legion"]==0&&!s_chuteModelPath);
 failFaction=true;preferred="brotherhood";SpliceCanopy(&player);
 assert(refs["plain"]==1&&!strcmp(s_chuteModelPath,"plain"));
 UnspliceCanopy();assert(refs["plain"]==0&&!s_chuteModelPath);
 failPlain=true;SpliceCanopy(&player);assert(!s_chuteModelRefs&&!second.attached);
 UnspliceCanopy();assert(!s_chuteModelPath);
 failFaction=failPlain=false;SpliceCanopy(&player);
 second.RemoveObject(second.attached);player.root=nullptr;UnspliceCanopy();
 assert(refs["brotherhood"]==0&&!s_chuteModelPath);
 for(auto& entry:refs)assert(entry.second==0);
}
'''
with TemporaryDirectory() as temp:
    cpp = Path(temp) / 'lifetime.cpp'
    exe = Path(temp) / 'lifetime'
    cpp.write_text(stubs + body + tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-no-pie', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print('canopy cache paths, 3D rebuild, release, missing assets and world reset passed')
