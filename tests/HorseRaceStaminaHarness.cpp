#include "drivables/HorseStamina.h"
#include "drivables/LivingMount.h"
#include "dynamics/RaceMount.h"
#include <cassert>
#include <cstdio>

struct Result { float distance=0, resting=0, longestRest=0; unsigned recoveries=0; };

static Result Race(bool tuned, unsigned hz, RaceCore::Personality personality)
{
	HorseStamina::Params params;
	if (tuned) params=HorseStamina::RaceParams(params);
	HorseStamina::State stamina;
	HorseStamina::Begin(stamina,100,100);
	RaceMount::Energy energy;
	LivingMount::State motion{};
	LivingMount::Params horse={708.75f,90,183.75f,1.5f,216.7685f,140,708.75f,620,
		336,260,1.5f,.1f,.2f,.5f,507.2f,420};
	float dt=1.0f/hz, runRest=0;
	Result result;
	for (unsigned i=0;i<240*hz;++i) {
		bool wasResting=energy.resting;
		float scale=RaceMount::PaceScale(energy,stamina.current/100,personality,false,1.16f,403.2f/608.64f);
		if (wasResting && !energy.resting) ++result.recoveries;
		if (energy.resting) {
			runRest+=dt;result.resting+=dt;
			if(runRest>result.longestRest)result.longestRest=runRest;
		} else runRest=0;
		RaceCore::Command pace;pace.pace=608.64f/70;
		auto reins=RaceMount::SpeedReins(pace,scale,216.7685f,708.75f);
		HorseStamina::Input input;
		input.current=stamina.current;input.maximum=100;input.speed=motion.speed;
		input.normalTop=403.2f;input.trotTop=216.7685f;input.sprintTop=708.75f;input.walkTop=90;
		input.forward=reins.forward;input.sprintRequested=reins.boost;input.dt=dt;
		//a one-second jump every eight seconds interrupts regeneration through native air state.
		input.grounded=(i/hz)%8!=7;
		auto output=HorseStamina::Step(stamina,params,input);
		assert(output.valid && !output.becameExhausted);
		LivingMount::Input command={reins.forward,0,reins.brake,0,output.sprintAllowed,false};
		LivingMount::Step(motion,horse,command,90,dt);
		result.distance+=motion.speed*dt/70;
	}
	return result;
}

int main()
{
	for(unsigned hz:{30u,75u,144u})for(float composure:{0.f,.5f,1.f}) {
		RaceCore::Personality personality{.5f,.5f,.5f,composure};
		auto old=Race(false,hz,personality), now=Race(true,hz,personality);
		std::printf("%u Hz composure %.1f: pace %.2f -> %.2f m/s; rest %.1f -> %.1fs; longest %.1fs\n",
			hz,composure,old.distance/240,now.distance/240,old.resting,now.resting,now.longestRest);
		assert(now.distance>old.distance*1.10f && now.recoveries>2);
		assert(now.resting<old.resting*.7f && now.longestRest<20);
	}
	HorseStamina::Params configured;
	configured.drainLow=0;configured.drainHigh=0;configured.regenMoving=0;
	auto disabled=HorseStamina::RaceParams(configured);
	assert(disabled.drainLow==0 && disabled.drainHigh==0 && disabled.regenMoving==0);
	assert(disabled.regenIdle==configured.regenIdle && disabled.resumeFraction==configured.resumeFraction);
	std::puts("race stamina: four-minute pace, repeated recovery, airborne gates and disabled rates passed");
}
