#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameUI.h"
#include "nvse/PluginAPI.h"
#include "RaceTravel.h"
#include "RaceConditions.h"
#include "RepconnArenaRace.h"
#include "ArenaVehicleAccess.h"
#include "RideApi.h"
#include "ReferenceMoveApi.h"
#include "SpawnRetirement.h"
#include "dynamics/PluginWord.h"
#include "SceneApi.h"
#include "ConfigMenu.h"
#include "OneBody.h"
#include "Showtime.h"
#include "CompanionHold.h"
#include "Log.h"
#include <cmath>
#include <cstdio>
#include <cstring>

namespace Drivables { void CornerMessage(const char* message); }

namespace Drivables::RaceTravel
{
	constexpr UInt32 kXMarker=0x3B, kPlaceObject=0x4698A0, kSetRefPersists=0x565480, kGetRefWorldspace=0x575D70;
	constexpr unsigned kMaxGates=64;
	constexpr float kTravelTimeout=45.0f, kMountTimeout=8.0f;
	enum Phase : unsigned { Idle, Dismounting, Travelling, Mounting, HomeDismounting, HomeTravelling, HomeMounting };
	//the spot you left, kept in the cosave as one record
	struct Origin { UInt32 marker=0, hull=0, world=0, cell=0; float x=0, y=0, z=0, heading=0; };
	static_assert(sizeof(Origin)==32);
	static Origin s_origin;
	static Phase s_phase=Idle;
	static unsigned s_course=0;
	static Racing::StartRequest s_request;
	static Arrival s_arrival;
	static UInt32 s_hull=0, s_destination=0, s_homeWorld=0, s_homeCell=0;
	//the world and fallback home of a trip with no race, kept beside the origin in the cosave
	struct Plain { UInt32 world=0, home=0; };
	static Plain s_plain;
	struct ReturnTrip { Origin origin; Plain plain; };
	static_assert(sizeof(ReturnTrip)==40);
	constexpr unsigned kMaxReturnTrips=8;
	static ReturnTrip s_returns[kMaxReturnTrips];
	static unsigned s_returnCount=0, s_epoch=0;
	static bool s_marking=false;
	static float s_timer=0;
	static bool s_restart=false;

	static TESObjectREFR* Ref(UInt32 id)
	{
		TESForm* form=id ? LookupForm(id) : nullptr;
		return form && form->typeID==kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
	}
	static UInt32 PlayerWorld(PlayerCharacter* pc)
	{
		TESWorldSpace* world=pc ? ThisCall<TESWorldSpace*>(kGetRefWorldspace,pc) : nullptr;
		return world ? world->refID : 0;
	}
	static bool Playing()
	{
		InterfaceManager* ui=InterfaceManager::GetSingleton();
		return ui && ui->currentMode==1;
	}

	bool CourseArrival(unsigned course, Arrival& out)
	{
		out={};
		Racing::CourseInfo info;
		if (!Racing::CourseAt(course,info)) return false;
		FILE* file=nullptr;
		fopen_s(&file,info.route,"r");
		if (!file) return false;
		struct Gate { float x, y, z, dx, dy; UInt32 amber, green; };
		Gate gates[kMaxGates]={};
		unsigned count=0, graphics=0;
		char line[512], mod[128];
		unsigned id=0;
		while (fgets(line,sizeof line,file)) {
			Gate g={};
			float s=0, w=0;
			if (sscanf_s(line,"gate %f %f %f %f %f %f %f",&s,&g.x,&g.y,&g.z,&g.dx,&g.dy,&w)==7) {
				if (count<kMaxGates) gates[count++]=g;
			}
			else if (sscanf_s(line,"graphics %x %x",&g.amber,&g.green)==2) {
				if (graphics<count) { gates[graphics].amber=g.amber; gates[graphics].green=g.green; }
				++graphics;
			}
			else if (sscanf_s(line,"laps %u",&id)==1) out.laps=id;
			else if (!strncmp(line, "player_vehicle ", 15)) {
				const char* after = PluginWord::Read(line + 15, mod, sizeof mod);
				if (after && sscanf_s(after, "%x", &id) == 1) out.playerVehicle = Racing::ResolveForm(mod, id);
			}
		}
		fclose(file);
		if (!count) return false;
		out.x=gates[0].x; out.y=gates[0].y; out.z=gates[0].z;
		//actor heading runs clockwise from +y
		out.heading=std::atan2(gates[0].dx,gates[0].dy);
		//the gate graphics are persistent references at the gate positions, loaded with the plugin,
		//so the nearest one to the start carries the player there with an offset back to gate zero
		for (unsigned i=0;i<count;++i) {
			UInt32 low=gates[i].amber ? gates[i].amber : gates[i].green;
			if (!low) continue;
			UInt32 ref=Racing::ResolveForm(info.plugin,low);
			if (!ref) continue;
			out.ref=ref;
			out.dx=gates[0].x-gates[i].x; out.dy=gates[0].y-gates[i].y; out.dz=gates[0].z-gates[i].z;
			break;
		}
		return out.ref!=0;
	}

