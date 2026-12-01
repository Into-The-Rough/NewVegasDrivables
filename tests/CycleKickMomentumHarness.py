"""Keep kick exchanges out of the production bicycle throttle/brake inputs."""
from pathlib import Path
import os
import subprocess
from CycleQueueHarness import fixture, extract, race, root

adapter = r'''
namespace Racing {
using NiVector3=Point;
bool s_kickDown=false,s_kickRequested=false;
int s_kickSide=0;
bool CameraAimRay(NiVector3& origin,NiVector3& direction){origin={};direction={0,1,0};return true;}
'''+extract(race,'void RiderControls(')+r'''
}
'''
cases = r'''
struct Result {float speed=0,braking=0;};
Result ride(float dt,float speed,unsigned rider,unsigned mode){
 circuit(false);s_time=0;s_phase=Running;s_entrants=2;s_foreignCount=0;
 place(1-rider,18000,0);place(rider,10000,0,speed);
 auto& r=s_racers[rider];auto& bank=banks[rider];auto& state=bank.dynamics;
 FrameInput warm;warm.dt=.02f;warm.integrate=warm.drivetrain=warm.engineOn=warm.positivePowerAllowed=true;
 warm.throttle=1;warm.driveDirection=1;SetSupport(warm,params,1.1f);
 for(unsigned i=0;i<2000;++i)assert(StepFrame(state,params,warm));
 state.positionX=r.car.p.x/70;state.positionY=r.car.p.y/70;state.heading=kPi/2-r.car.heading;
 state.forward=speed;state.left=state.yawRate=0;refresh(rider);
 RaceStrike::State other;
 if(mode==1 || mode==3)RaceStrike::Begin(r.strike,1-rider+1,1);
 if(mode>=2){RaceStrike::Begin(other,r.vehicle,-1);assert(RaceStrike::Hit(other,r.strike));}
 if(mode==3)assert(RaceStrike::Hit(r.strike,other));
 Result result;
 while(s_time<1.4f){
  DriveActions actions;
  if(rider)actions=AiDriveActions(&refs[rider],dt);else actions.throttle=1;
  RiderControls(r.vehicle,actions,false);
  result.braking+=actions.brake*dt;
  for(float left=dt;left>.00001f;){float step=std::min(left,.02f);left-=step;
   auto input=productionInput(bank,actions,step,rider!=0);
   assert(input.brake==actions.brake && input.throttle==fabs(actions.throttle-actions.reverse));
   assert(StepFrame(state,params,input));refresh(rider);s_time+=step;
  }
  RaceStrike::Advance(r.strike,dt);
 }
 result.speed=r.car.speed;return result;
}
int main(int argc,char** argv){assert(argc==2);bool found=false,ok=true;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;params=BuildParameters(profile);params.frontDistance=params.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  params.wheelRadiusF=params.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  for(float dt:{.02f,.1f})for(float speed:{6.f,10.f})for(unsigned rider:{0u,1u}){
   Result baseline=ride(dt,speed,rider,0);
   for(unsigned mode:{1u,2u,3u}){
    Result kick=ride(dt,speed,rider,mode);
    printf("kick momentum dt %.2f speed %.0f npc %u mode %u: control %.3f kick %.3f added brake %.3f\n",
     dt,speed,rider,mode,baseline.speed,kick.speed,kick.braking-baseline.braking);
    ok=ok && fabs(kick.speed-baseline.speed)<.001f && kick.braking==baseline.braking;
   }
  }
 }
 fflush(stdout);assert(found && ok);
}
'''
out=Path(os.environ.get('CYCLE_KICK_MOMENTUM_OUT',root/'build/cycle_kick_momentum_20260916'))
out.mkdir(parents=True,exist_ok=True)
cpp=out/'momentum.cpp';exe=out/'momentum'
source=fixture.replace('int main(int argc,char** argv){assert(argc==2);bool found=false;',
                       'int queue_main(int argc,char** argv){assert(argc==2);bool found=false;')
source=source.replace('const DriveActions& s_actions,float dt){','const DriveActions& s_actions,float dt,bool ai=true){')
source=source.replace('bool s_aiDriving=true,s_engineOn=true','bool s_aiDriving=ai,s_engineOn=true')
cpp.write_text(source+adapter+cases)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
                '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe),str(root/'config/NewVegasDrivables.ini')],check=True)
