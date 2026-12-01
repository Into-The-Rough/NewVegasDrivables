#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
using namespace RaceCore;
static Track track;
static Car Rider(unsigned id,float distance,float lateral,float speed)
{
 Car c;c.id=id;c.cycle=c.present=true;c.allowDraft=c.allowContact=false;c.halfWidth=35;c.halfLength=56;
 c.wheelbase=86;c.topSpeed=10;c.braking=3;c.distance=distance;c.lateral=lateral;c.speed=speed;
 auto sample=At(track,distance);c.p=sample.p+Point{sample.forward.y,-sample.forward.x,0}*lateral;
 c.heading=std::atan2(sample.forward.x,sample.forward.y);return c;
}
int main()
{
 track.count=4;track.length=400000;track.halfWidth=420;
 track.points[0]={0,0,0};track.points[1]={100000,0,0};track.points[2]={100000,100000,0};track.points[3]={0,100000,0};
 for(float aggression:{0.f,.3f,.7f,1.f})for(float lateral:{-121.f,0.f,121.f})for(float speed:{0.f,.3f,1.f}){
  auto follower=Rider(2,10000,lateral,6),player=Rider(1,10200,lateral,speed);
  Driver driver;driver.personality={aggression,.5f,.5f,.5f};driver.lane=driver.laneTarget=lateral;
  Drive(track,driver,follower,&player,.02f);assert(driver.tactic==Tactic::Pass);
  auto passed=Rider(2,10000,driver.laneTarget,6);
  auto command=Drive(track,driver,passed,&player,.02f);
  if(command.throttle<=0 || command.brake>0)fprintf(stderr,"blocked pass aggression %.1f player lateral %.0f speed %.1f lane %.0f throttle %.2f brake %.2f\n",aggression,lateral,speed,driver.laneTarget,command.throttle,command.brake);
  assert(command.throttle>0 && command.brake==0);
  assert(std::fabs(driver.laneTarget-player.lateral)>=passed.halfWidth+player.halfWidth+20);
 }
 auto follower=Rider(2,10000,0,6),player=Rider(1,10200,0,.3f);
 Driver driver;driver.personality={1,.5f,.5f,.5f};auto following=Drive(track,driver,follower,&player,.02f);
 assert(following.brake>0);
 Car blocked[3]={player,Rider(3,10200,-140,0),Rider(4,10200,140,0)};
 driver={};auto wait=Drive(track,driver,follower,blocked,.02f,3);assert(wait.brake>0);
 auto beside=Rider(2,10000,100,6);
 assert(TrafficPace(beside,&player,1,100,6)==6);
 assert(ClearLane(beside,&player,1,100,150));
 Car third[2]={player,Rider(3,10200,0,.3f)};
 assert(TrafficPace(beside,third,2,100,6)==6);
 beside.cycle=false;assert(TrafficPace(beside,&player,1,100,6)<6);
 beside.cycle=true;beside.lateral=80;assert(TrafficPace(beside,&player,1,80,6)<6);
 float opening=TrafficPace(beside,&player,1,80,6);
 beside.lateral=70;float touching=TrafficPace(beside,&player,1,70,6);
 assert(opening>touching && opening<6);
 beside.lateral=60;assert(TrafficPace(beside,&player,1,60,6)==touching);
 assert(!ClearLane(beside,&player,1,80,150));
 auto narrow=track;narrow.halfWidth=366;
 follower=Rider(2,10000,0,6);driver={};
 Drive(narrow,driver,follower,&player,.02f);assert(driver.tactic==Tactic::Pass);
 assert(std::fabs(driver.laneTarget)==100);
 auto slot=Rider(2,10000,0,6);Car edges[2]={Rider(3,10200,-95,.3f),Rider(4,10200,95,.3f)};
 assert(ClearLane(slot,edges,2,0,150) && TrafficPace(slot,edges,2,0,6)==6);
 edges[0]=Rider(3,10200,-85,.3f);edges[1]=Rider(4,10200,85,.3f);
 assert(!ClearLane(slot,edges,2,0,150) && TrafficPace(slot,edges,2,0,6)<6);
 Car squeeze[2]={player,Rider(3,10200,185,.3f)};
 driver={};PlanPass(driver,follower,squeeze,2,0,101,0,8,.02f);
 assert(driver.tactic==Tactic::Pass && driver.laneTarget==95);
 auto approach=Rider(2,9200,0,6);Car early[3]={player,Rider(3,10200,-100,.3f),squeeze[1]};
 Driver earlyDriver;Drive(track,earlyDriver,approach,early,.02f,3);
 assert(earlyDriver.tactic==Tactic::Pass && earlyDriver.laneTarget==95);
 auto inGap=Rider(2,10000,95,6);auto go=Drive(track,driver,inGap,squeeze,.02f,2);
 assert(go.throttle>0 && go.brake==0 && driver.laneTarget==95);
 squeeze[1]=Rider(3,10200,175,.3f);driver={};
 PlanPass(driver,follower,squeeze,2,0,101,0,8,.02f);assert(driver.tactic==Tactic::Line);
 auto turning=Rider(4,99000,0,6);Car turnEdges[2]={Rider(1,99000,-95,6),Rider(2,99000,95,6)};
 driver={};auto turn=Drive(track,driver,turning,turnEdges,.02f,2);
 assert(driver.laneTarget>=-5 && driver.laneTarget<=5 && turn.brake==0);
 turnEdges[0]=Rider(1,99000,-85,6);turnEdges[1]=Rider(2,99000,85,6);
 driver={};turn=Drive(track,driver,turning,turnEdges,.02f,2);assert(turn.brake>0);
 follower=Rider(2,10400,140,6);driver={};driver.tactic=Tactic::Pass;driver.rival=player.id;driver.passSide=1;driver.passTime=5;
 Drive(track,driver,follower,&player,.02f);assert(driver.tactic==Tactic::Pass);
 follower=Rider(2,10600,140,6);Drive(track,driver,follower,&player,.02f);assert(driver.tactic==Tactic::Line);
 track.gateCount=4;for(unsigned i=0;i<4;++i)track.gates[i].distance=i*100000.f;
 Progress npc,leader;npc.started=leader.started=true;npc.next=leader.next=1;npc.distance=10000;
 leader.distance=npc.distance+15*kUnits;assert(Catchup(track,npc,leader,0,.1f,true)==0);
 leader.distance=npc.distance+14*kUnits;assert(Catchup(track,npc,leader,0,.1f,true)==0);
 leader.distance=npc.distance+37.5f*kUnits;float amount=0;
 for(unsigned i=0;i<80;++i)amount=Catchup(track,npc,leader,amount,.1f,true);
 assert(std::fabs(amount-.03f)<.000001f);
 leader.distance=npc.distance+60*kUnits;float fine=0;amount=0;
 for(unsigned i=0;i<80;++i)amount=Catchup(track,npc,leader,amount,.1f,true);
 for(unsigned i=0;i<400;++i)fine=Catchup(track,npc,leader,fine,.02f,true);
 assert(std::fabs(amount-.06f)<.000001f&&std::fabs(fine-amount)<.000001f);
 assert(Catchup(track,npc,leader,0,.1f)==0);
 leader.distance=npc.distance+10*kUnits;for(unsigned i=0;i<20;++i)amount=Catchup(track,npc,leader,amount,.1f,true);assert(amount<.000001f);
 leader.distance=npc.distance-100;assert(Catchup(track,npc,leader,0,.1f,true)==0);
 puts("PASS bicycle 15m dead zone, 60m full assist, smooth build/release and unchanged 60m car threshold");
 puts("PASS slow/stopped leader passes clear following brake across all personalities and inside lines; blocked lanes still brake and merges wait for clearance");
 puts("PASS shared bicycle width clears tight gaps in passing, braking and merging; undersized gaps and cars still brake");
}