	bool CourseDefaults(unsigned course, Racing::StartRequest& request)
	{
		Racing::CourseInfo info;
		Arrival arrival;
		if (!Racing::CourseAt(course,info) || !Racing::CourseWorld(course) || !CourseArrival(course,arrival)) return false;
		request={};
		request.setup=true;
		request.world=Racing::CourseWorld(course);
		Racing::SettingsDefaults(request.laps,request.opponents,request.obstacles,request.raiders);
		if (info.routeDefaults && arrival.laps) request.laps=arrival.laps;
		UInt32 ridden=GetPlayerVehicle() ? ConfigMenu::GetRiddenProfile() : 0;
		Racing::VehicleKind kind=info.kind==Racing::InvalidVehicle ? Racing::Cars : info.kind;
		request.playerBase=ridden && Racing::VehicleForBase(ridden)==kind ? ridden
			: info.routeDefaults && arrival.playerVehicle ? arrival.playerVehicle : Racing::LoanCar();
		if (Racing::VehicleForBase(request.playerBase)!=Racing::Cars) request.obstacles=request.raiders=0;
		if (Racing::CourseIsBuggy(course)) {
			request.opponents=3; request.obstacles=request.raiders=0;
			request.count=1; request.vehicles[0]=request.playerBase;
		}
		if (Racing::CourseIsKart(course)) return RepconnArenaRace::Defaults(request,Racing::ResolveForm);
		return true;
	}

	static void Depart()
	{
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		TESObjectREFR* target=Ref(s_arrival.ref);
		if (!pc || !target) { Log("race travel: arrival reference %08X missing",s_arrival.ref); s_phase=Idle; return; }
		//passengers let out by the dismount are held before the engine can carry them along
		CompanionHold::Settle();
		if (TESObjectREFR* hull=Ref(s_hull)) MoveToRef(hull,target,s_arrival.dx,s_arrival.dy,s_arrival.dz);
		MoveToRef(pc,target,s_arrival.dx,s_arrival.dy,s_arrival.dz);
		s_phase=Travelling; s_timer=0;
		Log("race travel: departing for course %u via %08X offset %.0f/%.0f/%.0f hull %08X",s_course,s_arrival.ref,s_arrival.dx,s_arrival.dy,s_arrival.dz,s_hull);
	}
	static void Arrive()
	{
		if (!Racing::QueueSetup(s_request)) Log("race travel: start request refused on arrival");
		Showtime::Play(Showtime::Cue::RaceArrive);
		s_phase=Idle; s_timer=0;
		Log("race travel: arrived at course %u, race queued",s_course);
	}
	static void ArrivePlain()
	{
		Showtime::Play(Showtime::Cue::WorldArrive);
		s_phase=Idle; s_timer=0;
		Log("race travel: arrived in world %08X",s_plain.world);
	}

	//a seated player never travels, so any ride is left first
	static void Leave(UInt32 veh)
	{
		if (veh) { DismountPlayer(); s_phase=Dismounting; }
		else Depart();
	}

	bool InPlainWorld()
	{
		return s_plain.world && PlayerWorld(PlayerCharacter::GetSingleton())==s_plain.world;
	}

	//companions wait only when the trip starts at the spot just marked, not from inside an arena
	static void HoldCompanions(PlayerCharacter* pc, const char* reason)
	{
		bool here = s_origin.world ? PlayerWorld(pc) == s_origin.world : pc->parentCell && pc->parentCell->refID == s_origin.cell;
		if (here && Ref(s_origin.marker)) CompanionHold::Begin(s_origin.marker, reason);
		else Log("race travel: leaving away from origin %08X, companions keep following", s_origin.marker);
	}

