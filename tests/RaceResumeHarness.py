"""run the production rolling restart with engine boundaries stubbed and real drivetrain physics."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
source = (root/'Drivables.cpp').read_text()
start = source.index('\tbool ResumeRaceMotion(')
brace = source.index('{', start)
depth = 1
for end in range(brace+1, len(source)):
    depth += (source[end] == '{') - (source[end] == '}')
    if not depth:
        function = source[start:end+1]
        break

fixture = r'''
#define main FleetCalibrationMain
#include "tests/FleetCalibration.cpp"
#undef main
#include <cassert>
#include <limits>
using UInt32=unsigned;
struct Point { float x=0,y=0,z=0; };
using NiVector3=Point;
struct NiNode {struct {Point translate;} m_transformWorld;} node;
struct TESObjectREFR { Point position,rotation{0,0,-1.57079633f};NiNode* GetRefNiNode(){return &node;} } ref;
struct VehicleSessionState {
    bool ai=true,driving=true,driveActive=true;
    unsigned rideSource=1;
    struct {bool oneBody=true;} cfg;
    struct {float fvWX=0,fvWY=0,speed=0,prevSpeedCmd=0;} planarMotion;
    struct {float rpm=0;} drivetrain;
} bank;
VehicleSessionState* s_cur=&bank;
constexpr unsigned kRide_Race=1;
bool haveBank=true,haveRef=true,ready=true,active=true;
VehicleSessionState* SessionForVehicle(UInt32){return haveBank?&bank:nullptr;}
bool IsAiBank(VehicleSessionState* b){return b->ai;}
struct BankScope {BankScope(VehicleSessionState*){}};
TESObjectREFR* ResolveVehicleRef(){return haveRef?&ref:nullptr;}
struct {float upDot=1,fwdX=0,fwdY=1,leftX=-1,leftY=0,heading=0;} s_hkFrame;
float s_trueHorizMS=0,s_trueWX=0,s_trueWY=0;
float s_heading=0,s_fLastX=0,s_fLastY=0,s_fLastZ=0;
Point s_prevPos;
DrivingDynamics::State s_dynamics;
DrivingDynamics::Parameters params;
DrivingDynamics::Parameters DynamicsParameters(){return params;}
bool HkFramePrep(TESObjectREFR*,float){return ready;}
bool HkActive(){return active;}
unsigned impulses=0;float physicalSpeed=0;
void HkApplyDriveDeltas(float forward,float left,float yaw,float,float,float,float){
    ++impulses;physicalSpeed=forward;assert(left==0 && yaw==0);
}
template<class... A>void Log(const char*,A...){}
'''

tests = r'''
int main(int argc,char** argv){
    assert(argc==2);
    haveBank=false;assert(!ResumeRaceMotion(10,20,.02f));haveBank=true;
    bank.ai=false;assert(!ResumeRaceMotion(10,20,.02f));bank.ai=true;
    bank.rideSource=2;assert(!ResumeRaceMotion(10,20,.02f));bank.rideSource=kRide_Race;
    ready=false;assert(!ResumeRaceMotion(10,20,.02f));ready=true;
    active=false;assert(!ResumeRaceMotion(10,20,.02f));active=true;
    s_hkFrame.upDot=.5f;assert(!ResumeRaceMotion(10,20,.02f));s_hkFrame.upDot=1;
    assert(!ResumeRaceMotion(10,-1,.02f) && !ResumeRaceMotion(10,49,.02f));
    assert(!ResumeRaceMotion(10,std::numeric_limits<float>::quiet_NaN(),.02f));
    assert(!ResumeRaceMotion(10,20,std::numeric_limits<float>::infinity()));
    node.m_transformWorld.translate.x=3000;assert(!ResumeRaceMotion(10,20,.02f));node.m_transformWorld.translate.x=0;
    s_hkFrame.fwdX=1;s_hkFrame.fwdY=0;assert(!ResumeRaceMotion(10,20,.02f));s_hkFrame.fwdX=0;s_hkFrame.fwdY=1;
    assert(!impulses);
    unsigned runs=0;
    for(const auto& profile:ReadProfiles(argv[1])) {
        if(profile.section!="Vehicle1" && profile.section!="Vehicle2" && profile.section!="Vehicle9" && profile.section!="Vehicle10")continue;
        params=BuildParameters(profile);
        for(float fraction:{.35f,.7f,1.0f})for(float dt:{.02f,.1f}) {
            float speed=Number(profile,"fTopSpeed")/70*fraction;
            Reset(s_dynamics,params);
            assert(ResumeRaceMotion(10,speed,dt));
            assert(physicalSpeed==speed && s_trueHorizMS==speed && s_dynamics.forward==speed);
            assert(s_dynamics.gear>=1 && s_dynamics.gear<=GearCount(params));
            for(unsigned w=0;w<4;++w)assert(fabs(s_dynamics.patch[w].wheelOmega*(w<2?params.wheelRadiusF:params.wheelRadiusR)-speed)<.001f);
            FrameInput input;input.dt=dt;input.integrate=true;input.drivetrain=true;input.engineOn=true;
            input.throttle=1;input.driveDirection=1;input.positivePowerAllowed=true;
            SetSupport(input,params,Number(profile,"fGripHard",1.1f));
            float minimum=speed;
            for(float time=0;time<3;time+=dt) {
                input.loadTargetLong=s_dynamics.contactAccelerationLong;input.loadTargetLat=s_dynamics.contactAccelerationLat;
                assert(StepFrame(s_dynamics,params,input));minimum=std::min(minimum,s_dynamics.forward);
            }
            printf("%s dt %.2f rolling %.2f minimum %.2f final %.2f\n",profile.section.c_str(),dt,speed,minimum,s_dynamics.forward);
            assert(minimum>speed*.95f);++runs;
        }
    }
    assert(runs==24);puts("PASS race-only native handoff guards, wheel/RPM/gear continuity and no lost momentum across 24 real drivetrain restarts");
}
'''

with TemporaryDirectory(prefix='race-resume-') as tmp:
    cpp = Path(tmp)/'test.cpp'
    exe = Path(tmp)/'test'
    cpp.write_text(fixture+function+tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I'+str(root), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe), str(root/'config/NewVegasDrivables.ini')], check=True)
