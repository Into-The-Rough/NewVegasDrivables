"""A sudden NPC obstruction must not turn a rolling race pack into a reversing queue."""
from pathlib import Path
import os
import subprocess
import sys
from CycleQueueHarness import fixture, root

cases=r'''
void rolling(unsigned i,float station,float lane,float speed){
 place(i,station,lane,speed);auto& r=s_racers[i];auto& state=banks[i].dynamics;
 FrameInput warm;warm.dt=.02f;warm.integrate=warm.drivetrain=warm.engineOn=warm.positivePowerAllowed=true;
 warm.throttle=1;warm.driveDirection=1;SetSupport(warm,params,1.1f);
 for(unsigned n=0;n<2000;++n)assert(StepFrame(state,params,warm));
 state.positionX=r.car.p.x/70;state.positionY=r.car.p.y/70;state.heading=kPi/2-r.car.heading;
 state.forward=speed;state.left=state.yawRate=0;refresh(i);
}
void incident(float dt,bool curve,float creep,bool reverseOrder){
 circuit(curve);s_time=0;s_phase=Running;s_entrants=8;s_foreignCount=0;
 for(auto& have:FlightQuery::haveBounds)have=false;
 place(0,18000,0);place(1,10000,0,creep);
 if(!creep){auto at=At(s_track,10000);auto p=s_racers[1].car.p;
  banks[1].driving=false;refs[1].rotation.z=s_racers[1].car.heading-kPi/2;
  float x=74*fabs(at.forward.x)+44*fabs(at.forward.y),y=74*fabs(at.forward.y)+44*fabs(at.forward.x);
  FlightQuery::haveBounds[1]=true;FlightQuery::minimum[1]={p.x-x,p.y-y,0};FlightQuery::maximum[1]={p.x+x,p.y+y,70};
  refresh(1);
 }
 //the curved parked aabb encloses a larger footprint; leave physical turning room.
 float approach=curve?650:325;
 rolling(2,10300,-95,5);rolling(3,10000-approach,-60,6);rolling(4,10000-approach,60,6);
 rolling(5,9650-approach,-55,6);rolling(6,9650-approach,80,6);rolling(7,9300-approach,-40,6);
 for(unsigned i=3;i<8;++i){auto& b=s_racers[i].brain;b.tactic=Tactic::Pass;
  b.rival=i==3?3:i==4?2:i==5?4:i==6?5:6;b.passSide=i==4||i==6?1:-1;
 }
 float minimum[8],reaction[8],backTime[8]{};bool reacted[8]{};
 for(unsigned i=0;i<8;++i){minimum[i]=100;reaction[i]=100;}
 unsigned passed=0;DriveActions commands[8];
 while(s_time<20 && passed<5){
  for(unsigned i=0;i<8;++i)refresh(i);
  for(unsigned n=2;n<8;++n){unsigned i=reverseOrder?9-n:n;
   commands[i]=AiDriveActions(&refs[i],dt);
   auto& r=s_racers[i];assert(!r.recover && !r.brain.recoveries);
   if(!reacted[i] && fabs(commands[i].steer)>.1f){reaction[i]=s_time;reacted[i]=true;}
   if(r.brain.backing)backTime[i]+=dt;
  }
  for(float left=dt;left>.00001f;){float step=std::min(left,.02f);left-=step;
   for(unsigned i=2;i<8;++i){auto input=productionInput(banks[i],commands[i],step);
    assert(input.brake==commands[i].brake && input.throttle==fabs(commands[i].throttle-commands[i].reverse));
    assert(StepFrame(banks[i].dynamics,params,input));refresh(i);
   }
   if(creep){auto& r=s_racers[1];auto at=At(s_track,r.car.distance+creep*70*step);
    auto& state=banks[1].dynamics;state.positionX=at.p.x/70;state.positionY=at.p.y/70;
    state.heading=kPi/2-atan2(at.forward.x,at.forward.y);refresh(1);
   }
   for(unsigned i=2;i<8;++i){auto& car=s_racers[i].car;minimum[i]=std::min(minimum[i],car.speed);
    assert(fabs(car.lateral)+car.halfLength<s_track.halfWidth);
    for(unsigned j=1;j<i;++j){
     if(!CycleTest::CycleBodiesSeparated(car,s_racers[j].car))fprintf(stderr,"incident overlap t %.2f pair %u/%u d %.1f/%.1f lane %.1f/%.1f speed %.2f/%.2f target %.1f/%.1f\n",s_time,i,j,car.distance,s_racers[j].car.distance,car.lateral,s_racers[j].car.lateral,car.speed,s_racers[j].car.speed,s_racers[i].brain.laneTarget,s_racers[j].brain.laneTarget);
     assert(CycleTest::CycleBodiesSeparated(car,s_racers[j].car));
    }
   }
   s_time+=step;
  }
  passed=0;for(unsigned i=3;i<8;++i)if(s_racers[i].car.distance>s_racers[1].car.distance+300)++passed;
 }
 printf("incident dt %.2f curve %u creep %.1f reverse-order %u: %u passed %.2fs\n",dt,curve,creep,reverseOrder,passed,s_time);
 for(unsigned i=3;i<8;++i)printf("rider %u minimum %.2f reaction %.2f backing %.2fs d %.0f lane %.1f\n",i,minimum[i],reaction[i],backTime[i],s_racers[i].car.distance,s_racers[i].car.lateral);
 fflush(stdout);
 assert(passed==5 && s_time<10);
 for(unsigned i=3;i<8;++i)assert(minimum[i]>5 && backTime[i]==0 && reaction[i]<=dt);
}
int main(int argc,char** argv){assert(argc==3);bool found=false;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;params=BuildParameters(profile);params.frontDistance=params.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  params.wheelRadiusF=params.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  for(float dt:{.02f,.1f})for(bool curve:{false,true})for(bool order:{false,true})incident(dt,curve,atof(argv[2]),order);
 }
 assert(found);
}
'''
out=Path(os.environ.get('CYCLE_MOMENTUM_OUT',root/'build/cycle_momentum_20260916/production'))
out.mkdir(parents=True,exist_ok=True)
cpp=out/'momentum.cpp';exe=out/'momentum'
cpp.write_text(fixture.replace('int main(int argc,char** argv){assert(argc==2);bool found=false;',
                               'int queue_main(int argc,char** argv){assert(argc==2);bool found=false;')+cases)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
               '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
for case in sys.argv[1:] or ['0','1']:
    subprocess.run([str(exe),str(root/'config/NewVegasDrivables.ini'),case],check=True)
