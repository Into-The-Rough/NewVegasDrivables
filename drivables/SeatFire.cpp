#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/netimmerse.h"
#include "drivables/RideContinuation.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/BicycleAudioState.h"
#include "audio/VehicleImpactProfile.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/DriverSeatApi.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/Hostility.h"
#include "drivables/PlayerSide.h"
#include "drivables/RaceWeapons.h"
#include "drivables/RideApi.h"
#include "drivables/SceneApi.h"
#include "drivables/SceneQueries.h"
#include "drivables/SeatFire.h"
#include "drivables/SeatFirePolicy.h"
#include "drivables/SeatAimPolicy.h"
#include "drivables/ArmSequenceTrace.h"
#include "drivables/SeatOccupancy.h"
#include "drivables/SeatSight.h"
#include "drivables/SeatedBody.h"
#include "drivables/GlassDamageRuntime.h"
#include "drivables/SessionLimits.h"
#include "drivables/VehicleCombat.h"
#include "drivables/WeaponFire.h"
#include <cmath>
#include <cstring>

namespace Drivables::SeatFire {
	using namespace SeatFirePolicy;

	//every ai ride's seats and the player's
	constexpr UInt32 kShooters = (kMaxAiSessions + 1) * kPassengerCapacity;
	constexpr UInt32 kMaxScanned = 512;
	//layer 6 projectile under the ride's own group, the filter the player's drive-by aims with
	constexpr UInt8 kProjectileLayer = 6;
	//frames a shooter's slot outlives its last update
	constexpr UInt32 kStaleFrames = 120;
	//s between two logs of a held target's aim
	constexpr float kAimLogEvery = 1.0f;

	struct Shooter {
		UInt32 vehicleID = 0, actorID = 0, seat = 0;
		UInt32 targetID = 0;
		bool attacker = false, nodeLogged = false;
		float look = 0, cooldown = 0, quiet = kQuietSeconds, gunRetry = 0, refusalTimer = 0, blindTimer = 0;
		UInt32 sightMisses = 0, shots = 0, rng = 0, lastFrame = 0;
		//the target and barrel error the aim was last logged for
		UInt32 aimLogTarget = 0;
		float aimLogError = 0, aimClock = 0;
		//the target the arms were traced for at its first shot, and s left to the trace a second on
		UInt32 traceTarget = 0;
		float traceTimer = 0;
		Refusal lastRefusal = Refusal::None;
		Rhythm rhythm;
		//the last survey of its own ride, kept while the line barely turns and the glass and doors stand as they did
		SeatSight::Seen seen;
		Vec surveyEye, surveyDir;
		UInt64 surveyKey = 0;
		bool surveyed = false;
	};

	//the ride's RotControl frame in the world
	struct Frame {
		NiVector3 t = {};
		NiMatrix33 r = {};
		float scale = 1;

		NiVector3 ToWorld(const Vec& v) const
		{
			return {t.x + (r.cr[0][0] * v.x + r.cr[0][1] * v.y + r.cr[0][2] * v.z) * scale,
				t.y + (r.cr[1][0] * v.x + r.cr[1][1] * v.y + r.cr[1][2] * v.z) * scale,
				t.z + (r.cr[2][0] * v.x + r.cr[2][1] * v.y + r.cr[2][2] * v.z) * scale};
		}

		Vec ToLocal(const NiVector3& w) const
		{
			float x = w.x - t.x, y = w.y - t.y, z = w.z - t.z;
			return {(r.cr[0][0] * x + r.cr[1][0] * y + r.cr[2][0] * z) / scale,
				(r.cr[0][1] * x + r.cr[1][1] * y + r.cr[2][1] * z) / scale,
				(r.cr[0][2] * x + r.cr[1][2] * y + r.cr[2][2] * z) / scale};
		}
	};

	struct Ride {
		TESObjectREFR* vehicle = nullptr;
		UInt32 vehicleID = 0;
		const char* name = "vehicle";
		Actor* driver = nullptr;
		Frame frame;
		//the occupied seats, the driver's first when it has one, and who sits in each
		Vec seats[kPassengerCapacity + 1];
		UInt32 seatIDs[kPassengerCapacity + 1] = {};
		UInt32 seatOf[kPassengerCapacity + 1] = {}; //0 for the driver, else the passenger seat counted from 1
		UInt32 occupied = 0;
		UInt32 huntID = 0, filter = 0;
		NiVector3 boundCentre = {};
		float boundRadius = 0;
		bool glassBreaks = false;
	};

	struct Aim {
		NiVector3 point = {};
		UInt32 rideID = 0; //the ride the target sits in, aimed at through its hull
	};

	static Shooter s_shooters[kShooters];
	static bool s_enabled = true;
	static UInt32 s_lookFrame = 0, s_looks = 0;

