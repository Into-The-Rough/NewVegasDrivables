from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
support = (root / 'drivables/SupportRide.cpp').read_text()
start = support.index('\tvoid ParkingGravity(')
end = support.index('\n\tbool TangentDrive(', start)
core = (root / 'Drivables.cpp').read_text()
seed = core.index('SupportRide::SeedSolver(velX, velY, s_fSpeedAlpha);')
flat = core.index('FlatTyreFeel::Frame flatFrame', seed)
assert seed < flat < core.index('SteeringRuntime::Advance(', seed)
assert 'flatFrame{s_tyreDeflate, velX,' in core
source = r'''
#include "dynamics/SupportFrameCore.h"
#include "drivables/PlanarMotionRuntime.h"
#include <cassert>
#include <limits>
using namespace SupportFrameCore;
struct hkVector4 { float x=0,y=0,z=0,w=0; };
struct hkpWorld { hkVector4 gravity; };
struct hkpRigidBody { hkpWorld* pWorld; };
namespace Drivables::SupportRide {
struct { unsigned basisFrame=0; Frame basis; } s_state;
hkpRigidBody* s_hkBody=nullptr;
float kHavokPerGameVel=.01f, s_hkImpScale=2;
unsigned frame=7;
bool engaged=true;
unsigned DrivablesFrame(){return frame;}
bool Engaged(){return engaged && s_hkBody;}
'''+support[start:end]+r'''
void Test() {
 float forward=99,left=99;
 ParkingGravity(forward,left); assert(forward==0 && left==0);
 hkpWorld world; hkpRigidBody body{&world};s_hkBody=&body;s_state.basisFrame=frame;
 float angle=.3f;Frame basis;
 basis.forward[0]=std::cos(angle);basis.forward[2]=std::sin(angle);
 s_state.basis=basis;
 world.gravity={0,0,-9.81f*kHavokPerGameVel*70*s_hkImpScale,0};
 ParkingGravity(forward,left);assert(std::fabs(forward+9.81f*std::sin(angle))<.00001f && left==0);
 world.gravity.x=3.2f;world.gravity.y=-1.7f;
 ParkingGravity(forward,left);
 assert(std::fabs(forward-(3.2f*std::cos(angle)+world.gravity.z*std::sin(angle))/1.4f)<.00001f);
 assert(std::fabs(left+1.7f/1.4f)<.00001f);
 s_state.basisFrame--; ParkingGravity(forward,left);assert(forward==0 && left==0);
 s_state.basisFrame=frame;engaged=false;ParkingGravity(forward,left);assert(forward==0 && left==0);
 engaged=true;body.pWorld=nullptr;ParkingGravity(forward,left);assert(forward==0 && left==0);
 body.pWorld=&world;s_hkImpScale=0;ParkingGravity(forward,left);assert(forward==0 && left==0);
 s_hkImpScale=std::numeric_limits<float>::infinity();ParkingGravity(forward,left);assert(forward==0 && left==0);
 s_hkImpScale=2;world.gravity.z=std::numeric_limits<float>::quiet_NaN();ParkingGravity(forward,left);assert(forward==0 && left==0);
}
}
namespace Drivables {
float commanded[7];unsigned calls=0;
bool HkActive(){return true;}
void HkApplyDriveDeltas(float f,float l,float y,float sf,float sl,float sy,float h){
 ++calls;float values[]={f,l,y,sf,sl,sy,h};for(int i=0;i<7;i++)commanded[i]=values[i];
}
}
int main() {
 Drivables::SupportRide::Test();
 using namespace Drivables;namespace Motion=PlanarMotionRuntime;
 Motion::State planar;DrivingDynamics::State dynamics;HopperDynamics::State hopper;HoverDynamics::State hover;
 Config config;bool no=false,yes=true;
 dynamics.externalForward=.3f;dynamics.externalLeft=-.2f;dynamics.headingDelta=.1f;
 dynamics.yawRate=.5f;dynamics.forward=2;dynamics.left=3;planar.fSpeedAlpha=-.25f;
 Motion::Command command{.016f,0,0,0,0,2,false,true,no,no,no};
 auto result=Motion::Advance(planar,dynamics,hopper,hover,config,{1,2},{2,3},command);
 assert(calls==1 && std::fabs(commanded[0]-1.7f)<.00001f && std::fabs(commanded[1]-3.2f)<.00001f);
 assert(commanded[2]==.5f && commanded[3]==1 && commanded[4]==2 && commanded[5]==.25f && commanded[6]==.1f);
 assert(result.forward==2 && result.left==3 && dynamics.forward==2 && dynamics.left==3);
 dynamics.externalForward=dynamics.externalLeft=0;
 Motion::Advance(planar,dynamics,hopper,hover,config,{1,2},{2,3},command);
 assert(calls==2 && commanded[0]==2 && commanded[1]==3);
 command.valid=false;Motion::Advance(planar,dynamics,hopper,hover,config,{1,2},{2,3},command);assert(calls==2);
 command.valid=true;Motion::Command flight{.016f,0,0,0,0,2,false,true,yes,no,no};
 Motion::Advance(planar,dynamics,hopper,hover,config,{1,2},{2,3},flight);assert(calls==2);
}
'''
with tempfile.TemporaryDirectory(prefix='drivables-parking-native-') as folder:
    cpp = Path(folder) / 'test.cpp'
    cpp.write_text(source)
    for name, flags in [('release', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]:
        binary = Path(folder) / name
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), '-include', str(root / 'tests/msvc_compat.h'),
                        str(cpp), str(root / 'drivables/PlanarMotionRuntime.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)
        print(name + ': production gravity projection and Havok handoff passed')
