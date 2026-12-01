"""Race pace and post-crash recovery through production controls and bicycle inputs."""
from pathlib import Path
import os
import subprocess
import sys
from CycleQueueHarness import fixture, root

cases=r'''
unsigned failures=0;
void check(bool okay,const char* message){if(!okay){fprintf(stderr,"FAIL %s\n",message);++failures;}}
void stepRacer(float dt){
 auto action=AiDriveActions(&refs[1],dt);
 for(float left=dt;left>.00001f;){float step=std::min(left,.02f);left-=step;
  auto input=productionInput(banks[1],action,step);
  assert(input.brake==action.brake && input.throttle==fabs(action.throttle-action.reverse));
  assert(StepFrame(banks[1].dynamics,params,input));refresh(1);
  auto& c=s_racers[1].car;auto at=At(s_track,c.distance);
  float angle=Angle(c.heading-atan2(at.forward.x,at.forward.y));
  float width=c.halfWidth*fabs(cos(angle))+c.halfLength*fabs(sin(angle));
  assert(fabs(c.lateral)+width<s_track.halfWidth);
 }
 assert(!s_racers[1].recover && !s_racers[1].brain.recoveries);
 s_time+=dt;
}
void alone(bool curve){
 circuit(curve);s_time=0;s_phase=Running;s_entrants=2;s_foreignCount=0;
 if(curve){for(unsigned i=0;i<s_track.count;++i)s_track.points[i]=s_track.points[i]*(2000.f/3500);s_track.length*=2000.f/3500;}
 for(auto& have:FlightQuery::haveBounds)have=false;
 place(0,18000,0);refs[0].loaded=false;s_racers[0].car.present=false;
 place(1,10000,0);s_racers[1].brain.personality={.5f,.5f,.5f,.5f};
}
void corner(float dt){
 alone(true);float speed=0,target=0,seconds=0,braking=0;
 while(s_time<40){stepRacer(dt);auto& r=s_racers[1];
  if(s_time>15){speed+=r.car.speed*dt;target+=Pace(s_track,r.car.distance,r.car,r.brain.personality)*dt;seconds+=dt;braking+=r.command.brake>.05f?dt:0;}
 }
 printf("corner dt %.2f: speed %.3f target %.3f deficit %.3f brake %.2fs\n",dt,speed/seconds,target/seconds,(target-speed)/seconds,braking);fflush(stdout);
 check((target-speed)/seconds<.20f,"sustained corner pace must track the safe target within 0.2 m/s");
}
void recovery(float dt,float angle){
 alone(false);auto& r=s_racers[1];auto& state=banks[1].dynamics;
 state.heading-=angle;refresh(1);
 r.brain.backing=true;r.brain.backStart=r.car.distance;r.brain.backMinimum=120;
 r.brain.lastPosition=r.car.p;r.brain.positionRead=true;
 float start=r.car.distance,backTime=0,maxBack=0,physicalBack=0;bool ended=false;
 while(s_time<15){auto before=r.car.p;bool backing=r.brain.backing;stepRacer(dt);
  if(backing){backTime+=dt;physicalBack+=Distance(before,r.car.p);maxBack=std::max(maxBack,backTime);}
  else{ended=true;backTime=0;}
  if(ended && r.car.distance>start+500 && r.car.speed>4)break;
 }
 printf("recovery dt %.2f angle %.2f: reverse %.2fs physical %.0f station %.0f time %.2f speed %.2f\n",dt,angle,maxBack,physicalBack,r.car.distance-start,s_time,r.car.speed);fflush(stdout);
 check(ended && maxBack<5 && r.car.distance>start+500 && r.car.speed>4,"a turned-around bike must finish repositioning and rejoin promptly");
}
void roadStop(float dt){
 alone(false);while(s_time<15)stepRacer(dt);
 auto& r=s_racers[1];assert(r.brain.pedal>.9f && r.car.speed>8);
 float start=r.car.distance,speed=r.car.speed;r.roadSpeed=0;
 for(unsigned i=0;i<unsigned(5/dt);++i){stepRacer(dt);assert(r.command.brake==1 && r.command.throttle==0 && r.command.reverse==0);}
 assert(fabs(r.car.speed)<.2f && r.car.distance-start<(speed*speed/6+1)*kUnits);
 r.roadSpeed=48;stepRacer(dt);assert(r.command.throttle>.9f && r.command.brake==0);
 printf("road stop dt %.2f: held and resumed after %.0f units\n",dt,r.car.distance-start);
}
int main(int argc,char** argv){assert(argc==2);bool found=false;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;params=BuildParameters(profile);params.frontDistance=params.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  params.wheelRadiusF=params.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  auto pursuit=params;RaceCycle::ApplyEffort(pursuit,1,false,kCatchupMax);
  auto ordinary=RunDrive(params,1.1f,false,0,60),helped=RunDrive(pursuit,1.1f,false,0,60);
  printf("physical catchup: normal %.3f helped %.3f m/s gain %.2f percent\n",ordinary.speed,helped.speed,100*(helped.speed/ordinary.speed-1));
  assert(!ordinary.bad && !helped.bad && helped.speed>ordinary.speed && helped.speed/ordinary.speed<1.061f);
  for(float dt:{.02f,.1f}){corner(dt);for(float angle:{0.f,2.9f,-2.9f})recovery(dt,angle);roadStop(dt);}
  alone(false);auto& r=s_racers[1];r.brain.backing=true;r.brain.backStart=r.car.distance;r.brain.backMinimum=120;
  r.car.speed=-.9f;r.brain.positionRead=true;r.brain.lastPosition=r.car.p;
  for(unsigned i=0;i<100;++i){AiDriveActions(&refs[1],.1f);assert(r.brain.backing && r.brain.backTravel==0);}
 }
 assert(found);return failures?1:0;
}
'''
out=Path(os.environ.get('CYCLE_RACECRAFT_OUT',root/'build/cycle_racecraft_20260916/production'))
out.mkdir(parents=True,exist_ok=True)
cpp=out/'racecraft.cpp';exe=out/'racecraft'
cpp.write_text(fixture.replace('int main(int argc,char** argv){assert(argc==2);bool found=false;',
                               'int queue_main(int argc,char** argv){assert(argc==2);bool found=false;')+cases)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
               '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe),sys.argv[1] if len(sys.argv)>1 else str(root/'config/NewVegasDrivables.ini')],check=True)
