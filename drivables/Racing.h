#pragma once
#include "dynamics/RaceCore.h"
#include "RaceSettings.h"

namespace LivingMount { struct State; struct Input; }
namespace DrivingDynamics { struct Parameters; struct State; }

class TESObjectREFR;
struct NiVector3;
class Actor;
class bhkRigidBody;
struct NVSESerializationInterface;

namespace Drivables
{
	struct DriveActions;
	struct Config;
	float CycleActionPoints();
	bool SpendCycleActionPoints(float cost);
	namespace Racing
	{
		enum VehicleKind : unsigned { InvalidVehicle, Cars, Bicycles, Horses };
		struct StartRequest {
			unsigned laps=0, playerBase=0, count=0, vehicles[16]{}, world=0;
			bool setup=false;
			unsigned opponents=7, obstacles=0, raiders=0;
			//a weather form and a RaceConditions hour, zero leaves the course its own
			unsigned weather = 0, hour = 0;
		};
		VehicleKind VehicleForBase(unsigned base);
		bool IsLoanVehicle(unsigned ref);
		bool SelectCourseForKind(VehicleKind kind);
		struct CourseInfo { const char* plugin; const char* route; const char* name; unsigned world; VehicleKind kind; bool routeDefaults; };
		unsigned CourseCount();
		bool CourseAt(unsigned index, CourseInfo& out);
		//the course world's resolved form id, zero while its plugin is not loaded
		unsigned CourseWorld(unsigned index);
		bool CourseIsBuggy(unsigned index);
		bool CourseIsKart(unsigned index);
		unsigned CourseHome(unsigned index);
		//the row loaded for the world the player stands in, CourseCount() outside every race world
		unsigned CurrentCourse();
		unsigned ResolveForm(const char* mod, unsigned low);
		unsigned LoanCar();
		void SettingsDefaults(unsigned& laps, unsigned& opponents, unsigned& obstacles, unsigned& raiders);
		bool CanSlipstream(const Config& config);
		bool CaptureCycleMotion(unsigned vehicle, DrivingDynamics::Parameters& params, DrivingDynamics::State& state);
		float AvailableDriveForce(unsigned vehicle);
		bool QueueStart(unsigned laps = 0);
		bool QueueSetup(const StartRequest& request);
		bool GetStartDefaults(StartRequest& request);
		unsigned GetVehiclePool(unsigned* bases, unsigned capacity, VehicleKind kind);
		bool CanOpenSetup();
		struct LiveStatus { const char* course=""; unsigned place=0, entrants=0, lap=0, laps=0; float time=0; bool finished=false, dnf=false; };
		bool GetLiveStatus(LiveStatus& out);
		struct StandingRow { unsigned racer=0; char name[48]{}; float gapMetres=0; unsigned lapsDown=0; bool player=false, finished=false, dnf=false; };
		//the running order for the hud tower, empty while it should not show
		unsigned LiveStandings(StandingRow* out, unsigned capacity);
		//the running race as a fresh start request; loan is set when the player's ride belongs to the race
		bool CurrentRequest(StartRequest& out, bool& loan);
		void QueueEnd();
		bool Activate(TESObjectREFR* target, TESObjectREFR* activator);
		void Update(float dt);
		void CaptureFinishInput();
		//held is a seat or action lock keeping the mount still, standing then is no stall
		bool Controls(unsigned long vehicle, DriveActions& actions, float dt, bool held = false);
		bool PlayerPushPending();
		bool RecoveringKick(unsigned long vehicle, unsigned long rider);
		bool KnockRider(unsigned long vehicle, unsigned long rider, unsigned long sourceVehicle);
		bool BlastRider(unsigned long vehicle, unsigned long rider, RaceCore::Point origin, float falloff);
		void DynamiteBlast(unsigned long vehicle, unsigned long rider, RaceCore::Point origin, float falloff);
		void RiderControls(unsigned long vehicle, DriveActions& actions, bool kickDown);
		bool Hold(unsigned long vehicle);
		//free-rev throttle for a racer held on the grid, the player's own throttle passes through
		float GridRev(unsigned long vehicle, float throttle);
		void MountFenceControls(unsigned long vehicle, RaceCore::Point position,
			bool grounded, bool airborne, float trotSpeed, float dt,
			LivingMount::State& motion, LivingMount::Input& command);
		float DragScale(unsigned long vehicle);
		float PedalEffortScale(unsigned long vehicle, float& catchup);
		bool StepCycleSprint(unsigned long vehicle, float dt, bool permitted, bool requested, bool& boost);
		bool Active();
		bool PassesActors(unsigned long vehicle);
		//the loaded course while the player is in its race world, else null
		const RaceCore::Track* LoadedCourse();
		//the cars of the running race, empty between races
		unsigned RacerPositions(RaceCore::Point* out, unsigned capacity);
		//the car leading the running race, false between races or once every car is done
		bool LeaderPosition(RaceCore::Point& out);
		bool FlybyView(NiVector3& position, NiVector3& target, float& weight);
		bool MayUse(unsigned long vehicle, unsigned long actor);
		bool ServiceBlocked(unsigned long vehicle);
		void LogPhysics();
		void ReloadSettings();
		bool GetSettings(RaceSettings::Values& values);
		bool SaveSettings(const RaceSettings::Values& values);
		enum class RoadCorrection { RiderRecovery, BodyRecovery, VelocityReflection };
		bool KeepRoadActor(Actor* actor);
		bool KeepRoadBody(bhkRigidBody* body, RoadCorrection correction);
		void Reset();
		void OnWorldReset(bool loadingSave);
		void OnPostLoad(bool succeeded);
		void Save(NVSESerializationInterface* ser);
		void Load(NVSESerializationInterface* ser, unsigned long version, unsigned long length);
	}
}
