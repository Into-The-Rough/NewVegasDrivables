#define main FleetCalibrationMain
#include "FleetCalibration.cpp"
#undef main
#include "../drivables/ConfigDocument.h"
#include "../drivables/ProfileConfig.h"
#include "../dynamics/HavokBody.h"
#include <cassert>
#include <cstdarg>
#ifdef INDUSTRIAL_SUSPENSION_FIXTURE
#include INDUSTRIAL_SUSPENSION_FIXTURE
#endif

static unsigned warnings;
void Log(const char* format, ...) {
	++warnings;
	va_list args; va_start(args,format); vfprintf(stderr,format,args);va_end(args);fputc('\n',stderr);
}

static void Stress(const Parameters& p, float friction, float dt, float pitch)
{
    State state; Reset(state,p); FrameInput input;
    input.dt=dt; input.integrate=input.drivetrain=input.positivePowerAllowed=input.engineOn=true;
    input.throttle=1; input.driveDirection=1;
    input.gradeAcceleration=RoadPitchGradeAcceleration(pitch);
    input.normalAcceleration=9.81f*std::cos(pitch);
    SetSupport(input,p,friction);
    for(int frame=0;frame<int(30/dt);++frame) {
        input.loadTargetLong=state.contactAccelerationLong;
        input.loadTargetLat=state.contactAccelerationLat;
        assert(StepFrame(state,p,input));
    }
    if(state.nanCount||state.negativeLoadCount||state.capacityCount||state.clutchChatterCount)
        fprintf(stderr,"stress dt=%g pitch=%g friction=%g speed=%g faults=%u/%u/%u/%u\n",dt,pitch,friction,state.forward,
            state.nanCount,state.negativeLoadCount,state.capacityCount,state.clutchChatterCount);
    assert(!state.nanCount&&!state.negativeLoadCount&&!state.capacityCount&&!state.clutchChatterCount);
    if(pitch<.2f)assert(state.forward>0);
}

static void TrackContacts(const Parameters& p)
{
	assert(p.allWheelDrive && p.differentialSteering && AllWheelDrive::Enabled(p));
	for (unsigned mask : {3u, 6u, 9u, 12u}) for (float dt : {1.f/30, 1.f/75, 1.f/144}) {
		State state; Reset(state,p); FrameInput input;
		input.dt=dt; input.integrate=input.drivetrain=input.positivePowerAllowed=input.engineOn=true;
		input.throttle=1;input.driveDirection=1;input.normalAcceleration=9.81f;
		SetSupport(input,p,1.2f);
		for (unsigned w=0;w<4;++w) {
			input.hit[w]=input.supported[w]=(mask&(1u<<w))!=0;
			input.support[w]=input.supported[w]?1.f:0.f;
		}
		for (unsigned frame=0;frame<unsigned(10/dt);++frame) assert(StepFrame(state,p,input));
		printf("tracks: contact mask %u dt %.4f launch %.3f m/s torque %.0f/%.0f/%.0f/%.0f\n",
			mask,dt,state.forward,state.driveTorque[0],state.driveTorque[1],state.driveTorque[2],state.driveTorque[3]);
		assert(state.forward>.5f && !state.nanCount && !state.negativeLoadCount && !state.capacityCount);
		for(unsigned w=0;w<4;++w) if(!input.supported[w]) assert(std::fabs(state.driveTorque[w])<.01f);
		input.differentialSteering=1;
		for(unsigned frame=0;frame<unsigned(1/dt);++frame) assert(StepFrame(state,p,input));
		printf("track turn: mask %u yaw %.4f target %.4f moment %.1f\n",mask,state.yawRate,state.differentialTargetYaw,state.differentialYawMoment);
		assert(state.differentialTargetYaw>0 && state.yawRate>0);
	}
}