	static bool MarkOrigin(PlayerCharacter* pc, OriginMode mode=OriginMode::KeepHome)
	{
		if (s_marking) return false;
		TESWorldSpace* world=ThisCall<TESWorldSpace*>(kGetRefWorldspace,pc);
		//a loaded mojave circuit is not an away trip; replace stale markers in the home world.
		bool away=s_origin.world != (world ? world->refID : 0) && (InPlainWorld() || Racing::LoadedCourse());
		if (mode==OriginMode::KeepHome && away && Ref(s_origin.marker)) return true;
		bool nested=mode==OriginMode::Departure && away;
		if (nested && s_returnCount==kMaxReturnTrips) {
			CornerMessage("Return from an earlier trip before starting another challenge.");
			return false;
		}
		NiVector3 pos=pc->position, rot={0,0,pc->rotation.z};
		Origin next={0,0,world ? world->refID : 0,pc->parentCell->refID,pos.x,pos.y,pos.z,rot.z};
		unsigned epoch=s_epoch;
		s_marking=true;
		TESObjectREFR* marker=ThisCall<TESObjectREFR*>(kPlaceObject,DataHandler::GetSingleton(),LookupForm(kXMarker),&pos,&rot,
			world ? (TESObjectCELL*)nullptr : pc->parentCell,world,(TESObjectREFR*)nullptr,0,(ExtraDataList*)nullptr);
		if (epoch!=s_epoch) { s_marking=false; return false; }
		if (!marker) { CornerMessage("Could not mark the way home."); s_marking=false; return false; }
		next.marker=marker->refID;
		ThisCall<void>(kSetRefPersists,marker,true);
		if (epoch!=s_epoch) { s_marking=false; return false; }
		UInt32 retired[kMaxReturnTrips+1]={}; unsigned count=0;
		if (nested) s_returns[s_returnCount++]={s_origin,s_plain};
		else {
			retired[count++]=s_origin.marker;
			while (s_returnCount) retired[count++]=s_returns[--s_returnCount].origin.marker;
		}
		//publish ownership before retirement can dispatch; keep earlier arena homes on nested trips.
		s_origin=next;
		for (unsigned i=0; i<count && epoch==s_epoch; ++i) {
			CompanionHold::Release(retired[i], "origin retired");
			if (epoch != s_epoch) break;
			if (TESObjectREFR* old=Ref(retired[i])) ThisCall<void>(kSetRefPersists,old,false);
			if (epoch!=s_epoch) break;
			if (TESObjectREFR* old=Ref(retired[i])) SafeDeleteSpawnedRef(old);
		}
		s_marking=false;
		Log("race travel: marked departure %08X world %08X cell %08X, previous trips %u",next.marker,next.world,next.cell,s_returnCount);
		return epoch==s_epoch;
	}

	bool Begin(unsigned course, const Racing::StartRequest& request)
	{
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		if (s_phase!=Idle || !pc || !pc->parentCell) return false;
		Arrival arrival;
		if (!CourseArrival(course,arrival) || !Ref(arrival.ref)) { CornerMessage("That race world is not available."); return false; }
		if (!MarkOrigin(pc)) return false;
		s_plain={};
		s_course=course; s_request=request; s_request.world=Racing::CourseWorld(course); s_arrival=arrival;
		//chosen before the trip so the world loads in under its sky
		RaceConditions::Choose(s_request.world, {request.weather, request.hour});
		UInt32 veh=GetPlayerVehicle();
		s_hull = veh && ConfigMenu::GetRiddenProfile() == request.playerBase
				&& ArenaVehicleAccess::MayTravel(veh, request.playerBase, s_request.world)
			? veh
			: 0;
		s_origin.hull=s_hull;
		s_timer=0;
		Log("race travel: origin %08X world %08X cell %08X at %.0f/%.0f/%.0f, ride %08X %s",s_origin.marker,s_origin.world,s_origin.cell,
			s_origin.x,s_origin.y,s_origin.z,veh,s_hull ? "comes along" : "stays");
		s_restart=false;
		HoldCompanions(pc, "race");
		Leave(veh);
		return true;
	}

