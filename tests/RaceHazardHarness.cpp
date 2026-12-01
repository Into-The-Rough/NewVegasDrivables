#define main FleetMain
#include "FleetCalibration.cpp"
#undef main
#include "dynamics/RaceCore.h"
#include <cassert>

int main(int argc, char** argv)
{
	assert(argc==2);
	static RaceCore::Track track;
	track.count=4;track.length=400000;track.halfWidth=768;
	track.points[0]={0,0,0};track.points[1]={100000,0,0};
	track.points[2]={100000,100000,0};track.points[3]={0,100000,0};
	track.hazardCount=1;
	for (const auto& profile:ReadProfiles(argv[1])) {
		if (profile.section!="Vehicle1" && profile.section!="Vehicle2"
			&& profile.section!="Vehicle9" && profile.section!="Vehicle10") continue;
		for (float dt:{.02f,.1f}) for (float side:{-1.f,1.f}) for (bool draft:{false,true}) for (bool blocked:{false,true}) {
			auto p=BuildParameters(profile);
			track.hazards[0]={60000,540*side,179,251};
			assert(RaceCore::ValidHazard(track,track.hazards[0]));
			RaceCore::Car car;
			car.id=1;
			car.wheelbase=(p.frontDistance+p.rearDistance)*70;
			car.halfWidth=std::max(65.f,p.halfTrack*70+20);
			car.halfLength=std::max(150.f,car.wheelbase*.65f);
			car.topSpeed=RaceCore::Clamp(Number(profile,"fTopSpeed")/70,12,48);
			car.draft=draft?1:0;
			State state;Reset(state,p);
			float lane=std::min(540.f,768-car.halfWidth-100)*side;
			for (unsigned i=0;i<track.count;++i) track.line[i]=lane;
			state.positionX=10000/70.f;state.positionY=-lane/70;
			RaceCore::Driver driver;driver.personality={1,1,1,0};driver.lane=driver.laneTarget=lane;
			FrameInput input;input.dt=dt;input.integrate=input.drivetrain=input.engineOn=true;
			SetSupport(input,p,Number(profile,"fGripHard",1.1f));
			float clearance=10000,rack=0,stoppedGap=0;
			bool stopped=false;
			for (float t=0;t<100 && state.positionX*70<62000;t+=dt) {
				car.p={state.positionX*70,state.positionY*70,0};
				car.distance=car.p.x;car.lateral=-car.p.y;
				car.heading=RaceCore::kPi/2-state.heading;car.speed=state.forward;
				car.slip=-std::atan2(state.left,state.forward);
				auto envelope=ResolveSteeringEnvelope(car.speed,Number(profile,"fSteerLateralG",.5f)*p.lateralGripScale,
					Number(profile,"fSteerHighSpeedG",.5f)*p.lateralGripScale,Number(profile,"fSteerBlendStart",8),
					Number(profile,"fSteerBlendEnd",25),Number(profile,"fSteerHighSpeedRate",1));
				car.steerLock=SpeedSensitiveSteeringLimit(car.speed,car.wheelbase/70,envelope.lateralG,
					Number(profile,"SteerMax",24),Number(profile,"SteerMin",1.5f))*RaceCore::kPi/180;
				//controlled parallel traffic occupies the escape lane throughout the approach.
				RaceCore::Car other=car;other.id=2;other.distance-=100;other.lateral=0;
				other.p=RaceCore::At(track,other.distance).p;
				//the adjacent car has the escape turn until it clears the merging lane.
				RaceCore::EscapeAccess access; access.permitted=!blocked || t>=70;
				auto cmd=RaceCore::Drive(track,driver,car,blocked && t<70?&other:nullptr,dt,1,access);
				assert(!cmd.recover);
				if (blocked && t<70) assert(!cmd.reverse);
				rack+=(-cmd.steer*car.steerLock-rack)*std::min(1.f,dt*12);
				input.steering=rack;input.throttle=cmd.throttle+cmd.reverse;input.brake=cmd.brake;
				input.positivePowerAllowed=input.throttle>0;input.driveDirection=cmd.reverse>0?-1:1;
				input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
				auto parameters=p;parameters.aeroDrag*=1-RaceCore::kDraftDragReduction*car.draft;
				assert(StepFrame(state,parameters,input));
				if (blocked && t>60 && t<70) {
					assert(state.positionX*70+car.halfLength<60000-251 && std::fabs(state.forward)<.2f);
					stopped=true;stoppedGap=60000-251-state.positionX*70-car.halfLength;
				}
				float halfWidth=car.halfWidth*std::fabs(std::cos(state.heading))+car.halfLength*std::fabs(std::sin(state.heading));
				float halfLength=car.halfLength*std::fabs(std::cos(state.heading))+car.halfWidth*std::fabs(std::sin(state.heading));
				if (std::fabs(state.positionX*70-60000)<251+halfLength) {
					float gap=std::fabs(-state.positionY*70-540*side)-179-halfWidth;
					clearance=std::min(clearance,gap);
					assert(gap>0);
				}
				if (std::fabs(state.positionY*70)+halfWidth>=768)
					std::fprintf(stderr,"road edge %s dt %.2f side %.0f draft %d t %.2f x %.1f y %.1f heading %.2f width %.1f steer %.2f\n",profile.section.c_str(),dt,side,draft,t,state.positionX*70,state.positionY*70,state.heading,halfWidth,cmd.steer);
				assert(std::fabs(state.positionY*70)+halfWidth<768);
			}
			if (blocked) {
				if (!(stopped && state.positionX*70>=62000 && clearance<10000))
					std::fprintf(stderr,"resume failed %s dt %.2f side %.0f draft %d stopped %u x %.1f lateral %.1f speed %.2f target %.1f gap %.1f\n",profile.section.c_str(),dt,side,draft,stopped,state.positionX*70,car.lateral,state.forward,driver.laneTarget,stoppedGap);
				assert(stopped && state.positionX*70>=62000 && clearance<10000);
				std::printf("PASS %s dt %.2f side %.0f draft %d: stopped %.1fu before obstacle, waited, merged and resumed\n",profile.section.c_str(),dt,side,draft,stoppedGap);
			}
			else {
				assert(state.positionX*70>=62000 && clearance<10000);
				std::printf("PASS %s dt %.2f side %.0f draft %d: %.1fu hull clearance\n",profile.section.c_str(),dt,side,draft,clearance);
			}
		}
	}
	for (float invalid:{NAN,INFINITY,-1.f,400000.f}) {
		auto h=track.hazards[0];h.distance=invalid;assert(!RaceCore::ValidHazard(track,h));
	}
	auto h=track.hazards[0];h.lateral=0;assert(!RaceCore::ValidHazard(track,h));
	h=track.hazards[0];h.halfWidth=500;assert(!RaceCore::ValidHazard(track,h));
	std::puts("hazard profile and input contracts passed");
}
