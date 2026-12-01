"""Production controls must retain racing pace when another cyclist passes safely."""
from pathlib import Path
import os
import subprocess
import sys
from CycleQueueHarness import fixture, root

cases=r'''
void rearSnapshot(){
 circuit(false);s_entrants=2;s_foreignCount=0;s_phase=Running;
 place(0,259,105.6f,9.24f);place(1,383,63,1.08f);
 auto& r=s_racers[1];r.brain.lane=r.brain.laneTarget=63;
 auto command=AiDriveActions(&refs[1],.02f);
 printf("rear snapshot brake %.2f throttle %.2f path %.0f blocker %u\n",command.brake,command.throttle,r.brain.pathRoom,r.brain.pathBlocker);fflush(stdout);
 assert(command.brake==0 && command.throttle>0 && command.reverse==0);
}
void playerPass(float dt,bool curve,float side,bool merge,float spacing,bool laneChange=false){
 circuit(curve);s_time=0;s_phase=Running;s_entrants=2;s_foreignCount=0;
 Car config;ConfigureCar(config,banks[1].cfg);
 float line=CycleLineOffset(s_track,10000,config);
 place(0,laneChange?9650:9000,line+(merge?0:side*spacing),10.34f);place(1,10000,line,8.2f);
 banks[1].cfg.topSpeed=9000;
 auto& r=s_racers[1];auto& player=s_racers[0];
 //start with an engaged cruising drivetrain, not a zero-rpm reset at 8 m/s.
 FrameInput warm;warm.dt=.02f;warm.integrate=warm.drivetrain=warm.engineOn=warm.positivePowerAllowed=true;
 warm.throttle=1;warm.driveDirection=1;SetSupport(warm,params,1.1f);
 for(unsigned i=0;i<2000;++i)assert(StepFrame(banks[1].dynamics,params,warm));
 auto& cruise=banks[1].dynamics;cruise.positionX=r.car.p.x/70;cruise.positionY=r.car.p.y/70;
 cruise.heading=kPi/2-r.car.heading;cruise.forward=8.2f;cruise.left=cruise.yawRate=0;
 refresh(1);
 if(laneChange){r.brain.escapeLane=line+side*spacing;r.brain.escapeUntil=11800;}
 float minimum=100,braking=0,previousLane=player.car.lateral;
 while(s_time<18 && player.car.distance<r.car.distance+400){
  refresh(0);refresh(1);
  auto command=AiDriveActions(&refs[1],dt);
  assert(!command.reverse && !r.recover && !r.brain.recoveries);
  braking+=command.brake>.2f?dt:0;
  //hold the controller command for dt; advance both vehicles on the same clock.
  //stepframe caps a single call at 1/15 second.
  for(float left=dt;left>.00001f;){
   float step=std::min(left,.02f);left-=step;
   assert(StepFrame(banks[1].dynamics,params,productionInput(banks[1],command,step)));refresh(1);
   float station=player.car.distance+10.34f*70*step;
   float lane=line+side*spacing*(merge?RaceCore::Clamp(s_time/1.2f,0,1):1);
   auto at=At(s_track,station);Point p=at.p+Point{at.forward.y,-at.forward.x,0}*lane;
   float angle=atan2(at.forward.x,at.forward.y)+atan2((lane-previousLane)/step,10.34f*70);
   previousLane=lane;
   auto& state=banks[0].dynamics;state.positionX=p.x/70;state.positionY=p.y/70;
   state.heading=kPi/2-angle;state.forward=10.34f;
   refresh(0);minimum=std::min(minimum,r.car.speed);
   assert(CycleTest::CycleBodiesSeparated(r.car,player.car));
   assert(fabs(r.car.lateral)+r.car.halfLength<s_track.halfWidth);
   s_time+=step;
  }
 }
 printf("player pass dt %.2f curve %u side %.0f merge %u spacing %.0f change %u: minimum %.2f brake %.2fs time %.2f player %.0f npc %.0f\n",
  dt,curve,side,merge,spacing,laneChange,minimum,braking,s_time,player.car.distance,r.car.distance);fflush(stdout);
 assert(player.car.distance>r.car.distance+400 && minimum>6.5f && braking<.5f);
}
void contactQueue(float dt,bool stationary){
 circuit(false);s_time=0;s_phase=Running;s_entrants=3;s_foreignCount=0;
 place(0,12000,0);place(1,10000,0);place(2,9894,17);
 auto& a=s_racers[1];auto& b=s_racers[2];
 bool clear=false;float gap=a.car.distance-b.car.distance;
 while(s_time<15 && b.car.distance<10400){
  for(unsigned i=1;i<3;++i)refresh(i);
  for(unsigned i=stationary?2:1;i<3;++i){auto command=AiDriveActions(&refs[i],dt);
   assert(!s_racers[i].recover && !s_racers[i].brain.recoveries);
   assert(StepFrame(banks[i].dynamics,params,productionInput(banks[i],command,dt)));
  }
  for(unsigned i=1;i<3;++i){refresh(i);
   assert(fabs(s_racers[i].car.lateral)+s_racers[i].car.halfLength<s_track.halfWidth);
  }
  bool separated=CycleTest::CycleBodiesSeparated(a.car,b.car);
  if(clear)assert(separated);else assert(a.car.distance-b.car.distance>=gap-.01f);
  clear=clear||separated;gap=a.car.distance-b.car.distance;
  s_time+=dt;
 }
 printf("contact queue dt %.2f stationary %u: positions %.1f/%.1f clear %u time %.2f\n",dt,stationary,a.car.distance,b.car.distance,clear,s_time);fflush(stdout);
 assert(clear && b.car.distance>=10400);
}
void contactDirections(){
 circuit(false);s_entrants=2;s_foreignCount=0;s_phase=Running;
 place(0,10000,0);place(1,9894,17);
 Car front=s_racers[0].car,back=s_racers[1].car;
 assert(CyclePathRoom(s_track,back,&front,1,17,2.5f,450)==0);
 assert(CyclePathRoom(s_track,back,&front,1,17,-.9f,450,true)==450);
 assert(CyclePathRoom(s_track,front,&back,1,0,-.9f,450,true)==0);
 //a spun bicycle facing rearward must not ignore a rider approaching from behind.
 front.heading+=kPi;back.distance=9840;back.p=At(s_track,9840).p;back.speed=8;
 assert(CyclePathRoom(s_track,front,&back,1,0,2.5f,450)<100);
 //ending beyond an overtaker still crosses its lane on the way there.
 place(0,9827,90,10.34f);place(1,10000,0,8.2f);
 assert(CyclePathRoom(s_track,s_racers[1].car,&s_racers[0].car,1,300,8.2f,1800)<1800);
 printf("contact direction checks passed\n");
}
int main(int argc,char** argv){assert(argc==3);bool found=false;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;params=BuildParameters(profile);params.frontDistance=params.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  params.wheelRadiusF=params.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  if(atoi(argv[2])==0)rearSnapshot();
  if(atoi(argv[2])==4)contactDirections();
  if(atoi(argv[2])==1)for(float dt:{.02f,.1f})for(bool curve:{false,true})for(float side:{-1.f,1.f})for(bool merge:{false,true})for(float spacing:{90.f,120.f})playerPass(dt,curve,side,merge,spacing);
  if(atoi(argv[2])==2)for(float dt:{.02f,.1f})for(bool stationary:{false,true})contactQueue(dt,stationary);
  if(atoi(argv[2])==3)for(float dt:{.02f,.1f})for(bool curve:{false,true})for(float side:{-1.f,1.f})playerPass(dt,curve,side,false,120,true);
 }
 assert(found);
}
'''
out=Path(os.environ.get('CYCLE_YIELD_OUT',root/'build/cycle_yield_20260915/production'))
out.mkdir(parents=True,exist_ok=True)
cpp=out/'yield.cpp';exe=out/'yield'
cpp.write_text(fixture.replace('int main(int argc,char** argv){assert(argc==2);bool found=false;',
                               'int queue_main(int argc,char** argv){assert(argc==2);bool found=false;')+cases)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
               '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
for case in sys.argv[1:] or ['0','1','2','3','4']:
    subprocess.run([str(exe),str(root/'config/NewVegasDrivables.ini'),case],check=True)