	bool Go(UInt32 world, const Arrival& arrival, UInt32 home, bool bringRide, OriginMode origin)
	{
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		if (s_phase!=Idle || !pc || !pc->parentCell || !world) return false;
		if (!Ref(arrival.ref)) { CornerMessage("That world is not available."); return false; }
		//a second trip from inside the world would make the arena the way home
		if (PlayerWorld(pc)==world) { CornerMessage("You are already there."); return false; }
		if (!MarkOrigin(pc,origin)) return false;
		s_plain={world,home};
		s_course=Racing::CourseCount(); s_request={}; s_arrival=arrival;
		UInt32 veh=GetPlayerVehicle();
		s_hull = bringRide && veh && ArenaVehicleAccess::MayTravel(veh, ConfigMenu::GetRiddenProfile(), world) ? veh : 0;
		s_origin.hull=s_hull;
		s_timer=0; s_restart=false;
		Log("race travel: origin %08X world %08X cell %08X at %.0f/%.0f/%.0f for world %08X, ride %08X %s",
			s_origin.marker,s_origin.world,s_origin.cell,s_origin.x,s_origin.y,s_origin.z,world,veh,s_hull ? "comes along" : "stays");
		HoldCompanions(pc, "trip");
		Leave(veh);
		return true;
	}

	bool Reposition(UInt32 world, const Arrival& arrival, UInt32 home)
	{
		if (s_marking) return false;
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		if (s_phase!=Idle || !pc || !pc->parentCell || !world || PlayerWorld(pc)!=world || !Ref(arrival.ref)) return false;
		//keep the original return marker and personal ride; this only resets the arena arrival.
		s_plain={world,home};
		s_course=Racing::CourseCount(); s_request={}; s_arrival=arrival;
		s_hull=0; s_timer=0; s_restart=true;
		Log("race travel: reposition in world %08X via %08X, home %08X retained",world,arrival.ref,s_origin.marker);
		Leave(GetPlayerVehicle());
		return true;
	}

	bool Restart()
	{
		Racing::StartRequest request;
		Arrival arrival;
		bool loan=false;
		unsigned course=Racing::CurrentCourse();
		if (s_phase!=Idle || s_plain.world || !Racing::CurrentRequest(request,loan) || !CourseArrival(course,arrival) || !Ref(arrival.ref)) return false;
		Racing::QueueEnd();
		s_course=course; s_request=request; s_request.world=Racing::CourseWorld(course); s_arrival=arrival;
		UInt32 veh=GetPlayerVehicle();
		//a loan goes back with the race and the new start lends a fresh one
		s_hull=veh && !loan ? veh : 0;
		s_timer=0; s_restart=true;
		Log("race travel: restarting course %u, ride %08X %s",course,veh,s_hull ? "comes along" : "stays");
		Leave(veh);
		return true;
	}

	//the spot you left, or the course's own Mojave home when that spot was never kept
	static TESObjectREFR* WayHome()
	{
		if (TESObjectREFR* marker=Ref(s_origin.marker)) return marker;
		if (s_plain.world) return Ref(s_plain.home);
		return Ref(Racing::CourseHome(Racing::CurrentCourse()));
	}

	bool CanReturn() { return s_phase==Idle && (Racing::LoadedCourse() || InPlainWorld()) && WayHome(); }
	bool Busy() { return s_phase!=Idle; }
	bool KeepsOrigin(UInt32 marker)
	{
		if (!marker) return false;
		if (marker == s_origin.marker) return true;
		for (unsigned i = 0; i < s_returnCount; ++i)
			if (s_returns[i].origin.marker == marker) return true;
		return false;
	}