	void Init()
	{
		char path[MAX_PATH];
		GetModuleFileNameA(nullptr, path, MAX_PATH);
		char* slash = strrchr(path, '\\');
		if (slash) *slash = '\0';
		strcat_s(path, "\\Data\\config\\DrivablesDriveBy.ini");
		s_enabled = GetPrivateProfileIntA("SeatFire", "bSeatFire", 1, path) != 0;
		Log("seat fire: %s, quiet %.0f s, look every %.1f s, %u candidates and %u sight rays a look, %u looks a frame",
			s_enabled ? "enabled" : "disabled", kQuietSeconds, kLookInterval, kCandidates, kSightRays, kLooksPerFrame);
	}

	bool Enabled() { return s_enabled; }

	void Reset()
	{
		for (Shooter& s : s_shooters) s = Shooter();
		s_lookFrame = s_looks = 0;
		SeatSight::Reset();
	}

	static float Roll(Shooter& s)
	{
		UInt32 x = s.rng ? s.rng : s.actorID * 2654435761u + 1;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		s.rng = x;
		return (x & 0xFFFFFF) / 16777216.0f;
	}

	static Actor* LiveActor(UInt32 refID)
	{
		TESForm* form = refID ? LookupForm(refID) : nullptr;
		if (!form || !form->IsActor()) return nullptr;
		Actor* actor = (Actor*)form;
		return !actor->IsDeleted() && !actor->GetDisabled() && !actor->GetDead() && actor->parentCell ? actor : nullptr;
	}

	static const char* EditorID(TESForm* form, const char* fallback)
	{
		const char* id = form ? form->GetEditorID() : nullptr;
		return id && *id ? id : fallback;
	}

	static float Distance(const NiVector3& a, const NiVector3& b)
	{
		float dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
		return sqrtf(dx * dx + dy * dy + dz * dz);
	}

