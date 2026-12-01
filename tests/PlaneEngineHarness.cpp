#include "../dynamics/PlaneEngine.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

int main()
{
	using namespace PlaneDynamics;
	assert(PlaneDamagePolicy::EngineSide(PlaneDamagePolicy::kProfile,120,110,127)==0);
	assert(PlaneDamagePolicy::EngineSide(PlaneDamagePolicy::kProfile,120,-110,127)==1);
	assert(PlaneDamagePolicy::EngineSide(PlaneDamagePolicy::kProfile,120,400,127)==-1);
	assert(PlaneDamagePolicy::EngineSide(PlaneDamagePolicy::kProfile,120,0,127)==-1);
	assert(PlaneDamagePolicy::EngineSide(PlaneDamagePolicy::kProfile,120,110,20)==-1);
	assert(PlaneDamagePolicy::EngineCrash(8)==0);
	assert(PlaneDamagePolicy::EngineCrash(26)==1);
	using PlaneDamagePolicy::kHeavyProfile;
	assert(PlaneDamagePolicy::EngineSide(kHeavyProfile,300,790,264)==0);
	assert(PlaneDamagePolicy::EngineSide(kHeavyProfile,300,350,240)==1);
	assert(PlaneDamagePolicy::EngineSide(kHeavyProfile,300,-350,240)==2);
	assert(PlaneDamagePolicy::EngineSide(kHeavyProfile,300,-790,264)==3);
	assert(PlaneDamagePolicy::EngineSide(kHeavyProfile,300,0,240)==-1);
	assert(PlaneDamagePolicy::EngineSide(kHeavyProfile,-300,350,240)==-1);
	assert(PlaneDamagePolicy::Side(kHeavyProfile,0,1400,250)==0);
	assert(PlaneDamagePolicy::Side(kHeavyProfile,0,-1400,250)==1);
	assert(PlaneDamagePolicy::Side(kHeavyProfile,0,0,250)==-1);
	assert(PlaneDamagePolicy::Toughness(kHeavyProfile)>1&&!PlaneDamagePolicy::WingLoss(kHeavyProfile));
	assert(PlaneDamagePolicy::Supports(kHeavyProfile)&&PlaneDamagePolicy::WingLoss(PlaneDamagePolicy::kProfile));
	{
		PlaneEngine::State four;
		float quad[PlaneSpec::kMaxEngines]={0,0,1,0};
		for(int i=0;i<600;++i)PlaneEngine::Advance(PlaneSpec::kB29,four,quad,1,1,60,true,3,1.0f/60);
		assert(four.side[2].power==0&&four.side[2].speed==0&&four.side[2].smoke>.99f);
		for(unsigned i=0;i<4;++i)if(i!=2)assert(four.side[i].power==1&&four.side[i].smoke==0);
	}
	float prior=0;
	for(float dt:{1.0f/30,1.0f/60,1.0f/120}) {
		PlaneEngine::State engines;
		float damage[PlaneSpec::kMaxEngines]={.6f,0};unsigned coughs=0;float power=0;
		for(int i=0;i<int(20/dt);++i) {
			bool before=engines.side[0].cough;
			PlaneEngine::Advance(PlaneSpec::kSmallPlane,engines,damage,1,1,40,true,17,dt);
			const auto& left=engines.side[0];const auto& right=engines.side[1];
			if(left.cough&&!before)++coughs;
			assert(!right.cough&&right.power==1&&right.smoke==0);
			assert(left.power<right.power&&left.speed<=right.speed);
			assert(left.smoke>0&&std::isfinite(left.angle));
			power+=left.power*dt;
		}
		assert(coughs==4);
		if(prior)assert(std::fabs(power-prior)<.03f);prior=power;
		damage[0]=1;
		for(int i=0;i<int(2/dt);++i)PlaneEngine::Advance(PlaneSpec::kSmallPlane,engines,damage,1,1,40,true,17,dt);
		assert(engines.side[0].power==0&&engines.side[0].speed==0&&engines.side[0].smoke>.99f&&!engines.side[0].cough);
		float angle=engines.side[0].angle;
		PlaneEngine::Advance(PlaneSpec::kSmallPlane,engines,damage,1,1,40,true,17,dt);
		assert(engines.side[0].angle!=angle);
		damage[0]=0;
		for(int i=0;i<int(2/dt);++i)PlaneEngine::Advance(PlaneSpec::kSmallPlane,engines,damage,1,1,40,true,17,dt);
		assert(engines.side[0].power==1&&engines.side[0].speed==1&&engines.side[0].smoke==0);
		damage[0]=damage[1]=.8f;
		for(int i=0;i<int(2/dt);++i)PlaneEngine::Advance(PlaneSpec::kSmallPlane,engines,damage,1,0,0,false,17,dt);
		for(auto& e:engines.side)assert(e.speed==0&&e.smoke==0&&!e.cough);
		std::printf("engine dt %.4f: %u coughs, integrated power %.3f, failed prop windmills, repair and shutdown clear effects\n",dt,coughs,power);
	}
	State plane;plane.spool=1;
	Input in;in.velocity={40,0,0};in.powered=true;
	auto full=Evaluate(PlaneSpec::kSmallPlane,plane,in);
	in.engine[0]=0;auto left=Evaluate(PlaneSpec::kSmallPlane,plane,in);
	in.engine[0]=1;in.engine[1]=0;auto right=Evaluate(PlaneSpec::kSmallPlane,plane,in);
	in.engine[0]=0;auto dead=Evaluate(PlaneSpec::kSmallPlane,plane,in);
	assert(full.acceleration.x>left.acceleration.x&&left.acceleration.x>dead.acceleration.x);
	assert(left.acceleration.x==right.acceleration.x);
	assert(left.angularAcceleration.z>0&&right.angularAcceleration.z<0&&dead.angularAcceleration.z==0);
	assert(std::fabs((full.acceleration.x-dead.acceleration.x)-2*(left.acceleration.x-dead.acceleration.x))<.001f);
	in.powered=false;auto glide=Evaluate(PlaneSpec::kSmallPlane,plane,in);assert(dead.acceleration.x==glide.acceleration.x);
	in.engine[0]=std::numeric_limits<float>::quiet_NaN();assert(Evaluate(PlaneSpec::kSmallPlane,plane,in).acceleration.x==0);
	std::puts("PASS independent engine conditions, cough cadence, power loss/yaw, smoke, repair and shutdown");
}
