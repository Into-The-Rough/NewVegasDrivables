"""check loaded-road braking with production vehicle profiles and DynamicsCore."""
import ast
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

root=Path(__file__).resolve().parents[1]
tree=ast.parse((root/'tests/RaceStreamingHarness.py').read_text())
fixture=next(ast.literal_eval(n.value) for n in tree.body
             if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name) and t.id=='fixture' for t in n.targets))
includes='\n'.join(re.findall(r'^#include .*$',fixture,re.M))
fixture=re.sub(r'^#include .*\n','',fixture,flags=re.M)
source=(root/'drivables/Racing.cpp').read_text()


def function(name):
    start=re.search(r'\bstatic (?:void|float|bool|Command) '+name+r'\([^;{}]*\)\s*\{',source).start()
    brace=source.index('{',start)
    depth=1
    for end in range(brace+1,len(source)):
        depth+=(source[end]=='{')-(source[end]=='}')
        if not depth:
            return source[start:end+1]
    raise AssertionError(name)


tests=r'''
void run(const char* config){
    s_track.count=4;s_track.length=400000;s_track.halfWidth=768;
    s_track.points[0]={0,2048,0};s_track.points[1]={100000,2048,0};
    s_track.points[2]={100000,102048,0};s_track.points[3]={0,102048,0};
    for(const auto& profile:ReadProfiles(config)){
        if(profile.section!="Vehicle1" && profile.section!="Vehicle2"
            && profile.section!="Vehicle9" && profile.section!="Vehicle10")continue;
        auto p=BuildParameters(profile);
        for(float dt:{.02f,.1f})for(bool moving:{false,true})for(bool drafting:{false,true}){
            Racer r;r.car.p={2048,2048,0};r.car.distance=2048;r.car.heading=kPi/2;
            r.car.topSpeed=Number(profile,"fTopSpeed")/kUnits;
            r.car.draft=drafting?1.0f:0.0f;
            r.car.wheelbase=(p.frontDistance+p.rearDistance)*kUnits;
            r.car.halfLength=std::max(150.0f,r.car.wheelbase*.65f);
            r.car.halfWidth=p.halfTrack*kUnits+20;r.car.present=true;
            attach(r.car.p);
            DrivingDynamics::State state;Reset(state,p);
            state.positionX=r.car.p.x/kUnits;state.positionY=r.car.p.y/kUnits;
            state.forward=moving?r.car.topSpeed:0;
            for(int w=0;w<4;++w)state.patch[w].wheelOmega=state.forward/(w<2?p.wheelRadiusF:p.wheelRadiusR);
            DrivingDynamics::FrameInput input;input.dt=dt;input.integrate=input.drivetrain=input.engineOn=true;
            SetSupport(input,p,Number(profile,"fGripHard",1.1f));
            float maxFront=0;unsigned held=0;
            for(float t=0;t<40;t+=dt){
                s_time=t;
                r.car.p={state.positionX*kUnits,state.positionY*kUnits,0};
                r.car.distance=r.car.p.x;r.car.speed=state.forward;
                UpdateRoad(r,dt);auto cmd=RoadCommand(r,nullptr,0,dt);
                assert(!cmd.recover && cmd.reverse==0 && r.vehicle==10 && r.car.present);
                input.throttle=cmd.throttle;input.brake=cmd.brake;
                input.positivePowerAllowed=cmd.throttle>0;input.driveDirection=1;
                input.loadTargetLong=state.contactAccelerationLong;
                input.loadTargetLat=state.contactAccelerationLat;
                auto draftParams=p;draftParams.aeroDrag*=1-kDraftDragReduction*r.car.draft;
                assert(StepFrame(state,draftParams,input));
                maxFront=std::max(maxFront,state.positionX*kUnits+r.car.halfLength);
                assert(maxFront<12288);
                if(t>30){assert(std::fabs(state.forward)<.2f && cmd.throttle==0 && cmd.brake==1);++held;}
            }
            assert(held && r.roadWaiting && !retirements && !spawns);
            attach(r.car.p);r.roadCheck=0;UpdateRoad(r,dt);
            auto cmd=RoadCommand(r,nullptr,0,dt);
            assert(cmd.throttle>.9f && cmd.brake==0 && !r.roadWaiting);
            printf("PASS %s dt %.2f moving %d draft %d: stopped %.1fu before edge, held brake, resumed without respawn\n",
                profile.section.c_str(),dt,moving,drafting,12288-maxFront);
        }
    }
}
'''

with TemporaryDirectory(prefix='race-braking-') as tmp:
    cpp=Path(tmp)/'test.cpp'
    exe=Path(tmp)/'test'
    cpp.write_text(includes+'\n#define main FleetMain\n#include "tests/FleetCalibration.cpp"\n#undef main\n'+
                   'namespace RaceFixture { using RaceCore::Clamp;\n'+fixture+
                   function('CycleFinish')+function('WantsCycleSprint')+
                   function('RoadSpeed')+function('UpdateRoad')+function('RoadCommand')+tests+'}\n'+
                   'int main(int argc,char** argv){assert(argc==2);RaceFixture::run(argv[1]);}\n')
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
                    '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe),str(root/'config/NewVegasDrivables.ini')],check=True)
