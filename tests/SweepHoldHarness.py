"""A ride stood held by its sweep is held whether or not the hold names a reference: the production hold rule run on its own, and the
lanes and the ladder reading that hold as against a static."""
from pathlib import Path
from tempfile import TemporaryDirectory
import re
import subprocess

root = Path(__file__).resolve().parents[1]
runtime = (root / "drivables/LaneRuntime.cpp").read_text(encoding="utf-8")
model = (root / "dynamics/DriverModel.h").read_text(encoding="utf-8")


def block(text, marker):
    start = text.index(marker)
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    return text[start:end]


def squash(text):
    return re.sub(r"\s+", "", text)


hold = block(runtime, "\tstatic void Hold(")
flicker = re.search(r"constexpr float kLearnFlicker = [^;]+;", runtime).group(0)
controls = squash(block(runtime, "\tvoid Controls(TESObjectREFR* veh"))
assert "ride.blockedAhead=e->held;" in squash(runtime) and "ride.blockedOn=e->hit;" in squash(runtime), "the lanes read the hold, not its reference"
assert "Hold(*e,heldBySweep,hit.ref,std::fabs(speed)<kStill,dt);" in controls, "every sweep hold is kept, named or not"
assert "if(heldBySweep&&hit.ref&&e->hitFor>=kLearnAfter){LaneBlockers::Learn(" in controls, "only a hold naming a reference is learned"
assert "st.againstStatic=ride.blockedAhead||" in squash(model), "the ladder reads a sweep hold as against a static"

checks = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
struct Entry {bool held=false;uint32_t hit=0;float hitFor=0,hitAge=0;};
''' + flicker + "\n" + hold + r'''
int main(){
 const float dt=.1f;
 //held by collision no reference names, the hold stands and counts on
 Entry e;Hold(e,true,0,true,dt);assert(e.held&&!e.hit&&e.hitFor==dt);
 Hold(e,true,0,true,dt);assert(e.held&&!e.hit&&e.hitFor>dt*1.5f);
 //a moment's flicker of the sweep with the ride still stood keeps it, a longer one or moving on lets it go
 Hold(e,false,0,true,dt);assert(e.held);
 for(float t=0;t<kLearnFlicker+dt;t+=dt){Hold(e,false,0,true,dt);}
 assert(!e.held&&!e.hitFor);
 Hold(e,true,0,true,dt);Hold(e,false,0,false,dt);assert(!e.held);
 //a hold naming a reference is that reference's, a new one begins its count again
 Hold(e,true,0x2B3C,true,dt);Hold(e,true,0x2B3C,true,dt);assert(e.held&&e.hit==0x2B3C&&e.hitFor>dt*1.5f);
 Hold(e,true,0,true,dt);assert(e.held&&!e.hit&&e.hitFor==dt);
 Hold(e,true,0x2B3D,true,dt);assert(e.held&&e.hit==0x2B3D&&e.hitFor==dt);
 std::puts("sweep hold: a stood ride's sweep hold stands named or not, the ladder reads it as against a static");
}
'''
if __name__ == "__main__":
    with TemporaryDirectory() as tmp:
        cpp, exe = Path(tmp) / "test.cpp", Path(tmp) / "test"
        cpp.write_text(checks, encoding="utf-8")
        subprocess.run(["g++", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-O1", "-g", "-fsanitize=address,undefined", str(cpp), "-o", str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
