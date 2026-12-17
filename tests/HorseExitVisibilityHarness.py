"""Exercise sampled post-exit visibility without a player or scene pointer surviving a tick."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
source = (root / "camera/FovProbe.cpp").read_text()
probe = source[source.index("#if DRIVABLES_BUILD_MODE == 0\n\tstatic unsigned s_exitHorse"):
               source.index("static const float* At(")]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>
struct NiVector3 {float x,y,z;};
struct NiFixedString { static NiFixedString Intern(const char*) {return {};} };
struct Fade {float currentFade=.25f;};
struct Bound {NiVector3 center{5,8,2}; float radius=7;};
struct Shader {float alpha=.5f,fadeAlpha=.75f;};
struct Node {
 Node* child=nullptr; Fade* fade=nullptr; Shader* shaderProp=nullptr; Bound* m_kWorldBound=nullptr;
 unsigned m_flags=0; struct { NiVector3 translate{}; } m_transformWorld;
 Node* GetObjectByName(NiFixedString*) {return child;} Node* GetNiGeometry(){return this;}
 Fade* GetFadeNode(){return fade;}
};
struct Cell {unsigned refID=42;};
struct Actor {
 bool actor=true,deleted=false,disabled=false; unsigned lifeState=0;
 NiVector3 position{},rotation{};Node* root=nullptr;Cell* parentCell=nullptr;
 bool IsActor(){return actor;} bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;}
 Node* GetRefNiNode(){assert(!deleted&&!disabled);return root;}
};
struct PlayerCharacter:Actor{};
struct bhkCharacterController {};
Actor* ref=nullptr;
unsigned ride=0, lookups=0;
Actor* ResolveVehicleRef(unsigned){++lookups;return ref;}
unsigned GetPlayerVehicle(){return ride;}
bhkCharacterController* GetCharCtrl(Actor*){return nullptr;}
namespace VehicleProfiles {unsigned generation=0;unsigned LifetimeGeneration(){return generation;}}
namespace HorseFalls {
 struct Sample {bool valid;NiVector3 velocity;};
 Sample Read(Actor*,bhkCharacterController*){return {};}
}
namespace ThermalView {bool WorldToView(NiVector3 p,float* x,float* y,bool* ahead){
 *x=p.x/10;*y=p.y/10;*ahead=p.z>0;return true;}}
std::vector<std::string> output;
template<class... Args> void Log(const char* fmt,Args... args){
 char line[600];snprintf(line,sizeof(line),fmt,args...);output.emplace_back(line);
}
constexpr float kInterval=.25f;
'''
tests = r'''
bool has(const char* needle){return output.back().find(needle)!=std::string::npos;}
int main(){
 PlayerCharacter pc;Actor horse;Cell cell;Node root,body;Fade fade;Bound bound;Shader shader;
 HorseExit(19);TickHorse(&pc,.25f);assert(has("resolved 0"));
 ref=&horse;horse.deleted=true;TickHorse(&pc,.25f);assert(has("deleted 1"));
 horse.deleted=false;horse.disabled=true;TickHorse(&pc,.25f);assert(has("disabled 1"));
 horse.disabled=false;horse.parentCell=&cell;TickHorse(&pc,.25f);assert(has("center-on-screen -1"));
 horse.root=&root;root.fade=&fade;root.child=&body;body.m_kWorldBound=&bound;body.shaderProp=&shader;
 TickHorse(&pc,.25f);assert(has("center-on-screen 1")&&has("alpha 0.500/0.750")&&has("fade 0.250"));
 bound.center.z=-2;TickHorse(&pc,.25f);assert(has("center-on-screen 0"));
 bound.center={11,8,2};TickHorse(&pc,.25f);assert(has("center-on-screen 0"));
 for(int i=0;i<20;++i)TickHorse(&pc,.25f);
 assert(output.size()==9&&lookups==9);
 for(int hz:{30,60,144}){
  output.clear();HorseExit(19);for(int i=0;i<3*hz;++i)TickHorse(&pc,1.f/hz);
  assert(output.size()==9);
 }
 output.clear();HorseExit(19);++VehicleProfiles::generation;TickHorse(&pc,.25f);
 HorseExit(19);ride=23;TickHorse(&pc,.25f);ride=0;TickHorse(&pc,.25f);
 HorseExit(19);TickHorse(nullptr,.25f);TickHorse(&pc,.25f);
 HorseExit(19);HorseExit(0);TickHorse(&pc,.25f);
 assert(output.empty());
 HorseExit(19);TickHorse(&pc,99999.f);TickHorse(&pc,.01f);assert(output.size()==1);
}
'''
with TemporaryDirectory() as temporary:
    path = Path(temporary) / "trace.cpp"
    path.write_text(fixture + probe + tests)
    exe = path.with_suffix("")
    subprocess.run(["g++", "-std=c++20", "-Wall", "-Werror", "-DDRIVABLES_BUILD_MODE=0",
                    str(path), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("Horse exit visibility: nine bounded samples, screen projection, reload, remount and missing 3D passed")
