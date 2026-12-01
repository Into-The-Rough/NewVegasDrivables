"""Production relocation must stop using a body after a native callback replaces it."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "drivables/OneBody.cpp").read_text()


def block(name):
    start = source.index(name)
    end, depth = source.index("{", start) + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


source = block("bool Pose(TESObjectREFR* hull,") + "\n" + block("bool Relocate(TESObjectREFR* hull,")
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <functional>
#include <type_traits>
#include <xmmintrin.h>
#include "dynamics/HavokBody.h"
using UInt32=unsigned;using UInt8=unsigned char;
struct NiVector3 {float x=0,y=0,z=0;__m128 PS()const{return _mm_set_ps(0,z,y,x);}
 void SetPS(__m128 v){float f[4];_mm_storeu_ps(f,v);x=f[0];y=f[1];z=f[2];}};
struct NiMatrix33 {float cr[3][3]={};NiMatrix33&operator*=(const NiMatrix33&){return *this;}__m128 operator*(__m128 v)const{return v;}};
struct NiTransform {NiMatrix33 rotate;NiVector3 translate;float scale=1;void GetInverse(NiTransform&out)const{out=*this;}};
struct TESForm {unsigned refID=1;};
struct TESObjectREFR:TESForm {TESForm*baseForm=nullptr;NiVector3 position,rotation;bool IsDeleted(){return false;}};
struct NiAVObject {NiAVObject*m_parent=nullptr;NiTransform m_transformLocal,m_transformWorld;
 NiVector3&LocalTranslate(){return m_transformLocal.translate;}};
constexpr unsigned kAddr_SetLocationOnReference=0,kAddr_MakeZRotation=0;
template<class R,class...A>R ThisCall(unsigned,A...){if constexpr(!std::is_void_v<R>)return R{};}
void SetAngleZ(TESObjectREFR*,float,float,float){}
NiVector3 SceneWorldAngles(const NiMatrix33&){return {};}
struct hkVector4 {hkVector4(float,float,float,float){}};
using hkQuaternion=hkVector4;
unsigned world=1,poseCalls=0,linearCalls=0,angularCalls=0,sceneCalls=0;
std::function<void()> onPose,onLinear,onAngular,onPresent;
void Run(std::function<void()>&f){if(f){auto copy=f;f={};copy();}}
struct bhkRigidBody {void SetPositionAndRotation(hkVector4*,hkQuaternion*){++poseCalls;Run(onPose);}};
struct hkpRigidBody {struct {void SetLinearVelocity(hkVector4*){++linearCalls;Run(onLinear);}
 void SetAngularVelocity(hkVector4*){++angularCalls;Run(onAngular);}} motion;};
TESObjectREFR*reference=nullptr;hkpRigidBody*currentBody=nullptr;bhkRigidBody*currentWrapper=nullptr;NiAVObject*currentRoot=nullptr;
TESForm*LookupForm(unsigned){return reference;}
unsigned SpawnedActorWorld(){return world;}
UInt8*HkResolveBody(TESObjectREFR*,UInt8**wrapper,NiAVObject**root){*wrapper=(UInt8*)currentWrapper;*root=currentRoot;return (UInt8*)currentBody;}
void UpdateSceneObject(UInt8*){++sceneCalls;}
bool IsHull(unsigned){return true;}
namespace APCRearRamp {bool BlocksMovement(unsigned){return false;}}
namespace MotorcycleParking {void Forget(unsigned){}void Present(TESObjectREFR*){Run(onPresent);}}
template<class...T>void Log(const char*,T...){}
void*_ReturnAddress(){return nullptr;}
constexpr float kGameUnitsPerHavok=7;
'''
checks = r'''
int main(){TESForm base;TESObjectREFR ref;ref.baseForm=&base;hkpRigidBody body,replacement;bhkRigidBody wrapper;NiAVObject root,newRoot;
 auto seed=[&](){reference=&ref;currentBody=&body;currentWrapper=&wrapper;currentRoot=&root;
 poseCalls=linearCalls=angularCalls=sceneCalls=0;};
 seed();assert(Relocate(&ref,{1,2,3},0));assert(poseCalls==1&&linearCalls==1&&angularCalls==1&&sceneCalls==1);
 seed();onPose=[](){reference=nullptr;};assert(!Relocate(&ref,{},0));assert(!linearCalls&&!angularCalls&&!sceneCalls);
 seed();onPose=[&](){currentBody=&replacement;};assert(!Relocate(&ref,{},0));assert(!linearCalls&&!sceneCalls);
 seed();onLinear=[&](){currentRoot=&newRoot;};assert(!Relocate(&ref,{},0));assert(linearCalls==1&&!angularCalls&&!sceneCalls);
 seed();onAngular=[](){++world;};assert(!Relocate(&ref,{},0));assert(!sceneCalls);
 seed();onPresent=[](){reference=nullptr;};assert(!Relocate(&ref,{},0));assert(!poseCalls);
 seed();currentBody=nullptr;assert(!Relocate(&ref,{},0));assert(!poseCalls);
 puts("journey relocation lifetime contracts passed");}
'''
with TemporaryDirectory() as tmp:
    cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
    cpp.write_text(fixture + source + checks)
    for flags in [["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]]:
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror",
                        *flags, "-I", str(root), str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