	static void DepartHome()
	{
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		TESObjectREFR* home=Ref(s_destination);
		if (!pc || !home) { s_phase=Idle; return; }
		if (TESObjectREFR* hull=Ref(s_hull)) MoveToRef(hull,home,0,0,0);
		MoveToRef(pc,home,0,0,0);
		s_phase=HomeTravelling; s_timer=0;
		Log("race travel: heading home to %08X hull %08X",s_destination,s_hull);
	}
	static void Home()
	{
		UInt32 retired=s_origin.marker;
		unsigned epoch=s_epoch;
		s_marking=true;
		ReturnTrip previous=s_returnCount ? s_returns[--s_returnCount] : ReturnTrip{};
		s_origin=previous.origin; s_plain=previous.plain;
		s_hull=s_destination=s_homeWorld=s_homeCell=0; s_phase=Idle; s_timer=0;
		CompanionHold::Release(retired, "home");
		if (epoch == s_epoch)
			if (TESObjectREFR* marker = Ref(retired)) ThisCall<void>(kSetRefPersists, marker, false);
		if (epoch==s_epoch) if (TESObjectREFR* marker=Ref(retired)) SafeDeleteSpawnedRef(marker);
		s_marking=false;
		Log("race travel: home, previous origin %08X world %08X trips %u",s_origin.marker,s_plain.world,s_returnCount);
	}

	bool Return()
	{
		if (s_marking) return false;
		TESObjectREFR* home=s_phase==Idle ? WayHome() : nullptr;
		if (!home) return false;
		if (!Ref(s_origin.marker)) s_origin={};
		TESWorldSpace* world=ThisCall<TESWorldSpace*>(kGetRefWorldspace,home);
		s_destination=home->refID;
		s_homeWorld=world ? world->refID : 0;
		s_homeCell=home->parentCell ? home->parentCell->refID : 0;
		if (Racing::Active()) Racing::QueueEnd();
		UInt32 veh=GetPlayerVehicle();
		//only the ride that came along goes back, a loan stays with the race
		s_hull = veh && veh == s_origin.hull
				&& ArenaVehicleAccess::MayTravel(veh, ConfigMenu::GetRiddenProfile(), s_homeWorld)
			? veh
			: 0;
		s_timer=0;
		if (veh) { DismountPlayer(); s_phase=HomeDismounting; }
		else DepartHome();
		return true;
	}

	static bool HullReady()
	{
		if (!s_hull) return true;
		TESObjectREFR* hull=Ref(s_hull);
		return hull && hull->GetRefNiNode();
	}

	void Update(float dt)
	{
		if (s_phase==Idle || !std::isfinite(dt)) return;
		s_timer+=dt;
		PlayerCharacter* pc=PlayerCharacter::GetSingleton();
		if (!pc) return;
		switch (s_phase) {
		case Dismounting:
			//the player never travels while still seated, the trip is dropped instead
			if (!GetPlayerVehicle()) Depart();
			else if (s_timer>kMountTimeout) {
				CornerMessage(s_plain.world ? "Could not leave the ride." : "Could not leave the ride. Race not started.");
				if (s_restart) { s_phase=Idle; s_timer=0; }
				else Home();
			}
			break;
		case Travelling:
			if (!Playing()) break;
			//courses sharing a world load as the first row for that world, the destination picks its own by kind
			if (!s_plain.world && Racing::LoadedCourse() && Racing::CurrentCourse()!=s_course && !Racing::Active()) {
				Racing::CourseInfo info;
				if (Racing::CourseAt(s_course,info)) Racing::SelectCourseForKind(info.kind);
			}
			if (s_plain.world ? PlayerWorld(pc)==s_plain.world
				: Racing::CurrentCourse()==s_course && Racing::LoadedCourse() && !Racing::Active()) {
				if (!HullReady()) {
					if (s_timer>kTravelTimeout) { Log("race travel: ride never arrived"); s_hull=0; s_plain.world ? ArrivePlain() : Arrive(); }
					break;
				}
				if (s_hull) {
					if (s_plain.world || Racing::VehicleForBase(s_request.playerBase)==Racing::Cars)
						OneBody::Relocate(Ref(s_hull),{s_arrival.x,s_arrival.y,s_arrival.z},s_arrival.heading);
					MountPlayerOn(s_hull);
					s_phase=Mounting; s_timer=0;
				}
				else if (s_plain.world) ArrivePlain();
				else Arrive();
			}
			else if (s_timer>kTravelTimeout) { Log("race travel: arrival timed out, course %u world %08X",s_course,s_plain.world); CornerMessage("The world did not load."); s_phase=Idle; }
			break;
		case Mounting:
			if (GetPlayerVehicle()==s_hull || s_timer>kMountTimeout) s_plain.world ? ArrivePlain() : Arrive();
			break;
		case HomeDismounting:
			if (!GetPlayerVehicle()) DepartHome();
			else if (s_timer>kMountTimeout) { CornerMessage("Could not leave the ride."); s_phase=Idle; s_timer=0; }
			break;
		case HomeTravelling:
			if (!Playing()) break;
			if ((s_homeWorld && PlayerWorld(pc)==s_homeWorld) || (!s_homeWorld && pc->parentCell && pc->parentCell->refID==s_homeCell)) {
				if (!HullReady()) { if (s_timer>kTravelTimeout) { s_hull=0; Home(); } break; }
				if (s_hull) { MountPlayerOn(s_hull); s_phase=HomeMounting; s_timer=0; }
				else Home();
			}
			else if (s_timer>kTravelTimeout) { Log("race travel: return timed out"); s_phase=Idle; }
			break;
		case HomeMounting:
			if (GetPlayerVehicle()==s_hull || s_timer>kMountTimeout) Home();
			break;
		default: break;
		}
	}