	static bool ReadRide(Ride& ride, TESObjectREFR* vehicle, Actor* driver)
	{
		UInt8* root = vehicle && vehicle->parentCell ? GetVehicleNode(vehicle) : nullptr;
		auto* frame = root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)(root, "RotControl") : nullptr;
		if (!frame) return false;
		ride = Ride();
		ride.vehicle = vehicle;
		ride.vehicleID = vehicle->refID;
		ride.name = EditorID(vehicle->baseForm, "vehicle");
		ride.driver = driver && !driver->GetDead() ? driver : nullptr;
		ride.frame.t = frame->m_transformWorld.translate;
		ride.frame.r = frame->m_transformWorld.rotate;
		ride.frame.scale = std::isfinite(frame->m_transformWorld.scale) && frame->m_transformWorld.scale > 0.001f
			? frame->m_transformWorld.scale
			: 1.0f;
		NiVector3 seat;
		if (ride.driver && ResolveDriverBodySeat(vehicle, seat)) {
			ride.seats[ride.occupied] = {seat.x, seat.y, seat.z};
			ride.seatIDs[ride.occupied] = ride.driver->refID;
			ride.seatOf[ride.occupied++] = 0;
		}
		for (UInt32 i = 0; i < kPassengerCapacity; i++) {
			SeatOccupancy::OccupantInfo info;
			if (!SeatOccupancy::Inspect(ride.vehicleID, i, info)) continue;
			ride.seats[ride.occupied] = {info.seatX, info.seatY, info.seatZ};
			ride.seatIDs[ride.occupied] = info.actorID;
			ride.seatOf[ride.occupied++] = i + 1;
		}
		ride.huntID = RideTargetForVehicle(ride.vehicleID);
		VehicleSessionState* bank = SessionForVehicle(ride.vehicleID);
		ride.glassBreaks = bank && bank->cfg.glassShatter;
		ride.filter = VehicleFilterInfo(vehicle, kProjectileLayer);
		if (NiBound* bound = ((NiAVObject*)root)->m_kWorldBound) {
			ride.boundCentre = bound->center;
			ride.boundRadius = std::isfinite(bound->radius) ? bound->radius : 0;
		}
		return true;
	}

	static bool Member(const Ride& ride, UInt32 refID)
	{
		if (ride.driver && ride.driver->refID == refID) return true;
		for (UInt32 i = 0; i < ride.occupied; i++)
			if (ride.seatIDs[i] == refID) return true;
		return false;
	}

	//it fights the ride's driver, its crew or the ride itself, the driver fights it or the ride hunts it
	static bool AttacksRide(const Ride& ride, Actor* actor)
	{
		if (!actor) return false;
		if (actor->refID == ride.huntID || (ride.driver && ride.driver->combatTarget == actor)) return true;
		Actor* aim = actor->combatTarget;
		if (!aim) return false;
		if ((TESObjectREFR*)aim == ride.vehicle) return true;
		for (UInt32 i = 0; i < ride.occupied; i++)
			if (LookupForm(ride.seatIDs[i]) == (TESForm*)aim) return true;
		//the combat surrogate stands in for the ride's sky-parked occupants
		return CombatSurrogateHull(aim->refID) == ride.vehicleID;
	}

	//an actor on its legs is aimed at its chest, one in a ride through that ride's hull
	static bool AimAt(Actor* target, Aim& aim)
	{
		aim = Aim();
		UInt32 rideID = ActorVehicle(target->refID);
		TESForm* form = rideID ? LookupForm(rideID) : nullptr;
		if (form && form->GetIsReference() && ((TESObjectREFR*)form)->parentCell) {
			TESObjectREFR* ride = (TESObjectREFR*)form;
			aim.rideID = rideID;
			aim.point = {ride->position.x, ride->position.y, ride->position.z + kRideAimHeight};
			return true;
		}
		if (target->GetIsGhost()) return false;
		float scale = target->GetScale();
		if (!std::isfinite(scale) || scale <= 0) scale = 1.0f;
		aim.point = {target->position.x, target->position.y, target->position.z + kChestHeight * scale};
		return true;
	}

	static Struck StruckBy(const Ride& ride, Actor* shooter, TESObjectREFR* owner, UInt32 targetID, UInt32 targetRideID)
	{
		if (!owner) return Struck::Solid;
		if (owner->refID == targetID || (targetRideID && owner->refID == targetRideID)) return Struck::Target;
		bool playerSide = PlayerSide::Holds(shooter);
		if (owner->IsActor() && !IsRegisteredVehicleActor(owner)) {
			if (Member(ride, owner->refID)) return Struck::Crew;
			if (((Actor*)owner)->GetDead()) return Struck::Solid;
			if (playerSide && PlayerSide::Holds((Actor*)owner)) return Struck::Friendly;
			return Hostility::Attacks(shooter->refID, owner->refID) || AttacksRide(ride, (Actor*)owner) ? Struck::Hostile
																										: Struck::Friendly;
		}
		if (!IsDrivableRef(owner->refID)) return Struck::Solid;
		Actor* rider = LiveActor(VehicleDriver(owner->refID));
		if (!rider) return Struck::Solid;
		if (Member(ride, rider->refID)) return Struck::Crew;
		if (playerSide && PlayerSide::Holds(rider)) return Struck::FriendlyRide;
		if (owner->refID == ride.huntID) return Struck::HostileRide;
		return Hostility::Attacks(shooter->refID, rider->refID) || AttacksRide(ride, rider) ? Struck::HostileRide
																							: Struck::FriendlyRide;
	}

	//the first thing a round from here to the aim would meet, the ride and the shooter themselves seen through
	static Struck SightLine(const Ride& ride, Actor* shooter, const NiVector3& from, const NiVector3& to, UInt32 targetID,
		UInt32 targetRideID)
	{
		SceneQueries::Context context;
		SceneQueries::RayRequest request{from, to, ride.filter, false, ride.vehicleID, shooter->refID, false};
		float fraction = 1.0f;
		TESObjectREFR* owner = nullptr;
		bool complete = false;
		SceneQueries::RayOutputs outputs{&fraction};
		outputs.owner = &owner;
		outputs.complete = &complete;
		if (!SceneQueries::ProbeRay(context, request, outputs)) return complete ? Struck::Nothing : Struck::Solid;
		return StruckBy(ride, shooter, owner, targetID, targetRideID);
	}

	static Shooter* Claim(UInt32 vehicleID, UInt32 seat, UInt32 actorID)
	{
		UInt32 frame = DrivablesFrame();
		Shooter* free = nullptr;
		for (Shooter& s : s_shooters) {
			if (s.vehicleID == vehicleID && s.seat == seat) {
				if (s.actorID != actorID) s = Shooter();
				free = &s;
				break;
			}
			if (!free && (!s.vehicleID || frame - s.lastFrame > kStaleFrames)) free = &s;
		}
		if (!free) return nullptr;
		if (free->vehicleID != vehicleID || free->seat != seat || free->actorID != actorID) {
			*free = Shooter();
			free->vehicleID = vehicleID;
			free->seat = seat;
			free->actorID = actorID;
			free->look = (seat - 1) * kLookStagger;
		}
		free->lastFrame = frame;
		return free;
	}

	static void Drop(Shooter& s, const char* why)
	{
		if (!s.targetID) return;
		Log("seat fire: %08X seat %u %08X drops %08X, %s, %u rounds fired", s.vehicleID, s.seat, s.actorID, s.targetID, why,
			s.shots);
		s.targetID = 0;
		s.attacker = false;
		s.sightMisses = 0;
		s.rhythm = Rhythm();
	}

	static void Refuse(Shooter& s, Refusal refusal)
	{
		if (s.cooldown < kHoldRetry) s.cooldown = kHoldRetry;
		if (refusal == s.lastRefusal && (s.refusalTimer > 0 || refusal == Refusal::NoGun)) return;
		s.lastRefusal = refusal;
		s.refusalTimer = kRefusalLogGap;
		Log("seat fire: %08X seat %u %08X holds fire at %08X, %s", s.vehicleID, s.seat, s.actorID, s.targetID, Name(refusal));
	}

	static float Blocker(const Shooter& s, Window window)
	{
		const Shell& shell = s.seen.shell;
		if (window == Window::Body) return shell.solid;
		if (window == Window::FarPane && shell.pane <= kOwnPaneReach) return shell.otherPane;
		return shell.pane;
	}

	static const char* BlockerName(const Shooter& s, Window window)
	{
		const char* name = window == Window::Body ? s.seen.solidName : s.seen.paneName;
		return name && *name ? name : "an unnamed shape";
	}

	static void RefuseWindow(const Ride& ride, Shooter& s, Window window, float range)
	{
		Refusal refusal = Blocked(window);
		bool repeat = refusal == s.lastRefusal && s.refusalTimer > 0;
		Refuse(s, refusal);
		if (!repeat)
			Log("seat fire: %s %08X seat %u cannot see %08X out of its ride, %s %s at %.0f of %.0f units", ride.name,
				ride.vehicleID, s.seat, s.targetID, Name(window), BlockerName(s, window), Blocker(s, window), range);
	}

	//the window the seat would fire through toward a point, false while this frame's surveys are spent
	static bool WindowFor(const Ride& ride, Shooter& s, const Vec& eye, const NiVector3& point, Window& window, float& range)
	{
		Vec line = Sub(ride.frame.ToLocal(point), eye);
		float length = Length(line);
		range = length * ride.frame.scale;
		window = Window::Body;
		if (!(length > 1.0f)) return true;
		Vec dir = {line.x / length, line.y / length, line.z / length};
		UInt64 key = SeatSight::ShellKey(ride.vehicle);
		if (!s.surveyed || s.surveyKey != key || !Reuse(eye, dir, s.surveyEye, s.surveyDir)) {
			NiVector3 from = ride.frame.ToWorld(eye);
			float span = Distance(from, point);
			if (!(span > 1.0f)) return true;
			NiVector3 way = {(point.x - from.x) / span, (point.y - from.y) / span, (point.z - from.z) / span};
			SeatSight::Seen seen;
			if (!SeatSight::Survey(ride.vehicle, from, way, seen)) return false;
			s.seen = seen;
			s.surveyed = true;
			s.surveyKey = key;
			s.surveyEye = eye;
			s.surveyDir = dir;
		}
		window = Through(s.seen.shell, range, ride.glassBreaks);
		return true;
	}

	//the first round through the seat's own pane breaks it, a pane that will not go stays in the way
	static bool Smash(const Ride& ride, Shooter& s, Actor* target, const RideContinuation::Token& token, bool& current)
	{
		const UInt8 bit = s.seen.shell.paneBit;
		const char* pane = BlockerName(s, Window::Smash);
		const float distance = s.seen.shell.pane;
		ShatterGlassPanel(ride.vehicle, bit, "its own passenger fires through it");
		current = RideContinuation::Current(token) && LookupForm(ride.vehicleID) == (TESForm*)ride.vehicle;
		if (!current) return false;
		bool gone = (VehicleGlassState(ride.vehicleID) & bit) != 0;
		Log("seat fire: %s %08X seat %u %08X %s its own pane %s (bit %02X) %.0f units out to fire at %s %08X", ride.name,
			ride.vehicleID, s.seat, s.actorID, gone ? "smashes" : "cannot smash", pane, bit, distance,
			EditorID(target->baseForm, "actor"), target->refID);
		return gone;
	}

	static TESObjectWEAP* EquippedGun(Actor* actor)
	{
		BaseProcess* process = actor->baseProcess;
		//the weapon and ammo entries the shot nulls exist from middle high up, a race world withholds every rider's gun
		if (!process || process->processLevel > 1 || RaceWeapons::Blocked(actor)) return nullptr;
		ContChangesEntry* info = process->GetWeaponInfo();
		return info && WeaponFire::GunUsable(info->type) ? (TESObjectWEAP*)info->type : nullptr;
	}

	static Vec Shoulder(const SeatOccupancy::OccupantInfo& info) { return {info.seatX, info.seatY, info.seatZ + kShoulderHeight}; }

	//the body's neck carried into the ride's frame, inside its cab whatever the seat's height, else the seat's shoulder
	static Vec Eye(const Ride& ride, Actor* actor, const SeatOccupancy::OccupantInfo& info, bool* fromBody = nullptr)
	{
		NiVector3 neck;
		bool body = SeatedBody::NeckInSeat(actor, neck) && Length({neck.x, neck.y, neck.z}) <= kMuzzleLeash;
		if (fromBody) *fromBody = body;
		if (!body) return Shoulder(info);
		return SeatToRide({info.seatX, info.seatY, info.seatZ}, info.seatYaw, {neck.x, neck.y, neck.z}, ride.frame.scale);
	}

	//the rifle's projectile node when it sits where the body does, else the eye
	static NiVector3 Muzzle(const Ride& ride, Shooter& s, Actor* actor, const SeatOccupancy::OccupantInfo& info, const Vec& eye)
	{
		NiVector3 from = ride.frame.ToWorld(eye);
		NiNode* node = actor->GetProjectileNode();
		float stray = node ? Distance(node->m_transformWorld.translate, from) : -1.0f;
		bool trusted = node && std::isfinite(stray) && stray <= kMuzzleLeash;
		if (!s.nodeLogged) {
			s.nodeLogged = true;
			bool body = false;
			Vec seen = Eye(ride, actor, info, &body);
			Log("seat fire: %s %08X seat %u %08X sees from %s %.0f/%.0f/%.0f, %.0f over its seat point, rounds leave on that line "
				"nearest %s, node %.0f units from the eye",
				ride.name, s.vehicleID, s.seat, s.actorID, body ? "its neck" : "the seat's shoulder", seen.x, seen.y, seen.z,
				seen.z - info.seatZ, trusted ? "the gun's projectile node" : "the eye", stray);
		}
		return trusted ? node->m_transformWorld.translate : from;
	}

	static void Take(const Ride& ride, Shooter& s, Actor* target, const Candidate& candidate,
		const SeatOccupancy::OccupantInfo& info, const Vec& eye, const Aim& aim)
	{
		bool held = s.targetID != 0;
		UInt32 previous = s.targetID;
		if (held) Drop(s, "an attacker of the ride comes first");
		s.targetID = target->refID;
		s.attacker = candidate.attacker;
		s.sightMisses = 0;
		s.rhythm = Rhythm();
		float aimDelay = AimDelay(Roll(s));
		if (s.cooldown < aimDelay) s.cooldown = aimDelay;
		Vec dir = Sub(ride.frame.ToLocal(aim.point), eye);
		Log("seat fire: %s %08X seat %u %08X takes %s %08X (%s%s), range %.0f, bearing %.0f, elevation %.0f%s", ride.name,
			ride.vehicleID, s.seat, s.actorID, EditorID(target->baseForm, "actor"), target->refID,
			candidate.attacker ? "attacker of the ride" : "hostile", aim.rideID ? ", in a ride" : "", candidate.range,
			Bearing(info.seatYaw, dir), Elevation(dir), previous ? ", over a bystander" : "");
	}

	//a look at the nearby actors, the cheap rules first, the engine's hostility and sight rays only for the nearest few
	static bool Look(const Ride& ride, Shooter& s, Actor* shooter, float reach, const SeatOccupancy::OccupantInfo& info,
		const Vec& eye, const RideContinuation::Token& token)
	{
		UInt32 frame = DrivablesFrame();
		if (s_lookFrame != frame) {
			s_lookFrame = frame;
			s_looks = 0;
		}
		if (s_looks >= kLooksPerFrame) return true;
		++s_looks;
		s.look = kLookInterval;
		if (s.targetID && s.attacker) return true;
		bool attackersOnly = s.targetID != 0;
		//a shooter on the player's side never takes the player's side
		bool playerSide = PlayerSide::Holds(shooter);
		const Vec& shoulder = eye;
		UInt32 ids[kMaxScanned + 1];
		UInt32 count = 0;
		if (PlayerCharacter* player = PlayerCharacter::GetSingleton()) ids[count++] = player->refID;
		if (ProcessManager* manager = ProcessManager::Get()) {
			UInt32 walked = 0;
			for (auto node = manager->highActors.Head(); node && walked++ < kMaxScanned; node = node->next)
				if (node->data && count <= kMaxScanned) ids[count++] = node->data->refID;
		}
		Candidate best[kCandidates];
		Aim aims[kCandidates];
		UInt32 kept = 0;
		float coarse = reach + kRideAimHeight + 500.0f;
		for (UInt32 i = 0; i < count; i++) {
			Actor* actor = LiveActor(ids[i]);
			if (!actor || actor == shooter || Member(ride, ids[i]) || ids[i] == s.targetID) continue;
			float dx = actor->position.x - ride.frame.t.x, dy = actor->position.y - ride.frame.t.y;
			if (dx * dx + dy * dy > coarse * coarse) continue;
			if (actor->parentCell != ride.vehicle->parentCell
				&& (!actor->parentCell->worldSpace || actor->parentCell->worldSpace != ride.vehicle->parentCell->worldSpace))
				continue;
			if (IsRegisteredVehicleActor(actor) || IsCombatSurrogate(ids[i])) continue;
			Aim aim;
			if (!AimAt(actor, aim) || aim.rideID == ride.vehicleID) continue;
			Vec dir = Sub(ride.frame.ToLocal(aim.point), shoulder);
			Candidate candidate{ids[i], AttacksRide(ride, actor) || (aim.rideID && aim.rideID == ride.huntID),
				Length(dir) * ride.frame.scale};
			if (candidate.range > reach || (attackersOnly && !candidate.attacker)) continue;
			if (InArc(info.seatY, info.seatYaw, dir) != Arc::Inside) continue;
			if (playerSide && PlayerSide::Holds(actor)) continue;
			UInt32 at = kept < kCandidates ? kept++ : kCandidates;
			while (at > 0 && Before(candidate, best[at - 1])) {
				if (at < kCandidates) {
					best[at] = best[at - 1];
					aims[at] = aims[at - 1];
				}
				--at;
			}
			if (at < kCandidates) {
				best[at] = candidate;
				aims[at] = aim;
			}
		}
		UInt32 rays = 0;
		NiVector3 from = ride.frame.ToWorld(shoulder);
		for (UInt32 i = 0; i < kept; i++) {
			if (!best[i].attacker) {
				bool hostile = Hostility::Attacks(shooter->refID, best[i].id);
				if (!RideContinuation::Current(token)) return false;
				if (!hostile) continue;
			}
			if (rays++ >= kSightRays) break;
			Actor* target = LiveActor(best[i].id);
			if (!target) continue;
			Window window;
			float range = 0;
			if (!WindowFor(ride, s, eye, aims[i].point, window, range)) {
				s.look = 0;
				return true;
			}
			if (Blocked(window) != Refusal::None) {
				if (s.blindTimer <= 0) {
					s.blindTimer = kRefusalLogGap;
					Log("seat fire: %s %08X seat %u cannot see %s %08X out of its ride, %s %s at %.0f of %.0f units", ride.name,
						ride.vehicleID, s.seat, EditorID(target->baseForm, "actor"), target->refID, Name(window),
						BlockerName(s, window), Blocker(s, window), range);
				}
				continue;
			}
			Struck struck = SightLine(ride, shooter, from, aims[i].point, best[i].id, aims[i].rideID);
			if (!RideContinuation::Current(token)) return false;
			if (Sight(struck) != Refusal::None) continue;
			if (s.targetID && !GivesWay(s.attacker, best[i].attacker)) return true;
			Take(ride, s, target, best[i], info, eye, aims[i]);
			return true;
		}
		return true;
	}

	//a held target is kept while it lives, stands in reach and in the seat's arc
	static void Validate(const Ride& ride, Shooter& s, float reach, const SeatOccupancy::OccupantInfo& info, const Vec& eye)
	{
		if (!s.targetID) return;
		Actor* target = LiveActor(s.targetID);
		Aim aim;
		if (!target || !AimAt(target, aim)) {
			Drop(s, target ? "it hides in a sealed ride" : "it died or left");
			return;
		}
		Vec dir = Sub(ride.frame.ToLocal(aim.point), eye);
		if (Length(dir) * ride.frame.scale > reach * kHoldSlack) Drop(s, "out of range");
		else if (InArc(info.seatY, info.seatYaw, dir) != Arc::Inside) Drop(s, "out of arc");
	}

	//where a travelling round leaves the ride's bound, a round born inside the hull would meet it
	static NiVector3 ClearOfHull(const Ride& ride, const NiVector3& muzzle, const NiVector3& dir)
	{
		float cx = ride.boundCentre.x - muzzle.x, cy = ride.boundCentre.y - muzzle.y, cz = ride.boundCentre.z - muzzle.z;
		float along = cx * dir.x + cy * dir.y + cz * dir.z;
		float inside = ride.boundRadius * ride.boundRadius - (cx * cx + cy * cy + cz * cz - along * along);
		if (!(ride.boundRadius > 0) || inside <= 0) return muzzle;
		float exit = along + sqrtf(inside);
		if (exit <= 0) return muzzle;
		exit += 10.0f;
		return {muzzle.x + dir.x * exit, muzzle.y + dir.y * exit, muzzle.z + dir.z * exit};
	}

	//the barrel as the after-animation pass read it against the wanted line, before and after its correction, on a shot
	//when it has moved since and once a second while a target is held
	static void LogAim(const Ride& ride, Shooter& s, Actor* shooter, const SeatAimPolicy::Reading& r, bool shot)
	{
		using namespace SeatAimPolicy;
		bool read = r.source != Barrel::None;
		float after = read ? Between(r.barrel, r.wanted) : -1;
		Angles raw{r.barrel.yaw - r.correction.yaw, r.barrel.pitch - r.correction.pitch};
		float before = read ? Between(raw, r.wanted) : -1;
		if (shot) {
			if (s.aimLogTarget == s.targetID && std::fabs(after - s.aimLogError) < kLogStep) return;
			s.aimLogTarget = s.targetID;
			s.aimLogError = after;
		}
		Actor* target = LiveActor(s.targetID);
		Log("seat fire: %s %08X seat %u %s %08X aims at %s %08X%s, %s, wants %.1f/%.1f holds %.1f/%.1f, trunk yaw %.1f, arms "
			"%+.1f, barrel by its %s %.1f/%.1f, %.1f off before correction, %.1f after, correction %+.1f/%+.1f, %s",
			ride.name, s.vehicleID, s.seat, EditorID(shooter->baseForm, "actor"), s.actorID,
			EditorID(target ? target->baseForm : nullptr, "actor"), s.targetID, shot ? " firing" : "",
			r.sights ? "down its sights" : "at its hip aim", r.wanted.yaw, r.wanted.pitch, r.held.yaw, r.held.pitch, r.trunkYaw,
			r.armPitch, Name(r.source), r.barrel.yaw, r.barrel.pitch, before, after, r.correction.yaw, r.correction.pitch,
			r.onLine ? "on the line" : "off the line, holding fire");
	}

	static bool Shoot(const Ride& ride, Shooter& s, Actor* shooter, TESObjectWEAP* weap,
		const SeatOccupancy::OccupantInfo& info, const Vec& eye, const SeatAimPolicy::Reading& reading,
		const RideContinuation::Token& token)
	{
		Actor* target = LiveActor(s.targetID);
		Aim aim;
		if (!target || !AimAt(target, aim)) return true;
		NiVector3 from = ride.frame.ToWorld(eye);
		float range = Distance(from, aim.point);
		if (!(range > 1.0f)) return true;
		NiVector3 dir = {(aim.point.x - from.x) / range, (aim.point.y - from.y) / range, (aim.point.z - from.z) / range};
		Vec localEye = eye, localAim = ride.frame.ToLocal(aim.point);
		Vec dirLocal = Sub(localAim, localEye);
		if (InArc(info.seatY, info.seatYaw, dirLocal) != Arc::Inside) {
			Refuse(s, Refusal::OutOfArc);
			return true;
		}
		Vec others[kPassengerCapacity + 1];
		UInt32 count = 0;
		for (UInt32 i = 0; i < ride.occupied; i++)
			if (ride.seatOf[i] != s.seat) others[count++] = ride.seats[i];
		if (Crossed(localEye, localAim, others, count) >= 0) {
			Refuse(s, Refusal::CrewInLine);
			return true;
		}
		Window window;
		float through = 0;
		if (!WindowFor(ride, s, eye, aim.point, window, through)) return true;
		if (Blocked(window) != Refusal::None) {
			RefuseWindow(ride, s, window, through);
			if (++s.sightMisses >= kSightMisses) Drop(s, "its own ride stands in the way");
			return true;
		}
		//the round leaves on the line the seat sees through, at the point on it nearest the gun
		NiVector3 muzzle = Muzzle(ride, s, shooter, info, eye);
		float along = Along({from.x, from.y, from.z}, {dir.x, dir.y, dir.z}, {muzzle.x, muzzle.y, muzzle.z}, range);
		NiVector3 start = {from.x + dir.x * along, from.y + dir.y * along, from.z + dir.z * along};
		BGSProjectile* projectile = weap->projectile;
		bool travels = projectile && !(projectile->projFlags & BGSProjectile::kFlags_Hitscan);
		NiVector3 spawn = travels ? ClearOfHull(ride, start, dir) : start;
		if (travels && Distance(spawn, aim.point) < kTravellingClearance) {
			Refuse(s, Refusal::TooClose);
			return true;
		}
		Struck struck = SightLine(ride, shooter, start, aim.point, s.targetID, aim.rideID);
		if (!RideContinuation::Current(token)) return false;
		Refusal refusal = Sight(struck);
		if (refusal != Refusal::None) {
			Refuse(s, refusal);
			if (refusal == Refusal::NoSight && ++s.sightMisses >= kSightMisses) Drop(s, "no sight");
			return true;
		}
		if (window == Window::Smash) {
			bool current = true;
			bool gone = Smash(ride, s, target, token, current);
			if (!current) return false;
			if (!gone) {
				Refuse(s, Refusal::FixedGlass);
				return true;
			}
			target = LiveActor(s.targetID);
			if (!target) return true;
		}
		s.sightMisses = 0;
		Gun gun{weap->IsAutomatic(), weap->fireRate, weap->semiAutoFireDelay[0], weap->semiAutoFireDelay[1]};
		Open(gun, s.rhythm, Roll(s));
		WeaponFire::Options options;
		options.spare = true;
		UInt32 shooterID = shooter->refID, weaponID = weap->refID, targetID = s.targetID;
		const char* weaponName = EditorID(weap, "weapon");
		bool fired = WeaponFire::Fire(shooter, weap, &spawn, &dir, options);
		if (!RideContinuation::Current(token)) return false;
		if (!fired) {
			s.cooldown = kHoldRetry;
			return true;
		}
		s.shots++;
		s.lastRefusal = Refusal::None;
		LogAim(ride, s, shooter, reading, true);
		if (s.traceTarget != targetID) {
			s.traceTarget = targetID;
			s.traceTimer = 1.0f;
			ArmSequenceTrace::Log(shooter, "at its first shot");
		}
		s.cooldown = Fired(gun, s.rhythm, Roll(s));
		Log("seat fire: %08X seat %u %08X fires %s %08X at %08X, range %.0f, round %u%s%s, next in %.2f s", s.vehicleID, s.seat,
			shooterID, weaponName, weaponID, targetID, range, s.shots, travels ? ", travelling" : "",
			window == Window::Smash ? ", through its pane" : "", s.cooldown);
		return true;
	}

	//the held target's line from the eye, degrees from the seat's facing toward its own side and up
	static bool TargetLine(const Ride& ride, const Shooter& s, const SeatOccupancy::OccupantInfo& info, const Vec& eye,
		SeatAimPolicy::Angles& line)
	{
		Actor* target = s.targetID ? LiveActor(s.targetID) : nullptr;
		Aim aim;
		if (!target || !AimAt(target, aim)) return false;
		Vec dir = Sub(ride.frame.ToLocal(aim.point), eye);
		if (!(Length(dir) > 0)) return false;
		line = {Outboard(info.seatY, info.seatYaw, dir), Elevation(dir)};
		return std::isfinite(line.yaw) && std::isfinite(line.pitch);
	}

	static bool UpdateSeat(const Ride& ride, UInt32 seat, float dt, const RideContinuation::Token& token)
	{
		SeatOccupancy::OccupantInfo info;
		bool seated = SeatOccupancy::Inspect(ride.vehicleID, seat - 1, info) && info.body && info.visible && !info.dead
			&& !info.suspended && info.kind != SeatOccupancy::kPlayer;
		Actor* actor = seated ? LiveActor(info.actorID) : nullptr;
		Shooter* s = actor ? Claim(ride.vehicleID, seat, actor->refID) : nullptr;
		if (!s) return true;
		s->look -= dt;
		s->cooldown -= dt;
		s->refusalTimer -= dt;
		s->gunRetry -= dt;
		s->blindTimer -= dt;
		if (s->traceTimer > 0 && (s->traceTimer -= dt) <= 0) ArmSequenceTrace::Log(actor, "a second after its first shot");
		UInt8 arms = 0;
		bool refused = false;
		TESObjectWEAP* weap = s->gunRetry > 0 ? nullptr : EquippedGun(actor);
		SeatAimPolicy::Reading reading;
		if (!weap) {
			SeatOccupancy::Aim(ride.vehicleID, seat - 1, nullptr, reading);
			Drop(*s, "no usable gun");
			SeatOccupancy::Arms(ride.vehicleID, seat - 1, false, arms, refused);
			if (s->gunRetry <= 0) {
				s->targetID = 0;
				Refuse(*s, Refusal::NoGun);
				s->gunRetry = kNoGunRetry;
			}
			return true;
		}
		float reach = Reach(weap->maxRange, weap->projectile ? weap->projectile->range : 0);
		Vec eye = Eye(ride, actor, info);
		Validate(ride, *s, reach, info, eye);
		if (s->look <= 0 && !Look(ride, *s, actor, reach, info, eye, token)) return false;
		s->quiet = s->targetID ? 0 : s->quiet + dt;
		bool wanted = WantsArms(true, s->targetID != 0, s->quiet);
		if (!SeatOccupancy::Arms(ride.vehicleID, seat - 1, wanted, arms, refused)) return true;
		if (refused) {
			Drop(*s, "its gun would not come out");
			s->gunRetry = kNoGunRetry;
			return true;
		}
		SeatAimPolicy::Angles line;
		bool lined = TargetLine(ride, *s, info, eye, line);
		if (!SeatOccupancy::Aim(ride.vehicleID, seat - 1, lined ? &line : nullptr, reading)) return true;
		if (lined && (s->aimClock -= dt) <= 0) {
			s->aimClock = kAimLogEvery;
			LogAim(ride, *s, actor, reading, false);
		}
		//a gun still coming out gives its first round the least aiming time once it is up
		if (s->targetID && !MayFire((SeatFirePolicy::Arms)arms) && s->cooldown < kAimMin) s->cooldown = kAimMin;
		if (!s->targetID || !MayFire((SeatFirePolicy::Arms)arms) || s->cooldown > 0) return true;
		//a round leaves along the barrel, so only once the barrel lies on the line, the chest when the barrel was not read
		if (!lined || !reading.onLine) return true;
		return Shoot(ride, *s, actor, weap, info, eye, reading, token);
	}

	void UpdateForSession(TESObjectREFR* vehicle, Actor* driver, float dt)
	{
		if (!s_enabled || !vehicle || !std::isfinite(dt) || dt <= 0) return;
		const UInt32 vehicleID = vehicle->refID, driverID = driver ? driver->refID : 0;
		auto token = RideContinuation::Capture();
		for (UInt32 seat = 1; seat <= kPassengerCapacity; seat++) {
			SeatOccupancy::OccupantInfo info;
			if (!SeatOccupancy::Inspect(vehicleID, seat - 1, info) || !info.body || !info.visible || info.dead
				|| info.suspended || info.kind == SeatOccupancy::kPlayer) continue;
			//every engine call a seat makes can end the ride or free an actor, each seat reads the ride afresh
			TESForm* form = LookupForm(vehicleID);
			TESForm* driverForm = driverID ? LookupForm(driverID) : nullptr;
			Ride ride;
			if (form != (TESForm*)vehicle || !ReadRide(ride, vehicle, driverForm == (TESForm*)driver ? driver : nullptr))
				return;
			if (!UpdateSeat(ride, seat, dt, token) || !RideContinuation::Current(token)) return;
		}
	}
}
