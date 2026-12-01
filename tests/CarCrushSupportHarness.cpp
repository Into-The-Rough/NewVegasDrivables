#include "../dynamics/CarCrushSupport.h"
#include "../dynamics/DynamicsCore.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

static void Check(bool ok,const char* reason)
{
	if (!ok) { std::fprintf(stderr,"FAIL: %s\n",reason); std::exit(1); }
}
int main()
{
	using namespace CarCrushSupport;
	Check(std::fabs(Grip(.8f,true,42000,20000,1.4f,true)-1.12f)<.00001f,"heavy tracked contact receives configured grip");
	Check(Grip(.8f,true,42000,20000,1.4f,false)==.8f,"ordinary ground unchanged");
	Check(Grip(.8f,false,42000,20000,1.4f,true)==.8f,"wheeled contact unchanged");
	Check(Grip(.8f,true,19000,20000,1.4f,true)==.8f,"light tracked contact unchanged");
	Check(Grip(1.9f,true,42000,20000,1.4f,true)==2.2f,"crushing contact stays bounded");
	for (float base:{1.15f,1.2f}) {
		float boosted=Grip(base,true,42000,20000,2.0f,true);
		Check(boosted==2.2f,"logged tank surfaces get ten percent more capped grip");
		DrivingDynamics::Parameters params;
		DrivingDynamics::State state;
		auto& patch=state.patch[0]; patch.supported=true; patch.normalLoad=10000;
		DrivingDynamics::ComputePatchForce(state,patch,params,.4f,10000,0,0,boosted,false,true,false,1.f/60);
		Check(std::fabs(patch.capacity-22000)<.01f,"boost reaches the production tyre force solver");
		DrivingDynamics::ComputePatchForce(state,patch,params,.4f,10000,0,0,base,false,true,false,1.f/60);
		Check(std::fabs(patch.capacity-base*10000)<.01f,"ordinary surface capacity remains unchanged");
	}
	Check(Grip(.8f,true,42000,20000,std::numeric_limits<float>::quiet_NaN(),true)==.8f,"invalid multiplier inert");
	Check(Grip(.8f,true,42000,20000,1,true)==.8f,"multiplier one disables boost");
	CarCrushField::Grid target;
	target.minimum={-235,-100,-56}; target.maximum={235,100,52};
	auto applied=target;
	Check(Advance(applied,target,108,8)==0,"pristine collision never rebuilt");
	for (unsigned i=0;i<CarCrushField::kCells;++i) target.amount[i]=.75f*(i%CarCrushField::kColumns)/(CarCrushField::kColumns-1);
	for (float step:{8.f,24.f,32.f}) for (float scale:{.5f,1.f,2.f}) {
		applied=target;
		for (auto& amount:applied.amount) amount=0;
		unsigned steps=0;
		for (;steps<100;++steps) {
			auto before=applied;
			if (!Advance(applied,target,112,step/scale)) break;
			for (float x=-235;x<=235;x+=7.1f) for (float y=-100;y<=100;y+=7.7f) {
				float last=-1000;
				for (float z=-60;z<=56;z+=5.3f) {
					auto old=CarCrushField::Deform(before,{x,y,z});
					auto next=CarCrushField::Deform(applied,{x,y,z});
					Check(std::fabs(next.z-old.z)*scale<=step+.0001f,"collision displacement bounded in game units");
					Check(next.z>last,"column remains invertible during every intermediate step");
					last=next.z;
				}
			}
		}
		Check(steps>1 && steps<100,"stepped collision converges");
		for (unsigned i=0;i<CarCrushField::kCells;++i) Check(applied.amount[i]==target.amount[i],"collision reaches visual target without residual drift");
	}
	std::puts("PASS: contact grip gates and cap, pristine collision, bounded steps, invertibility and convergence at three scales");
}
