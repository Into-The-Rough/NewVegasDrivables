"""Replay crash-adjacent controller failures through the production input extraction."""
from pathlib import Path
import os
import subprocess
import sys
from CycleQueueHarness import fixture, root

cases=r'''
void crashedQueue(float dt,unsigned scenario,bool curve){
 circuit(curve);s_time=0;s_phase=Running;s_entrants=3;s_foreignCount=0;
 for(auto& have:FlightQuery::haveBounds)have=false;
 place(0,10000,60);place(1,9827,0);place(2,9720,160);
 auto& r=s_racers[1];auto& bank=banks[1];
 r.brain.tactic=Tactic::Pass;r.brain.rival=3;r.brain.passSide=1;
 if(scenario==1){
  //the leader crashes facing the opposite direction; its last riding heading is stale.
  banks[0].driving=false;refs[0].rotation.z=s_racers[0].car.heading-kPi/2+kPi;
  auto p=refs[0].position;
  FlightQuery::haveBounds[0]=true;FlightQuery::minimum[0]={p.x-70,p.y-40,4};FlightQuery::maximum[0]={p.x+70,p.y+40,68};
  assert(ReadCar(s_racers[0]));
  assert(fabs(Angle(s_racers[0].car.heading-atan2(At(s_track,10000).forward.x,At(s_track,10000).forward.y)))<.01f);
  auto f=At(s_track,10000).forward;
  assert(s_racers[0].car.halfLength>=fabs(f.x)*70+fabs(f.y)*40-.01f);
 }
 if(scenario==2||scenario==7){place(0,scenario==7?15000:10500,0);place(1,9827,0);place(2,9400,160);}
 if(scenario==3){place(0,12000,0);place(1,9827,-500);place(2,9400,160);
  r.brain.tactic=Tactic::Pass;r.brain.rival=1;r.brain.passSide=1;}
 if(scenario==4||scenario==5){place(0,12000,0);place(1,9827,-317);place(2,9400,160);
  bank.dynamics.heading+=scenario==4?-1.8f:1.8f;r.brain.tactic=Tactic::Pass;r.brain.rival=1;r.brain.passSide=1;}
 bool reversed=false;unsigned backs=0;bool wasBack=false;float worstOutside=500;
 while(s_time<40 && r.car.distance<10300){
  for(unsigned i=0;i<s_entrants;++i)refresh(i);
  auto actions=AiDriveActions(&refs[1],dt);
  assert(!r.recover && !r.brain.recoveries);
  if(r.brain.backing&&!wasBack)++backs;wasBack=r.brain.backing;
  reversed=reversed||actions.reverse>0;
  auto before=bank.dynamics;
  assert(StepFrame(bank.dynamics,params,productionInput(bank,actions,dt)));
  //an unmodelled physical snag rejects forward motion until the bike backs away.
  //this tests feedback from actual motion, not an invented havok contact solver.
  if((scenario==2||scenario==7) && !reversed && actions.throttle>0){
   bank.dynamics.positionX=before.positionX;bank.dynamics.positionY=before.positionY;
   bank.dynamics.forward=bank.dynamics.left=bank.dynamics.yawRate=0;
  }
  refresh(1);
  for(unsigned i:{0u,2u})assert(CycleTest::CycleBodiesSeparated(r.car,s_racers[i].car));
  if(scenario==3){assert(fabs(r.car.lateral)<=worstOutside+.1f);worstOutside=std::max(360.f,std::fabs(r.car.lateral));}
  else assert(fabs(r.car.lateral)+r.car.halfLength<s_track.halfWidth);
  s_time+=dt;
 }
 printf("crash dt %.2f scenario %u curve %u: d %.1f lat %.1f speed %.2f rival %u path %.0f reversed %u backs %u time %.2f\n",
  dt,scenario,curve,r.car.distance,r.car.lateral,r.car.speed,r.brain.rival,r.brain.pathRoom,reversed,backs,s_time);fflush(stdout);
 assert(r.car.distance>=10300 && backs<=3);
 if(scenario==2||scenario==7)assert(reversed);
}
void wreckPack(float dt,bool curve){
 circuit(curve);s_time=0;s_phase=Running;s_entrants=8;s_foreignCount=0;
 for(auto& have:FlightQuery::haveBounds)have=false;
 for(unsigned i=0;i<8;++i)place(i,10000-173*i,0);
 auto p=refs[0].position;banks[0].driving=false;s_racers[0].progress.dnf=true;
 refs[0].rotation.z+=kPi/2;
 FlightQuery::haveBounds[0]=true;FlightQuery::minimum[0]={p.x-70,p.y-20,p.z-5};FlightQuery::maximum[0]={p.x+70,p.y+70,p.z+25};
 Car body;body.p={p.x,p.y+25,p.z};body.heading=0;body.halfWidth=70;body.halfLength=45;
 unsigned passed=0,backs[8]{};bool backing[8]{};
 while(s_time<90 && passed<7){
  for(unsigned i=0;i<8;++i)refresh(i);
  for(unsigned i=1;i<8;++i){
   auto& r=s_racers[i];auto actions=AiDriveActions(&refs[i],dt);
   if(r.brain.backing&&!backing[i])++backs[i];backing[i]=r.brain.backing;
   assert(!r.recover && !r.brain.recoveries);
   auto input=productionInput(banks[i],actions,dt);auto profile=params;
   RaceCycle::ApplyEffort(profile,CycleEffort(r.brain.personality));
   assert(StepFrame(banks[i].dynamics,profile,input));
  }
  for(unsigned i=1;i<8;++i)refresh(i);
  passed=0;
  for(unsigned i=1;i<8;++i){
   auto& car=s_racers[i].car;if(car.distance>10300)++passed;
   assert(CycleTest::CycleBodiesSeparated(car,body));
   assert(fabs(car.lateral)+car.halfLength<s_track.halfWidth);
   for(unsigned j=i+1;j<8;++j)assert(CycleTest::CycleBodiesSeparated(car,s_racers[j].car));
  }
  s_time+=dt;
 }
 printf("wreck pack dt %.2f curve %u: %u passed after %.2fs\n",dt,curve,passed,s_time);fflush(stdout);
 assert(passed==7);for(unsigned i=1;i<8;++i)assert(backs[i]<=4);
}
void displacementFeedback(){
 circuit(false);place(1,9000,0);auto& r=s_racers[1];
 for(unsigned i=0;i<30;++i){
  //a body displaced by contact is moving even when its forward speed reads zero.
  r.car.p.x+=14;r.car.distance+=14;
  auto command=Drive(s_track,r.brain,r.car,nullptr,.1f,0);
  assert(command.throttle>0 && !r.brain.backing && r.brain.stuck<.2f);
 }
}
int main(int argc,char** argv){assert(argc==3);bool found=false;
 for(const auto& profile:ReadProfiles(argv[1]))if(profile.section=="Vehicle3"){
  found=true;params=BuildParameters(profile);params.frontDistance=params.rearDistance=Number(profile,"fProbeFrontPosX")/70;
  params.wheelRadiusF=params.wheelRadiusR=Number(profile,"wheelRadiusUnitF")/70;
  displacementFeedback();
  for(float dt:{.02f,.1f})for(bool curve:{false,true}){
   if(atoi(argv[2])==6)wreckPack(dt,curve);
   else crashedQueue(dt,(unsigned)atoi(argv[2]),curve);
  }
 }
 assert(found);
}
'''
out=Path(os.environ.get('CYCLE_CRASH_OUT',root/'build/cycle_crashes_20260915/production'))
out.mkdir(parents=True,exist_ok=True)
cpp=out/'crashes.cpp';exe=out/'crashes'
cpp.write_text(fixture.replace('int main(int argc,char** argv){assert(argc==2);bool found=false;',
                               'int queue_main(int argc,char** argv){assert(argc==2);bool found=false;')+cases)
subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',
                '-I'+str(root),str(cpp),'-o',str(exe)],check=True)
for case in sys.argv[1:] or ['0','1','2','3','4','5','6','7']:
    subprocess.run([str(exe),str(root/'config/NewVegasDrivables.ini'),case],check=True)
