#include "dynamics/WanderSteer.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace WanderSteer;

static float Fence(float x,float y,float yaw,float length)
{
 float dx=std::sin(yaw)*length;
 if(std::fabs(dx)<.001f) return 1;
 float t=(250-x)/dx;
 float at=y+std::cos(yaw)*length*t;
 return t>=0 && t<1 && at>=-500 && at<=1500 ? t : 1;
}

int main()
{
 for(unsigned seed : {17u,37u,71u}) {
  State state;state.rng=seed;state.roadKnown=true;state.roadX=0;state.roadY=1000;
  state.roadHeading=0;
  float x=500,y=1000,h=-1.5707963f,v=0;bool rejoined=false;unsigned contacts=0;
  constexpr float dt=1.f/60;
  for(unsigned frame=0;frame<60*90;++frame) {
   Inputs in;in.x=x;in.y=y;in.heading=h;in.speedMS=v;in.dt=dt;
   in.cruise=7;in.brakeDecel=5;in.steerBand=.8f;
   in.feelerRange=FeelerRange(std::fmax(std::fabs(v),in.cruise),in.brakeDecel);
   Probe* feelers[]={&in.feelerLeft,&in.feelerCentre,&in.feelerRight};
   Probe* ground[]={&in.groundLeft,&in.groundCentre,&in.groundRight};
   Probe* near[]={&in.nearLeft,&in.nearCentre,&in.nearRight};
   for(unsigned i=0;i<3;++i){
    float yaw=h+(int(i)-1)*.35f;
    *feelers[i]={true,Fence(x+std::sin(h)*70,y+std::cos(h)*70,yaw,in.feelerRange),false,0};
    yaw=h+(int(i)-1)*.45f;
    *ground[i]={true,1,std::fabs(x+std::sin(yaw)*420)<120,0};
    *near[i]={true,1,std::fabs(x+std::sin(yaw)*140)<120,0};
   }
   in.onRoad=std::fabs(x)<120;
   float bearing=RoadFanBearing(state,h),reach=RoadFanDistance(v);
   bool accessible=true;
   for(float side:{-55.f,0.f,55.f})
    accessible &= Fence(x+std::cos(bearing)*side,
      y-std::sin(bearing)*side,bearing,reach)>=1;
   in.roadSample={true,RoadFanSlot(state),bearing,
    std::fabs(x+std::sin(bearing)*reach)<120 && accessible};
   in.roadReturnChecked=true;
   float roadYaw=std::atan2(state.roadX-x,state.roadY-y);
   float roadDistance=std::hypot(state.roadX-x,state.roadY-y);
   in.roadReturnClear=true;
   for(float side:{-55.f,0.f,55.f})
    in.roadReturnClear &= Fence(x+std::cos(roadYaw)*side,y-std::sin(roadYaw)*side,roadYaw,roadDistance)>=1;
   if(!in.roadReturnClear) in.roadNormalX=x>250 ? 1.f : -1.f;
   auto command=Step(state,in);
   float target=command.reverse ? -2*command.throttle : command.pace;
   v+=Clamp(target-v,-5*dt,3*dt);
   h=WrapPi(h+command.steer*.9f*dt*Clamp(v/2,-1,1));
   float nx=x+std::sin(h)*v*70*dt,ny=y+std::cos(h)*v*70*dt;
   if(std::fabs(nx-250)<40 && ny>-540 && ny<1540){v=0;++contacts;}
   else{x=nx;y=ny;}
   if(std::fabs(x)<120){rejoined=true;break;}
  }
  std::printf("fence seed %u: %.0f/%.0f rejoined %u contacts %u strikes %d\n",seed,x,y,rejoined,contacts,state.strikes);
  assert(rejoined && !contacts && state.phase==kDriving);
 }
}
