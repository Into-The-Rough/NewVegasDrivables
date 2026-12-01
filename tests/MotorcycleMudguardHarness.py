"""Exercise the production follower against the native scene lookup contract."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/MotorcycleMudguard.cpp").read_text()
body = "\n".join(line for line in source.splitlines() if not line.startswith("#include"))
stub = r'''
#include <cassert>
#include <cmath>
#include <limits>
#include <string>
#include <vector>
struct NiFixedString {
    std::string value;
    static NiFixedString Intern(const char* s) { return {s}; }
    bool operator==(const NiFixedString& rhs) const { return value == rhs.value; }
};
struct NiVector3 { float x=0,y=0,z=0; };
struct NiUpdateData { bool controllers=false; };
struct NiAVObject {
    NiFixedString m_blockName;
    NiAVObject* m_parent=nullptr;
    NiVector3 translate;
    float spin=0,scale=1;
    int updates=0,lookups=0;
    std::vector<NiAVObject*> children;
    NiAVObject(const char* name):m_blockName(NiFixedString::Intern(name)){}
    NiVector3& LocalTranslate(){return translate;}
    NiAVObject* GetObjectByName(NiFixedString* name){
        ++lookups;
        if(m_blockName==*name)return this;
        for(auto* child:children)if(auto* found=child->GetObjectByName(name))return found;
        return nullptr;
    }
    void UpdateDownwardPass(const NiUpdateData& data,unsigned flags){
        assert(!data.controllers && flags==0);++updates;
    }
    void Add(NiAVObject& child){children.push_back(&child);child.m_parent=this;}
};
'''
tests = r'''
int main(){
    using Drivables::MotorcycleMudguard::Sync;
    NiAVObject steer("SteerFL"),wheel("WheelFL"),guard("DrvMotorcycleMudguard"),lamp("lamp");
    steer.Add(guard);steer.Add(wheel);steer.Add(lamp);
    Sync(nullptr);Sync(&steer);assert(steer.lookups==0);
    Sync(&wheel);assert(guard.updates==0);
    for(float z:{-10.f,0.f,5.f,10.f,-2.f,0.f}){
        wheel.translate={.2f,-.3f,z};wheel.spin+=1;wheel.scale=.82f;
        Sync(&wheel);
        assert(guard.translate.x==.2f && guard.translate.y==-.3f && guard.translate.z==z);
        assert(guard.spin==0 && guard.scale==1 && lamp.updates==0 && wheel.updates==0);
        int updates=guard.updates;Sync(&wheel);assert(guard.updates==updates);
    }
    wheel.translate={0,0,0};Sync(&wheel);assert(guard.translate.z==0);
    int updates=guard.updates;
    wheel.translate.z=std::numeric_limits<float>::quiet_NaN();Sync(&wheel);
    assert(guard.updates==updates);
    wheel.translate.z=5;wheel.m_parent=nullptr;Sync(&wheel);assert(guard.updates==updates);
    wheel.m_parent=&steer;steer.children={&wheel,&lamp};Sync(&wheel);assert(guard.updates==updates);
    NiAVObject nested("nested");steer.Add(nested);nested.Add(guard);Sync(&wheel);
    assert(guard.updates==updates);
    NiAVObject replacement("DrvMotorcycleMudguard");steer.children={&wheel,&lamp};
    steer.Add(replacement);Sync(&wheel);assert(replacement.translate.z==5 && replacement.updates==1);
    assert(guard.updates==updates);
    NiAVObject rear("WheelRL");steer.Add(rear);rear.translate.z=9;Sync(&rear);
    assert(replacement.updates==1);
    NiAVObject body("Body"),rearGuard("DrvMotorcycleRearSuspension");
    body.Add(rear);body.Add(rearGuard);
    for(float z:{-28.f,0.f,14.f,0.f}){
        rear.translate={-50.75f,0,z};rear.spin+=2;rear.scale=.6f;
        Sync(&rear);
        assert(rearGuard.translate.z==z && rearGuard.translate.x==-50.75f);
        assert(rearGuard.spin==0 && rearGuard.scale==1 && rear.updates==0);
        int updates=rearGuard.updates;Sync(&rear);assert(rearGuard.updates==updates);
    }
    int rearUpdates=rearGuard.updates;
    rear.translate.z=std::numeric_limits<float>::infinity();Sync(&rear);
    assert(rearGuard.updates==rearUpdates);
    body.children={&rear};Sync(&rear);assert(rearGuard.updates==rearUpdates);
}
'''

with tempfile.TemporaryDirectory(prefix="motorcycle-mudguard-") as directory:
    path = Path(directory)
    cpp = path / "harness.cpp"
    cpp.write_text(stub + body + tests)
    for flags in (["-O2"], ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]):
        binary = path / "harness"
        subprocess.run(["g++", "-std=c++17", *flags, str(cpp), "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
print("PASS mudguard follows axle translation only, resets, late corrections, missing/malformed rig and replaced 3D")
