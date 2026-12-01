"""Replay production sprite preparation against the native cache ownership contract."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/SpriteBatch.cpp').read_text()


def function(signature):
    start = source.index(signature)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


fixture = r'''
#include "drivables/SpriteBatch.h"
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <algorithm>
#define __thiscall
using UInt32=uint32_t;using UInt8=uint8_t;using LONG=int32_t;
static unsigned allocated=0,freed=0,loads=0,clones=0,updates=0,created=0;
static int cache=0;
static bool available=true,missingNode=false,failClone=false,badData=false,failCreate=false;
static LONG InterlockedIncrement(volatile LONG* p){return ++*p;}
static LONG InterlockedDecrement(volatile LONG* p){return --*p;}
static void Log(const char*,...){}
struct NiRefObject{LONG m_uiRefCount=0;NiRefObject(){++allocated;}virtual ~NiRefObject(){++freed;}virtual void Free(){delete this;}};
static void Retain(NiRefObject* p){++p->m_uiRefCount;}
static void Drop(NiRefObject* p){assert(p->m_uiRefCount>0);if(!--p->m_uiRefCount)p->Free();}
class NiNode;class NiGeometry;
class NiAVObject:public NiRefObject{
public:
 enum{kNiFlag_IgnoreFade=2};NiNode* m_parent=nullptr;unsigned m_flags=0;
 virtual NiNode* GetNiNode(){return nullptr;}virtual NiGeometry* GetNiGeometry(){return nullptr;}
 void SetHidden(bool hidden){assert(hidden);m_flags|=1;}
};
class NiGeometryData{
public:
 unsigned numVertices=16,dataFlags=0x1001;
 void *vertices=this,*normals=this,*uvCoords=this,*additionalData=nullptr;
};
class NiGeometry:public NiAVObject{
public:
 NiGeometryData value;NiGeometryData* geometryData=&value;
 NiGeometry* GetNiGeometry()override{return this;}
};
class NiNode:public NiAVObject{
public:
 struct Children{std::vector<NiAVObject*> data;unsigned Size(){return data.size();}}m_children;
 NiNode* GetNiNode()override{return this;}
 void RemoveObject(NiAVObject* p){auto i=std::find(m_children.data.begin(),m_children.data.end(),p);assert(i!=m_children.data.end());m_children.data.erase(i);p->m_parent=nullptr;Drop(p);}
 void AddObject(NiAVObject* p,bool){Retain(p);if(p->m_parent)p->m_parent->RemoveObject(p);p->m_parent=this;m_children.data.push_back(p);}
 ~NiNode(){while(!m_children.data.empty())RemoveObject(m_children.data.back());}
};
static NiNode* Make(){auto root=new NiNode;auto shape=new NiGeometry;if(badData)shape->value.numVertices=0;root->AddObject(shape,true);return root;}
static NiNode* cached=nullptr;
class ModelLoader{
public:
 static ModelLoader* GetSingleton(){static ModelLoader loader;return available?&loader:nullptr;}
 NiNode* LoadModel(const char*,UInt32 base,bool increment,bool flag,bool dontIncrement){
  assert(base==0&&increment&&!flag&&!dontIncrement);++loads;++cache;
  if(missingNode)return nullptr;
  if(!cached){cached=Make();Retain(cached);}return cached;
 }
};
static void Unload(void*,const char*,UInt8 remove,int count){assert(remove==1&&count==1&&cache==1);--cache;if(cached){Drop(cached);cached=nullptr;}}
static NiAVObject* Clone(NiAVObject*){++clones;return failClone?nullptr:Make();}
struct NiUpdateData{};
static void UpdateNodeStub(NiAVObject*,NiUpdateData*){++updates;}
namespace Drivables::SpriteBatchGeometry{bool Create(NiGeometry*,unsigned quads){assert(quads==4);++created;return !failCreate;}}
namespace Drivables {
static const uintptr_t kUnloadFile=(uintptr_t)Unload,kClone=(uintptr_t)Clone,kUpdate=(uintptr_t)UpdateNodeStub;
PRODUCTION
}
static void Clean(){assert(cache==0&&!cached&&allocated==freed);}
int main(){
 using Drivables::SpriteBatch;
 SpriteBatch batch("test.nif",{1,1,1,0,0},4);
 assert(!batch.Attach(nullptr)&&loads==0);
 assert(batch.Prepare()&&loads==1&&clones==1&&created==1&&updates==0&&cache==1);
 assert(batch.Prepare()&&loads==1&&clones==1);
 auto p=new NiNode;Retain(p);auto q=new NiNode;Retain(q);
 assert(batch.Attach(p)&&updates==1&&p->m_children.Size()==1);
 auto node=p->m_children.data[0];assert(node->m_uiRefCount==2);
 assert(batch.Attach(p)&&updates==1&&loads==1);
 assert(batch.Attach(q)&&updates==2&&loads==1&&p->m_children.Size()==0&&q->m_children.data[0]==node);
 batch.Clear();assert(q->m_children.Size()==0&&cache==0);Drop(p);Drop(q);Clean();
 assert(batch.Prepare()&&loads==2);batch.Clear();Clean();
 available=false;unsigned before=loads;assert(!batch.Prepare()&&loads==before);available=true;
 assert(!batch.Prepare()&&loads==before);batch.Clear();Clean();
 for(unsigned fail=0;fail<4;++fail){
  missingNode=fail==0;failClone=fail==1;badData=fail==2;failCreate=fail==3;
  before=loads;assert(!batch.Prepare()&&loads==before+1&&cache==1);
  assert(!batch.Prepare()&&loads==before+1);batch.Clear();Clean();batch.Clear();Clean();
  missingNode=failClone=badData=failCreate=false;
 }
 before=loads;p=new NiNode;Retain(p);
 assert(batch.Attach(p)&&loads==before+1&&p->m_children.Size()==1);
 batch.Clear();Drop(p);Clean();
 puts("PASS sprite preparation: no scene attachment, warm instance reuse, reparenting, reload after clear, missing loader and balanced cache/node ownership for null scene, clone and geometry failures");
}
'''
production = '\n'.join(function(signature) for signature in (
    'static void AddRef(', 'static void ReleaseRef(', 'static void UpdateNode(',
    'static NiGeometry* FirstShape(', 'SpriteBatch::SpriteBatch(', 'bool SpriteBatch::Load(',
    'bool SpriteBatch::Prepare(', 'bool SpriteBatch::Attach(', 'void SpriteBatch::Clear('))
fixture = fixture.replace('PRODUCTION', production)
with tempfile.TemporaryDirectory(prefix='sprite-prepare-') as temporary:
    folder = Path(temporary)
    cpp, binary = folder / 'test.cpp', folder / 'test'
    cpp.write_text(fixture)
    subprocess.run(['g++', '-std=c++17', '-O2', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-no-pie',
                    '-I', str(root), str(cpp), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
