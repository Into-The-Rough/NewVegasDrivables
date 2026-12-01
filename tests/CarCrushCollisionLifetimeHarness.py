"""Exercise production collision ownership across native setter callbacks."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/CarCrushCollisionMesh.cpp').read_text()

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
#include <cstdio>
#include <cmath>
#include <functional>
#include <vector>
constexpr float kMaxSpeedSquared=.01f,kMaxSpinSquared=.01f;
struct hkpShape {};
struct bhkShape { hkpShape* refObject; };
struct hkpMotion { enum { kMotionType_FixedRigid=5 }; };
struct hkpRigidBody {
 struct { hkpShape* shape; } cdBody{};
 struct { unsigned type=4; struct Velocity { float x=0,y=0,z=0; } linVelocity,angVelocity; } motion;
 void* pWorld=(void*)1; bool writable=true;
 unsigned writes=0; std::function<void()> callback;
 void SetShape(hkpShape* shape) { assert(writable); cdBody.shape=shape; ++writes; if(callback)callback(); }
};
struct bhkRigidBody { hkpRigidBody* refObject; };
struct Collision {
 bhkRigidBody* worldObj; unsigned writes=0; std::function<void()> callback;
 void SetMotionType(unsigned type,bhkRigidBody* wrapper,bool update) {
  assert(update && wrapper==worldObj && wrapper->refObject->writable);
  wrapper->refObject->motion.type=type; ++writes; if(callback)callback();
 }
};
struct NiTransform {};
NiTransform frame;
struct NiNode { Collision* m_collisionObject; };
struct Body {
 NiNode* node=nullptr; bhkRigidBody* wrapper=nullptr; hkpRigidBody* body=nullptr;
 bhkShape* original=nullptr; bhkShape* current=nullptr; unsigned motion=0; bool frozen=false;
};
struct State { unsigned id=7,reports=0,deferrals=0; std::vector<Body> bodies; NiNode* root=nullptr; bool prepared=false,stopped=false,committed=false; };
void Log(const char*,...){}
namespace RagdollSpring { bool WritableWorld(hkpRigidBody* p){ return p->writable; } }
namespace CarCrushHavok { unsigned releases=0; void Release(hkpRigidBody* p){if(p)++releases;} }
template<class T> void NiReplaceObject(T** target,std::nullptr_t){*target=nullptr;}
bool identity=true;
bool Current(const State&,NiNode*,const Body& p){
 if(!identity) return false;
 return p.node->m_collisionObject && p.node->m_collisionObject->worldObj==p.wrapper
  && p.wrapper->refObject==p.body && p.body->cdBody.shape==(p.current?p.current:p.original)->refObject;
}
bool Map(Body&,NiTransform&){return true;}
bool CountBodies(NiNode*,unsigned& count){count=2;return true;}
bool Healthy(const State&,NiNode*){return true;}
struct Fixture {
 hkpShape original[2],changed[2],foreign;
 bhkShape old[2]{{&original[0]},{&original[1]}},next[2]{{&changed[0]},{&changed[1]}};
 hkpRigidBody bodies[2]; bhkRigidBody wrappers[2]{{&bodies[0]},{&bodies[1]}};
 Collision collisions[2]{{&wrappers[0]},{&wrappers[1]}};
 NiNode nodes[2]{{&collisions[0]},{&collisions[1]}};
 State* state=new State;
 Fixture(){identity=true;for(unsigned i=0;i<2;++i){bodies[i].cdBody.shape=&original[i];
  state->bodies.push_back({&nodes[i],&wrappers[i],&bodies[i],&old[i]});}state->root=&nodes[0];}
 void Changed(){for(unsigned i=0;i<2;++i){state->bodies[i].current=&next[i];bodies[i].cdBody.shape=&changed[i];}}
};
'''
checks = r'''
int main(){
 { Fixture f; f.collisions[0].callback=[&]{f.bodies[1].writable=false;};
  assert(!Prepare(*f.state,f.state->root,frame));assert(f.collisions[0].writes==1 && f.collisions[1].writes==0);
  f.collisions[0].callback={};f.bodies[1].writable=true;
  assert(Release(f.state) && !f.state);assert(f.bodies[0].motion.type==4);
 }
 { Fixture f; assert(Prepare(*f.state,f.state->root,frame));f.Changed();
  f.bodies[0].callback=[&]{f.bodies[1].writable=false;};
  assert(!Release(f.state) && f.state);assert(f.bodies[0].writes==1 && f.bodies[1].writes==0);
  f.bodies[1].writable=true;assert(Release(f.state) && !f.state);assert(f.bodies[1].writes==1);
 }
 { Fixture f;assert(Prepare(*f.state,f.state->root,frame));f.Changed();
  f.bodies[0].callback=[&]{f.bodies[0].cdBody.shape=&f.foreign;};
  assert(Release(f.state));assert(f.bodies[0].cdBody.shape==&f.foreign);
  assert(f.collisions[0].writes==1);
 }
 { Fixture f;f.bodies[0].writable=f.bodies[1].writable=false;
  assert(Release(f.state));assert(f.collisions[0].writes==0 && f.bodies[0].writes==0);
 }
 { Fixture f;assert(Prepare(*f.state,f.state->root,frame));f.Changed();
  f.bodies[0].callback=[&]{f.bodies[0].writable=false;};
  assert(!Release(f.state));f.bodies[0].callback={};f.bodies[0].writable=true;
  assert(Release(f.state));assert(f.bodies[0].writes==1 && f.bodies[0].motion.type==4);
 }
 { Fixture f;assert(Prepare(*f.state,f.state->root,frame));f.Changed();f.state->committed=true;
  f.bodies[0].writable=f.bodies[1].writable=false;
  assert(Release(f.state));assert(f.bodies[0].cdBody.shape==&f.changed[0]);
  assert(f.bodies[0].motion.type==5 && f.collisions[0].writes==1 && f.bodies[0].writes==0);
 }
 { Fixture f;assert(Prepare(*f.state,f.state->root,frame));f.Changed();identity=false;
  assert(Release(f.state));assert(f.bodies[0].writes==0 && f.collisions[0].writes==1);
 }
 { Fixture f;assert(Prepare(*f.state,f.state->root,frame));f.Changed();
  f.bodies[0].callback=[&]{identity=false;};assert(Release(f.state));
  assert(f.collisions[0].writes==1 && f.bodies[1].writes==0);
 }
 { Fixture f;f.bodies[1].motion.linVelocity.x=1;
  assert(!Prepare(*f.state,f.state->root,frame));assert(f.collisions[0].writes==0);
  f.bodies[1].motion.linVelocity.x=0;assert(Prepare(*f.state,f.state->root,frame));assert(Release(f.state));
 }
 std::puts("PASS: prepare callbacks, interrupted restore, foreign replacement, locked bind cleanup, retained retry");
}
'''
with TemporaryDirectory() as tmp:
    cpp = Path(tmp) / 'lifetime.cpp'
    cpp.write_text(fixture + function('bool CanPrepare(') + function('bool Prepare(') + function('bool Release(') + checks)
    exe = Path(tmp) / 'lifetime'
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
