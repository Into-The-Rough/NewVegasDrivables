#include "../drivables/HorseStamina.h"
#include "../drivables/HorseGreetingPolicy.h"
#include <cassert>
#include <cstdio>

int main()
{
	using namespace HorseStamina;
	State state;
	Input input;
	input.dt=0.1f; input.grounded=true; input.sprintRequested=true; input.forward=1;
	Output stamina;
	stamina.valid=true; stamina.fraction=0.60f; stamina.delta=-0.5f;
	for (int i=0;i<10;++i) StepCues(state,input,stamina);
	input.sprintRequested=false; stamina.delta=0;
	auto cue=StepCues(state,input,stamina);
	assert(!cue.shortBreath && !cue.longBreath && !state.recoveryCues);
	input.sprintRequested=true; stamina.delta=-0.5f;
	for (int i=0;i<40;++i) StepCues(state,input,stamina);
	input.sprintRequested=false; stamina.delta=0;
	cue=StepCues(state,input,stamina);
	assert(cue.shortBreath && cue.recovery && state.recoveryCues);
	float gain=cue.gain, cooldown=state.breathCueCooldown;
	stamina.fraction=0.85f;
	for (int i=0;i<static_cast<int>(cooldown*10)-2;++i) {
		cue=StepCues(state,input,stamina); assert(!cue.shortBreath && !cue.longBreath);
	}
	do { cue=StepCues(state,input,stamina); } while(!cue.shortBreath);
	assert(cue.gain<gain && state.breathCueCooldown>cooldown);
	stamina.fraction=1;
	do { cue=StepCues(state,input,stamina); assert(!cue.shortBreath); } while(!cue.snort);
	assert(!state.recoveryCues);
	for (int i=0;i<100;++i) { cue=StepCues(state,input,stamina); assert(!cue.snort && !cue.shortBreath); }
	state={}; state.effortSeconds=3; stamina.fraction=0.1f;
	cue=StepCues(state,input,stamina); assert(cue.longBreath && state.breathCueCooldown>7.184f);
	input.dt=0; float frozen=state.breathCueCooldown;
	StepCues(state,input,stamina); assert(state.breathCueCooldown==frozen);
	input.dt=0.1f; input.recoverySounds=false;
	StepCues(state,input,stamina); assert(!state.recoveryCues);
	input.recoverySounds=true; state={}; state.effortSeconds=3; input.panic=true;
	cue=StepCues(state,input,stamina); assert(!cue.longBreath && !cue.snort);
	input.panic=false; state.breathCueCooldown=5;
	stamina.recovered=true; stamina.fraction=0.25f;
	cue=StepCues(state,input,stamina); assert(state.recoveryCues && !cue.longBreath);
	input.sprintRequested=true; StepCues(state,input,stamina); assert(!state.recoveryCues);
	HorseGreetingPolicy::State greet;
	assert(!HorseGreetingPolicy::Step(greet,1,200,1,true,false));
	for (int i=0;i<31;++i) HorseGreetingPolicy::Step(greet,1,-1,1,true,false);
	assert(!HorseGreetingPolicy::Step(greet,1,200,0.24f,true,false));
	for (int i=0;i<31;++i) HorseGreetingPolicy::Step(greet,1,-1,1,true,false);
	assert(!HorseGreetingPolicy::Step(greet,1,200,1,true,true));
	assert(!HorseGreetingPolicy::Step(greet,1,200,1,true,false));
	puts("horse recovery: sustained exertion, settling gain/cadence, one snort, pauses, combat, sprint resume and bond gates passed");
}
