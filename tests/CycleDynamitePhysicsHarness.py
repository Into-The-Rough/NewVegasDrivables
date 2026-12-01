"""Drive pickup/hazard intentions through production controls, steering and drivetrain."""
from pathlib import Path
import subprocess
import sys
from CycleQueueHarness import fixture, root

cases = r'''
#include <cstring>
const char* coursePath; bool tightCircle=false;
void pack(float dt,bool items,bool curve){
 circuit(curve);
 if(curve && !tightCircle){s_track={};FILE* route=fopen(coursePath,"r");assert(route);char line[512];unsigned count;
  while(fgets(line,sizeof line,route)){
   if(sscanf(line,"track %u %f %f",&count,&s_track.length,&s_track.halfWidth)==3)continue;
   if(!strncmp(line,"point ",6)){auto& p=s_track.points[s_track.count++];assert(sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);p.z=0;}
  }fclose(route);BuildLine(s_track);
 }
 s_time=0;s_phase=Running;s_entrants=8;s_foreignCount=0;
 Dynamite::enabled=items;Dynamite::pickupCount=4;Dynamite::threatCount=0;
 for(unsigned j=0;j<4;++j){auto& p=Dynamite::pickups[j];p={};p.distance=11500+j*2200;p.lateral=j%2?140:-140;
  auto at=At(s_track,p.distance);p.p=at.p+Point{at.forward.y,-at.forward.x,0}*p.lateral;p.forward=at.forward;
 }
 for(unsigned i=0;i<8;++i){
  place(i,10000-i*260,(i%2?1:-1)*110,8);Dynamite::hands[i]={};
  auto& state=banks[i].dynamics;
  FrameInput warm;warm.dt=.02f;warm.integrate=warm.drivetrain=warm.engineOn=warm.positivePowerAllowed=true;
  warm.throttle=1;warm.driveDirection=1;SetSupport(warm,params,1.1f);
  for(unsigned n=0;n<2000;++n)assert(StepFrame(state,params,warm));
  state.positionX=s_racers[i].car.p.x/70;state.positionY=s_racers[i].car.p.y/70;state.heading=kPi/2-s_racers[i].car.heading;
  state.forward=8;state.left=state.yawRate=0;refresh(i);
 }
 unsigned claims=0,releases=0;float minSpeed=100;Point before[8];
 while(s_time<24){
  for(unsigned i=0;i<8;++i){auto& r=Dynamite::riders[i];r.car=s_racers[i].car;r.previous=r.car.p;
   r.eligible=r.continuous=true;r.slot=i;r.lap=0;before[i]=r.car.p;
  }
  if(items && s_time>8 && s_time<9.5f){Dynamite::threatCount=1;
   auto p=At(s_track,s_racers[0].car.distance+800).p;
   p.x+=300;Dynamite::threats[0]={p,{},9.5f-s_time,750,true};
  }else Dynamite::threatCount=0;
  DriveActions actions[8];
  for(unsigned i=0;i<8;++i){
   if(i) actions[i]=AiDriveActions(&refs[i],dt);
   else {Car others[7];for(unsigned j=1;j<8;++j)others[j-1]=s_racers[j].car;
    auto c=RoadCommand(s_racers[0],others,7,dt);actions[0].throttle=c.throttle;actions[0].brake=c.brake;actions[0].steer=c.steer;actions[0].analogueSteer=true;
   }
   if(actions[i].reverse!=0 || s_racers[i].recover)fprintf(stderr,"recovery dt %.2f items %u curve %u t %.2f rider %u distance %.1f lane %.1f speed %.2f reverse %.2f recover %u room %.1f\n",dt,items,curve,s_time,i,s_racers[i].car.distance,s_racers[i].car.lateral,s_racers[i].car.speed,actions[i].reverse,s_racers[i].recover,s_racers[i].brain.pathRoom);
   assert(actions[i].reverse==0 && !s_racers[i].recover);
  }
  for(float left=dt;left>.00001f;){float step=std::min(left,.02f);left-=step;
   for(unsigned i=0;i<8;++i){auto input=productionInput(banks[i],actions[i],step);assert(StepFrame(banks[i].dynamics,params,input));refresh(i);}
   for(unsigned i=0;i<8;++i){auto& car=s_racers[i].car;
    auto at=At(s_track,car.distance);float angle=car.heading-atan2(at.forward.x,at.forward.y);
    float width=fabs(cos(angle))*car.halfWidth+fabs(sin(angle))*car.halfLength;
    assert(fabs(car.lateral)+width<s_track.halfWidth);
    for(unsigned j=i+1;j<8;++j)assert(CycleTest::CycleBodiesSeparated(car,s_racers[j].car));
   }
  }
  s_time+=dt;
  for(unsigned i=0;i<8;++i){auto& r=Dynamite::riders[i];r.car=s_racers[i].car;r.previous=before[i];
   minSpeed=std::min(minSpeed,r.car.speed);
  }
  if(items)for(unsigned p=0;p<Dynamite::pickupCount;++p){
   int winner=RaceDynamite::Collect(Dynamite::pickups[p],Dynamite::riders,Dynamite::hands,8,s_time,dt);
   if(winner>=0){++claims;printf("pickup %u rider %d t %.2f\n",p,winner,s_time);}
  }
  for(unsigned i=0;i<8;++i){auto& h=Dynamite::hands[i];
   if(h.phase==RaceDynamite::Armed)RaceDynamite::Begin(h,i%2?1:-1);
   if(RaceDynamite::Step(h,dt,true,false,true,2.5f).fire)++releases;
  }
 }
 printf("dynamite pack dt %.2f enabled %u curve %u claims %u releases %u min speed %.2f\n",dt,items,curve,claims,releases,minSpeed);fflush(stdout);
 assert(minSpeed>5 && (!items || (claims>=4 && releases>=4)));
 for(unsigned i=0;i<8;++i)assert(s_racers[i].car.distance>15000-i*260);
}
int main(int argc,char** argv){assert(argc>=3);coursePath=argv[2];tightCircle=argc>3;bool found=false;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;params=BuildParameters(profile);params.frontDistance=params.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  params.wheelRadiusF=params.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  for(float dt:{.02f,.1f})for(bool items:{false,true})for(bool curve:{false,true})pack(dt,items,curve);
 }assert(found);
}
'''
out = root / 'build/cycle_dynamite_20260916'
out.mkdir(parents=True, exist_ok=True)
source = fixture.replace('int main(int argc,char** argv){assert(argc==2);bool found=false;',
                         'int queue_main(int argc,char** argv){assert(argc==2);bool found=false;')
cpp=out/'physics.cpp';exe=out/'physics'
cpp.write_text(source+cases)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
                '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
subprocess.run([str(exe),str(root/'config/NewVegasDrivables.ini'),'/mnt/d/plugins/esp-mcp-server/courses/mojave_cycle/config/drivables/races/mojave_cycle.txt']+sys.argv[1:],check=True)
