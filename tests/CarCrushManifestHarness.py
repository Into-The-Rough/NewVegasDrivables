"""Exercise the production physical manifest walk, including hidden/unlisted bodies."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/CarCrushCollisionMesh.cpp').read_text()
a = source.index('\tstatic bool CountBodies(')
b = source.index('\tNiAVObject* Find(', a)
fixture = r'''
#include <cassert>
#include <cstdio>
#include <vector>
constexpr unsigned kMaxBodies=64,kMaxSceneNodes=1024,kMaxSceneDepth=32,kRigidBodyType=1;
struct hkpRigidBody { unsigned collisionType=1; };
struct Wrapper { hkpRigidBody* refObject; };
struct Collision { Wrapper* worldObj; };
struct NiNode;
struct NiAVObject { Collision* m_collisionObject=nullptr; virtual NiNode* GetNiNode(){return nullptr;} };
struct Children {
 std::vector<NiAVObject*> list; bool data=true;
 unsigned Size()const{return list.size();}
 NiAVObject* operator[](unsigned i){return list[i];}
};
struct NiNode:NiAVObject { Children m_children; NiNode* GetNiNode()override{return this;} };
'''
checks = r'''
int main(){
 hkpRigidBody body;Wrapper wrapper{&body};Collision collision{&wrapper};
 NiNode root,branch;NiAVObject geometry;unsigned count=0;
 root.m_collisionObject=&collision;
 root.m_children.list={nullptr,&branch};branch.m_children.list={&geometry};
 assert(CountBodies(&root,count) && count==1);
 geometry.m_collisionObject=&collision;
 assert(CountBodies(&root,count) && count==2);
 body.collisionType=2;assert(!CountBodies(&root,count));body.collisionType=1;
 wrapper.refObject=nullptr;assert(!CountBodies(&root,count));wrapper.refObject=&body;
 root.m_children.data=false;assert(!CountBodies(&root,count));root.m_children.data=true;
 branch.m_children.list={&root};assert(!CountBodies(&root,count));
 branch.m_children.list.clear();root.m_children.list.assign(1024,&geometry);assert(!CountBodies(&root,count));
 std::puts("PASS: complete collision count, geometry collision, phantom/null refusal, malformed child buffer, cycle/node budget");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'manifest.cpp'
    cpp.write_text(fixture + source[a:b] + checks)
    exe = Path(tmp) / 'manifest'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