static void ExistingContracts()
{
    Drivables::Config config;
    config.engineTorque=35;
    assert(Drivables::BuildDynamicsParameters(config).engineTorque==110);
    config.industrialMachine=true;
    assert(Drivables::BuildDynamicsParameters(config).engineTorque==35);
    config.engineTorque=5000;
    assert(Drivables::BuildDynamicsParameters(config).engineTorque==1000);
    config.tracked=true;
    assert(Drivables::BuildDynamicsParameters(config).engineTorque==4000);
    config.engineTorque=35;
    assert(Drivables::BuildDynamicsParameters(config).engineTorque==110);
    config=Drivables::Config();config.topSpeed=210;config.reverseMax=105;
    auto normal=Drivables::BuildDynamicsParameters(config);
    assert(normal.reverseMaxSpeed==3);
    assert(normal.aeroDrag==CalibrateAeroDrag(normal,8));
    config.industrialMachine=true;
    auto industrial=Drivables::BuildDynamicsParameters(config);
    assert(industrial.reverseMaxSpeed==1.5f);
    assert(industrial.aeroDrag==CalibrateAeroDrag(industrial,3,false));
}

#ifdef INDUSTRIAL_SUSPENSION_FIXTURE
static void Suspension(const Drivables::Config& c)
{
    using namespace Drivables;
    unsigned cases=0;
    for(bool retained:{false,true}) for(float dt:{1.f/30,1.f/75,1.f/144})
        for(float gap:{-4.f,-1.f,0.f,1.f,3.f,8.f}) for(int wheel=0;wheel<4;++wheel) {
            SuspensionSprings::State springs;ContactSampling::State contacts;
            MountSuspension::State mount;ChassisPresentation::State chassis;SuspensionContactFrame frame;
            float rest=wheel<2?c.restLenF:c.restLenR,radius=wheel<2?c.wheelRadF:c.wheelRadR;
            float neutral=58-rest-radius;
            springs.fAnchorF=c.restLenF+c.wheelRadF;springs.fAnchorR=c.restLenR+c.wheelRadR;
            contacts.fPhHit[wheel]=frame.hit[wheel]=true;
            frame.nativeTyreGap[wheel]=gap;
            springs.fSpringLen[wheel]=springs.fLastLen[wheel]=springs.fLastEff[wheel]=rest+gap;
            springs.fWheelXl[wheel]=neutral;
            mount.restingWheelPose=retained;chassis.hkWheelParkValid=true;
            chassis.hkWheelPark[wheel]=neutral;chassis.hkLenPark[wheel]=rest;
            float flat[6]={};SuspensionSprings::WheelInput input{dt,gap,0,0,true,true,false};
            for(int step=0;step<360;++step) {
                mount.restingSeedPending=retained&&step==0;
                SuspensionSprings::SolveWheel(springs,contacts,c,mount,chassis,frame,wheel,false,input,flat);
                assert(std::isfinite(springs.fSuspF[wheel]));
            }
            auto pose=SuspensionContactShadow::ClampRenderTravel(springs.fWheelXl[wheel]-neutral,
                wheel<2?c.wheelTravelUpF:c.wheelTravelUpR,RestingVehicle::Droop(c,wheel));
            assert(pose.valid);
            if(gap==0)assert(std::fabs(pose.applied)<.001f);
            ++cases;
        }
    printf("suspension: %u mount/frame-rate/contact-gap cases, flat pose unchanged\n",cases);
}
#endif

static RunResult Reverse(const Parameters& p,float friction)
{
	State state;Reset(state,p);FrameInput input;
	input.dt=1.f/75;input.integrate=true;input.drivetrain=true;input.positivePowerAllowed=true;
	input.engineOn=true;input.throttle=1;input.driveDirection=-1;SetSupport(input,p,friction);
	RunResult result;
	for(unsigned i=0;i<2250;++i) {
		input.loadTargetLong=state.contactAccelerationLong;input.loadTargetLat=state.contactAccelerationLat;
		if(!StepFrame(state,p,input))++result.bad;
	}
	result.speed=state.forward;result.rpm=OmegaToRPM(state.engineOmega);
	result.bad+=state.nanCount+state.negativeLoadCount+state.capacityCount+state.clutchChatterCount;
	return result;
}