	void Reset() { ++s_epoch; s_returnCount=0; s_origin={}; s_plain={}; s_hull=s_destination=s_homeWorld=s_homeCell=0; s_phase=Idle; s_timer=0; s_restart=false; }

	void Save(NVSESerializationInterface* ser)
	{
		if (!s_origin.marker || !ser->OpenRecord('DRTV',3)) return;
		ser->WriteRecordData(&s_origin,sizeof s_origin);
		ser->WriteRecordData(&s_plain,sizeof s_plain);
		ser->WriteRecordData(&s_returnCount,sizeof s_returnCount);
		if (s_returnCount) ser->WriteRecordData(s_returns,sizeof(ReturnTrip)*s_returnCount);
	}
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		Origin origin;
		Plain plain;
		ReturnTrip previous[kMaxReturnTrips]; unsigned count=0;
		bool v3=version==3 && length>=sizeof origin+sizeof plain+sizeof count;
		bool v2=version==2 && length==sizeof origin+sizeof plain;
		if (!(v3 || v2 || (version==1 && length==sizeof origin)) || ser->ReadRecordData(&origin,sizeof origin)!=sizeof origin) return;
		if ((v3 || v2) && ser->ReadRecordData(&plain,sizeof plain)!=sizeof plain) return;
		if (v3) {
			if (ser->ReadRecordData(&count,sizeof count)!=sizeof count || count>kMaxReturnTrips
				|| length!=sizeof origin+sizeof plain+sizeof count+count*sizeof(ReturnTrip)) return;
			if (count && ser->ReadRecordData(previous,count*sizeof(ReturnTrip))!=count*sizeof(ReturnTrip)) return;
			for (unsigned i=0; i<count; ++i) {
				auto& trip=previous[i];
				if (trip.origin.marker && !ser->ResolveRefID(trip.origin.marker,&trip.origin.marker)) trip.origin={};
				if (trip.origin.hull && !ser->ResolveRefID(trip.origin.hull,&trip.origin.hull)) trip.origin.hull=0;
				if (trip.origin.world && !ser->ResolveRefID(trip.origin.world,&trip.origin.world)) trip.origin.world=0;
				if (trip.origin.cell && !ser->ResolveRefID(trip.origin.cell,&trip.origin.cell)) trip.origin.cell=0;
				if (trip.plain.world && !ser->ResolveRefID(trip.plain.world,&trip.plain.world)) trip.plain={};
				if (trip.plain.home && !ser->ResolveRefID(trip.plain.home,&trip.plain.home)) trip.plain.home=0;
			}
		}
		if (plain.world && !ser->ResolveRefID(plain.world,&plain.world)) plain={};
		if (plain.home && !ser->ResolveRefID(plain.home,&plain.home)) plain.home=0;
		if (!ser->ResolveRefID(origin.marker,&origin.marker)) return;
		if (origin.hull && !ser->ResolveRefID(origin.hull,&origin.hull)) origin.hull=0;
		if (origin.world && !ser->ResolveRefID(origin.world,&origin.world)) origin.world=0;
		if (origin.cell && !ser->ResolveRefID(origin.cell,&origin.cell)) origin.cell=0;
		s_origin=origin; s_plain=plain; s_phase=Idle;
		s_returnCount=count;
		for (unsigned i=0; i<count; ++i) s_returns[i]=previous[i];
		Log("race travel: origin %08X restored",s_origin.marker);
	}
}
