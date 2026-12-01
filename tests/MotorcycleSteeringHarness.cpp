#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include <cassert>

struct KeyboardTurn { float radius=0,yaw=0,reverseYaw=0,finalYaw=0,peakSlip=0,peakUse=0; };
static KeyboardTurn Keyboard(const Profile& profile,float speed,int hz,bool old=false,float sign=1,float friction=1.15f)
{
 auto p=BuildParameters(profile);p.lateralGripScale=.93f;
 if(old)p.motorcycleSteerLimit=.52f;
 auto preset=ResolveMotorcycleControlPreset(kHandlingBalanced,true);
 if(old)preset.lowSpeedSteerDegrees=24;
 State state;Reset(state,p);state.forward=speed;
 FrameInput input;input.dt=1.f/hz;input.integrate=true;
 input.motorcycleHandlingPreset=kHandlingBalanced;SetSupport(input,p,friction);
 KeyboardTurn out;
 for(int frame=0;frame<hz*8;++frame){
  float time=float(frame)/hz;
  float key=time<3 ? sign : time<4 ? 0 : time<6 ? -sign : 0;
  //hold road speed to compare steering authority at the same speed, without engine changes
  state.forward=speed;
  auto envelope=ResolveSteeringEnvelope(std::fabs(speed),
   (old ? .45f:Number(profile,"fSteerLateralG"))*.93f,
   (old ? .6f:Number(profile,"fSteerHighSpeedG"))*.93f,
   old ? 4.f:Number(profile,"fSteerBlendStart"),Number(profile,"fSteerBlendEnd"),Number(profile,"fSteerHighSpeedRate"));
  input.steering=MotorcycleLowSpeedSteering(key,preset);
  input.motorcycleRiderCommand=ShapeMotorcycleRiderIntent(key,preset);
  input.motorcycleLateralG=envelope.lateralG;
  input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
  assert(StepFrame(state,p,input));
  assert(!state.nanCount&&!state.negativeLoadCount&&!state.capacityCount);
  out.peakSlip=std::max(out.peakSlip,std::fabs(state.motorcycleSideslip));
  out.peakUse=std::max(out.peakUse,std::max(state.patch[0].utilization,state.patch[2].utilization));
  if(frame==hz*3-1){out.yaw=state.yawRate;out.radius=std::fabs(speed/state.yawRate);}
  if(frame==hz*6-1)out.reverseYaw=state.yawRate;
 }
 out.finalYaw=state.yawRate;return out;
}
int main()
{
	auto profiles = ReadProfiles("config/NewVegasDrivables.ini");
	Profile bike;
	for (auto& profile : profiles)
		if (profile.value["sForm"] == "New Vegas Drivables.esm|000AE9") bike = profile;
	assert(!bike.section.empty());
	auto previous = bike;
	previous.value["fSteerHighSpeedG"] = "0.85";
	previous.value["fSteerBlendStart"] = "4";
	for (int hz : {30, 60, 144})
		for (float speed : {2.f, 4.f, 8.f, 12.5f, 25.f, 45.f}) {
			auto before = Keyboard(previous, speed, hz), after = Keyboard(bike, speed, hz);
			printf("speed tune %d Hz %.1f m/s radius %.2f -> %.2f\n", hz, speed, before.radius, after.radius);
			if (speed <= 4) assert(fabsf(after.radius - before.radius) < .001f);
			else if (speed <= 8) assert(fabsf(after.radius / before.radius - 1) < .03f);
			else assert(after.radius < before.radius * (speed < 20 ? .94f : .75f));
		}
 for(int hz:{30,60,144})for(float speed:{2.f,8.f,12.5f,25.f,45.f}){
  auto before=Keyboard(bike,speed,hz,true),after=Keyboard(bike,speed,hz),mirror=Keyboard(bike,speed,hz,false,-1);
  printf("%d Hz %.1f m/s radius %.2f -> %.2f yaw %.3f reverse %.3f release %.4f slip %.3f use %.3f\n",
   hz,speed,before.radius,after.radius,after.yaw,after.reverseYaw,after.finalYaw,after.peakSlip,after.peakUse);
  assert(after.radius<before.radius*.82f);
  assert(after.yaw>0 && after.reverseYaw<0 && fabsf(after.finalYaw)<.03f);
  assert(fabsf(after.yaw+mirror.yaw)<.002f && fabsf(after.radius-mirror.radius)<.02f);
  assert(after.peakSlip<(speed<5 ? .4f : .25f) && after.peakUse<=1.001f);
 }
 for(float friction:{.5f,.8f})for(float speed:{8.f,25.f}){
  auto turn=Keyboard(bike,speed,60,false,1,friction);
  assert(std::isfinite(turn.radius) && turn.peakUse<=1.001f && fabsf(turn.finalYaw)<.08f);
 }
 auto p=BuildParameters(bike);p.lateralGripScale=.93f;
 for(float grade:{-.4f,0.f,.4f})for(float hold:{.15f,1.5f}){
  auto result=RunMotorcycleSensitivity(bike,p,1.15f,grade==0 ? 20.f : 0.f,grade,true,hold);
  printf("powered grade %.2f hold %.2f yaw %.3f final %.4f lateral %.3f bad %u\n",
   grade,hold,result.peakYaw,result.finalYaw,result.peakLeft,result.bad);
  assert(result.bad==0 && result.peakYaw<2.f && result.peakLeft<3.f && result.finalYaw<.15f && result.finalLeft<.3f);
  assert(result.peakYawAfterRelease<=std::max(.05f,result.yawAtRelease*1.15f));
 }
 auto cycle=ResolveMotorcycleControlPreset(kHandlingBalanced);
 assert(cycle.lowSpeedSteerDegrees==24);
 State state;state.forward=0;
 auto preset=ResolveMotorcycleControlPreset(kHandlingBalanced,true);
 auto output=MotorcycleRiderControl(state,p,MotorcycleLowSpeedSteering(1,preset),1,.75f,true,preset);
 assert(fabsf(output.steering*57.2957795f-32)<.001f);
 puts("motorcycle keyboard steering, reversal, release, mirror, grip and bicycle isolation PASS");
}