int main(int argc,char** argv)
{
	setvbuf(stdout,nullptr,_IONBF,0);
	ExistingContracts();
	const char* path = argc > 1 ? argv[1] : "config/NewVegasDrivables.ini";
	std::ifstream source(path);Drivables::ConfigSource reader;auto document=reader.Read(source);
	Drivables::Config global;document.ApplyGlobals(global);
	auto profiles=ReadProfiles(path);bool passed=true;unsigned found=0;
	for(const auto& raw:document.rawVehicles) {
		if(raw.section!="Vehicle49"&&raw.section!="Vehicle50")continue;
		++found;warnings=0;
		auto c=document.AuthoredProfile(raw,global);
		for(int i=2;i+2<argc;i+=3) if(raw.section==argv[i]) {
			assert(Drivables::ApplyKey(c,argv[i+1],argv[i+2],true));
		}
		auto p=Drivables::BuildDynamicsParameters(c);

		auto it=std::find_if(profiles.begin(),profiles.end(),[&](const Profile& v){return v.section==raw.section;});
		assert(it!=profiles.end());
        for(float dt:{1.f/30,1.f/75,1.f/144})
            for(float surface:{c.gripHard,c.gripSoft})
                for(float pitch:{0.f,.174532925f,.30f}) Stress(p,surface,dt,pitch);
#ifdef INDUSTRIAL_SUSPENSION_FIXTURE
        Suspension(c);
#endif
		auto launch=RunDrive(p,c.gripHard,false,0,10);
		auto top=RunDrive(p,c.gripHard,false,0,60);
		auto hill=RunDrive(p,c.gripHard,false,.174532925f,20);
		auto steep=RunDrive(p,c.gripHard,false,.30f,20);
		auto reverse=Reverse(p,c.gripHard);
		auto brake=RunBrake(p,c.gripHard,c.topSpeed/70.f);
		auto turn=RunTurn(*it,p,c.gripHard,c.topSpeed/70.f*.7f,1);
		auto pivot=RunTurn(*it,p,c.gripHard,0,1);
		assert(c.industrialMachine&&c.directDrive&&p.gearCount==1);
		if(c.tracked)TrackContacts(p);
		float reverseRPM=RoadCoupledRPM(c.reverseMax/70.f,p.wheelRadiusR,p.finalDrive*p.reverseRatio);
		assert(reverseRPM<p.engineMaxRPM);
		float targetRPM=RoadCoupledRPM(c.topSpeed/70.f,p.wheelRadiusR,p.finalDrive*p.gearRatio[0]);
		printf("%s authored_torque=%.1f effective_torque=%.1f target=%.3f top=%.3f launch10=%.3f hill10=%.3f hill17=%.3f rpm=%.0f/%.0f targetrpm=%.0f limiter=%.3f reverse=%.3f reverse_target=%.3f brake_m=%.3f turnyaw=%.3f pivotyaw=%.3f bad=%u/%u/%u/%u/%u/%u/%u/%u warnings=%u\n",
			raw.section.c_str(),c.engineTorque,p.engineTorque,c.topSpeed/70,top.speed,launch.speed,hill.speed,steep.speed,
			top.rpm,top.maxRPM,targetRPM,top.cruiseLimiterFraction,reverse.speed,c.reverseMax/70,brake.distance,turn.distance,pivot.distance,
			launch.bad,top.bad,hill.bad,steep.bad,reverse.bad,brake.bad,turn.bad,pivot.bad,warnings);
		float desiredMin=raw.section=="Vehicle49"?20/3.6f:8/3.6f;
		float desiredMax=raw.section=="Vehicle49"?25/3.6f:12/3.6f;
		bool good=top.speed>=desiredMin&&top.speed<=desiredMax&&launch.speed>desiredMin*.75f
			&&hill.speed>0.2f&&steep.speed>0&&brake.distance<c.topSpeed/70*1.5f
			&&targetRPM<p.engineMaxRPM*.90f&&top.cruiseLimiterFraction<.05f
			&&std::fabs(reverse.speed)<=c.reverseMax/70*1.10f
			&&!launch.bad&&!top.bad&&!hill.bad&&!steep.bad&&!reverse.bad&&!brake.bad&&!turn.bad&&!pivot.bad
			&&top.shifts==0&&!warnings&&std::fabs(p.engineTorque-c.engineTorque)<.01f;
		if(c.tracked)good=good&&pivot.distance>.10f;
		else good=good&&turn.distance>.15f;
		passed=passed&&good;
	}
	assert(found==2);
	return passed?0:1;
}
