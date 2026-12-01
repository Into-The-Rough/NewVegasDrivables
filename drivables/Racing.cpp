#include "RaceActorCollision.h"
#include "RaceParkedVehicles.h"
#include "RaceGrid.h"
#include "RaceGridRevs.h"
#include "RaceConditions.h"
#include "RoadWetness.h"
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "internal/xinput.h"
#include "nvse/PluginAPI.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "dynamics/CarTransitionProfile.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "dynamics/RaceCycle.h"
#include "dynamics/RaceMount.h"
#include "dynamics/RaceFence.h"
#include "dynamics/CarRaceNavigation.h"
#include "drivables/RecoveryPolicy.h"
#include "drivables/RaceTravel.h"
#include "drivables/RacePodium.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/HorseMount.h"
#include "drivables/HorseGaitPolicy.h"
#include "drivables/HorseExperiencePolicy.h"
#include "drivables/FlightQuery.h"
#include "drivables/OneBody.h"
#include "drivables/RideApi.h"
#include "drivables/RideBraking.h"
#include "drivables/Racing.h"
#include "drivables/RepconnArenaRace.h"
#include "drivables/RaceRewards.h"
#include "drivables/VehicleAwards.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/SpawnRetirement.h"
#include "drivables/SpawnSafety.h"
#include "drivables/StuntXP.h"
#include "drivables/RaceAudio.h"
#include "drivables/RaceActorPreload.h"
#include "drivables/RaceCrowd.h"
#include "drivables/VehiclePersistence.h"
#include "drivables/RaceDynamite.h"
#include "dynamics/RaceFinish.h"
#include "dynamics/RaceStrike.h"
#include "drivables/CycleAnim.h"
#include "drivables/RaceCorridor.h"
#include "drivables/RaceWeapons.h"
#include "drivables/Log.h"
#include "dynamics/PluginWord.h"
#include "drivables/EngineUI.h"
#include "drivables/VehicleRecovery.h"
#include "drivables/ConfigMenu.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/DriveCamera.h"
#include "drivables/RacePresentation.h"
#include "drivables/RaceAnnouncer.h"
#include "drivables/FormName.h"
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <ctime>
#include <mutex>

namespace Drivables::Racing {
	using namespace RaceCore;
	constexpr unsigned kOwnedRaceRefs = 16, kEntrants = kRacers;
	static unsigned s_entrants = kEntrants, s_opponents = kEntrants - 1, s_settingLaps = 2;
	static bool s_settingsLoaded = false, s_loadRoad = true, s_raceRoad = true, s_catchup = true;
	static bool s_slipstream = true, s_checkpointBeep = true;
	//the ai plans corners on the steering envelope's lateral figure, which a driver beats.
	//the rival is the first entrant, given the best temperament and its own figure
	static unsigned s_aiCornerPercent = 115, s_rivalCornerPercent = 125;
	static unsigned s_obstacleLevel = 2, s_raiderLevel = 2;
	constexpr unsigned kCourseRefs = 96, kMaxCourseLevel = 3;
	constexpr UInt32 kRefrEnable = 0x573F40;
	struct PlayerCar {
		unsigned char transition;
		const char* name;
	};
	static constexpr PlayerCar kPlayerCars[] = {
		{CarTransitionProfile::kHotrod, "Hotrod"},
		{CarTransitionProfile::kHighwayman, "Highwayman"},
		{CarTransitionProfile::kPatrolCar, "Patrol Car"},
		{CarTransitionProfile::kCorvega, "Corvega"},
		{CarTransitionProfile::kType736, "Type 736 Buggy"},
		{CarTransitionProfile::kDeathCar, "Death Car"},
		{CarTransitionProfile::kOldRustyCar, "Old Rusty"},
	};
	constexpr unsigned kPlayerCarCount = sizeof(kPlayerCars) / sizeof(kPlayerCars[0]), kDefaultPlayerCar = 0;
	static unsigned s_playerCar = kDefaultPlayerCar;
	constexpr UInt32 kSetRefPersists = 0x565480;
	constexpr UInt32 kGetRefWorldspace = 0x575D70;
	static_assert(kEntrants - 1 <= kMaxAiSessions);
	static_assert(kOwnedRaceRefs >= 2 * kEntrants - 1);
	enum Phase {
		Idle,
		Preparing,
		Countdown,
		Running,
		Results
	};
	struct Racer {
		UInt32 vehicle = 0, driver = 0, base = 0, driverBase = 0;
		Car car;
		Progress progress;
		Driver brain;
		Point previous, staging;
		float pending = 0, retry = 0, hp = -1, fuel = -1, offTrack = 0, roadSpeed = 48, roadCheck = 0;
		float fuelStopped = 0;
		DrivingDynamics::Parameters motionParams;
		DrivingDynamics::State motion;
		bool motionReady = false;
		bool positioned = false, mounted = false, remote = false, returning = false, recover = false, owned = false, roadWaiting = false;
		bool boarded = false, estimated = false;
		RaceFinish::PaceHistory pace;
		RaceFinish::Pass pass;
		float speechAfter = 0;
		RaceStrike::State strike;
		RaceCycle::Energy energy;
		RaceMount::Energy mountEnergy;
		RaceFence::State fencePenalty;
		float mountLogAfter = 0;
		bool jumpStruck = false;
		float jumpSpeedPrev = 0;
		bool knockedOff = false;
		float remountWait = 0, remountUntil = 0;
		Command command;
		float controlTime = -1;
		float brakeTime = 0, pedalTime = 0;
		float brakeLogAfter = 0;
		float routeLogAfter = 0;
		bool escapePermitted = false;
		EscapeLease escapeLease;
		CarRaceNavigation::State navigation;
		unsigned escapeCasts = 0;
		float escapeQueryMicros = 0;
		float navigationDriveForce = 0;
		float navigationTraceAfter = 0;
		float hullHalfLength = 0, hullHalfWidth = 0, hullCheckAfter = 0;
		bool rival = false;
		double headway = -1e30;
		float stalled = 0;
		char carName[64] = {};
		unsigned boundaryLogged = 0;
		char name[48] = {};
		const char* dnfReason = "";
	};
	struct Owned { UInt32 id = 0, base = 0; };
	struct CourseRef {
		Owned ref;
		unsigned category = 0, tier = 1;
	};
	static CourseRef s_course[kCourseRefs];
	static unsigned s_courseCount = 0;
	static float s_coursePoll = 0;
	static Track s_track;
	static Racer s_racers[kEntrants];
	static unsigned s_navigationOwner = 0, s_navigationAfter = 0, s_navigationCasts = 0;
	static float s_navigationMicros = 0, s_navigationCredit = 0;
	constexpr unsigned kNavigationCastBudget = 192;
	//one planner runs every few frames, so the cost is bursty. bound the average per
	//frame and let a single plan draw on the frames that spent nothing, otherwise a
	//per-frame cap truncates the sweep and the car paces off an unfinished path
	constexpr float kNavigationMicroBudget = 1200, kNavigationMicroCeiling = 4800;
	//a back-out is 1.2s stuck, up to 480 units at 1.5m/s and the run back past the blocker,
	//about 8.5s, so this outlasts one full retry with margin
	constexpr float kStallRemoteSeconds = 12;
	constexpr float kHeadwayStep = 256;
	//no racer leaves or rejoins the road closer to the player than this
	constexpr float kRemoteNear = 2300;
	static Car s_foreignTraffic[kForeignVehicles];
	static unsigned s_foreignCount = 0;
	static bool s_foreignOverflow = false;
	static float s_trafficPoll = 0;
	static bool s_kickDown = false, s_kickRequested = false;
	static int s_kickSide = 0;
	static float s_kickPoll = 0;
	struct KickEffect {
		unsigned source = 0, target = 0;
		UInt32 sourceVehicle = 0, targetVehicle = 0, sourceActor = 0, targetActor = 0;
		bool knock = false;
	};
	static KickEffect s_kickEffects[kEntrants];
	static unsigned s_kickEffectCount = 0, s_kickGeneration = 0;
	static Owned s_gate, s_flash;
	static Owned s_graphics[kMaxGates][2];
	static unsigned s_graphicCount = 0;
	static bool s_resetGraphics = true;
	static Owned s_loadCleanup[kOwnedRaceRefs], s_beforeLoans[kOwnedRaceRefs];
	static unsigned s_beforeLoanCount = 0;
	static bool s_loanLoadPending = false;
	static unsigned s_cleanupCount = 0;
	static UInt32 s_world = 0, s_forms[4] = {}, s_vehicles[16] = {}, s_drivers[16] = {}, s_playerVehicle = 0;
	static char s_driverNames[16][48] = {};
	static unsigned s_vehicleCount = 0, s_driverCount = 0, s_laps = 2, s_defaultLaps = 2, s_requestedLaps = 0;
	static std::uint32_t s_rng = 1;
	static Phase s_phase = Idle;
	static bool s_loaded = false, s_attempted = false, s_mutating = false;
	//kind is the vehicle kind the row is written for, InvalidVehicle takes any. entering
	//a world picks its first row, a start request for another kind moves to that kind's row.
	//routeDefaults takes the field and lap count from the route file rather than the ini
	//home is the FalloutNV.esm map marker a race world returns to when no origin was kept
	struct Course {
		const char* plugin;
		const char* route;
		const char* name;
		unsigned world;
		VehicleKind kind;
		bool routeDefaults;
		unsigned home;
	};
	static constexpr Course kCourses[] = {
		{"New Vegas Drivables.esm", "Data\\config\\drivables\\races\\nuka_cola_speedway.txt", "Nuka-Cola Speedway", 0x090801, InvalidVehicle, false, 0x152967},
		{"New Vegas Drivables.esm", "Data\\config\\drivables\\races\\mojave_oval.txt", "Mojave Oval", 0x050801, InvalidVehicle, false, 0x0CDF06},
		{"New Vegas Drivables.esm", "Data\\config\\drivables\\races\\mojave_cycle.txt", "Mojave Cycle Circuit", 0x010801, Bicycles, true, 0x0CDF05},
		{"New Vegas Drivables.esm", "Data\\config\\drivables\\races\\ivanpah_buggy.txt", "Ivanpah Buggy Race", 0x0D0800, InvalidVehicle, true, 0x153402},
		{"New Vegas Drivables.esm", "Data\\config\\drivables\\races\\mojave_steeplechase.txt", "Mojave Steeplechase", 0x010801, Horses, true, 0x0CDF05},
		{"New Vegas Drivables.esm", "Data\\config\\drivables\\races\\repconn_arena.txt", "The Repconn Arena", RepconnArenaRace::kWorld, Cars, true, 0x152967}};
	constexpr unsigned kCourseCount = sizeof kCourses / sizeof *kCourses, kIvanpahBuggyCourse = 3;
	static unsigned s_courseIndex = kCourseCount;
	static UInt32 s_observedWorld = ~0u;
	static volatile LONG s_request = 0;
	static std::mutex s_requestMutex;
	static StartRequest s_queuedStart, s_start;
	static unsigned s_raceObstacles = 2, s_raceRaiders = 2;
	static bool s_raceJumps = false;
	static bool s_hudVisible = false;
	static float s_time = 0, s_phaseTime = 0, s_hudTime = 0, s_flashTime = 0;
	static unsigned s_gateIndex = ~0u;
	static char s_notice[128] = {};
	static float s_playerDoneTime = -1;
	static RaceFinish::PromptInput s_finishInput;
	static RaceFinish::Action s_finishRequest = RaceFinish::None;
	static bool s_resultsOpen = false, s_resultsOffered = false;
	static RaceFinish::Board s_results;
	static float s_speechPoll = 0, s_speechAfter = 0;
	static UInt32 s_speechVehicle = 0;
	static unsigned s_speechTopic = 0;
	enum SpeechTopic {
		kSpeechHit,
		kSpeechAssault,
		kSpeechPassed
	};
	static float s_hoverPoll = 0;
	struct HoverFade {
		UInt32 focus = 0, shown = 0;
		float dwell = 0, alpha = 0;
	};
	struct HoverLabel {
		UInt32 vehicle = 0, target = 0, printed = 0;
		HoverFade fade;
		bool blocked = false;
	};
	static HoverLabel s_hoverLabels[kEntrants - 1];
	static constexpr const char* kHoverTiles[] = {
		"drvRaceHover1", "drvRaceHover2", "drvRaceHover3", "drvRaceHover4",
		"drvRaceHover5", "drvRaceHover6", "drvRaceHover7"};
	static_assert(sizeof kHoverTiles / sizeof *kHoverTiles == kEntrants - 1);
	static float s_hoverReportWait = 0;
	static unsigned s_hoverReports = 0;
	static UInt32 s_hoverFilter = 0;
	using ProjectScreen = bool(__cdecl*)(const NiVector3*, NiVector3&, int);
	static ProjectScreen s_projectScreen = nullptr;
	static bool s_projectionAttempted = false;
	static const auto TileChild = (Tile * (__thiscall*)(Tile*, const char*))0xA03DA0;
	struct DraftSlot {
		UInt32 vehicle = 0, leader = 0;
		float wanted = 0;
	};
	static DraftSlot s_drafts[kEntrants];
	static float s_draftPoll = 0;

	static TESObjectREFR* Ref(UInt32 id)
	{
		TESForm* f = id ? LookupForm(id) : nullptr;
		TESObjectREFR* ref = f && f->GetIsReference() ? (TESObjectREFR*)f : nullptr;
		return ref && !ref->IsDeleted() ? ref : nullptr;
	}
	static UInt32 Resolve(const char* mod, unsigned low)
	{
		DataHandler* data = DataHandler::GetSingleton();
		UInt8 index = 0xff;
		//the sdk lookup depends on JIP string hashing, which this plugin does not link.
		if (data)
			for (UInt32 i = 0; i < data->modList.loadedModCount; ++i) {
				ModInfo* file = data->modList.loadedMods[i];
				if (file && !_stricmp(file->name, mod)) {
					index = file->modIndex;
					break;
				}
			}
		return index == 0xff || low > 0xffffff ? 0 : (UInt32(index) << 24) | low;
	}
	static UInt32 LoanCarBase()
	{
		const auto& choice = kPlayerCars[s_playerCar];
		UInt32 base = Resolve("New Vegas Drivables.esm", CarTransitionProfile::kProfiles[choice.transition].baseLow);
		const Config* c = base ? ProfileForForm(base) : nullptr;
		return VehicleForBase(base) == Cars ? base : 0;
	}
	static bool LoadTrack()
	{
		s_attempted = true;
		if (s_courseIndex >= kCourseCount) return s_loaded = false;
		const auto& course = kCourses[s_courseIndex];
		FILE* file = nullptr;
		fopen_s(&file, course.route, "r");
		if (!file) {
			Log("race: cannot open %s", course.route);
			return s_loaded = false;
		}
		char line[512], mod[128];
		unsigned id = 0, version = 0, expected = 0, lineNumber = 1;
		bool valid = fgets(line, sizeof line, file) && sscanf_s(line, "IVR_RACE %u", &version) == 1 && version == 2;
		if (!valid) Log("race: invalid route header (expected IVR_RACE 2)");
		s_track = Track();
		s_vehicleCount = s_driverCount = s_graphicCount = s_courseCount = 0;
		s_playerVehicle = 0;
		s_world = 0;
		s_defaultLaps = 2;
		for (auto& form : s_forms) form = 0;
		while (valid && fgets(line, sizeof line, file)) {
			++lineNumber;
			if (line[0] == '#' || line[0] == '\n') continue;
			const char* after = nullptr;
			if (!strncmp(line, "world ", 6) && (after = PluginWord::Read(line + 6, mod, sizeof mod)) && sscanf_s(after, "%x", &id) == 1) {
				valid = !s_world && !_stricmp(mod, course.plugin) && id == course.world;
				if (valid) s_world = Resolve(mod, id);
			} else if (sscanf_s(line, "forms %lx %lx %lx %lx", &s_forms[0], &s_forms[1], &s_forms[2], &s_forms[3]) == 4) {
			} else if (sscanf_s(line, "track %u %f %f", &expected, &s_track.length, &s_track.halfWidth) == 3) {
			} else if (sscanf_s(line, "laps %u", &s_defaultLaps) == 1) {
			} else if (!strncmp(line, "player_vehicle ", 15)) {
				valid = !s_playerVehicle && (after = PluginWord::Read(line + 15, mod, sizeof mod)) && sscanf_s(after, "%x", &id) == 1;
				if (valid) {
					UInt32 f = Resolve(mod, id);
					Config* c = ProfileForForm(f);
					valid = f && VehicleForBase(f) != InvalidVehicle;
					if (valid) s_playerVehicle = f;
				}
			} else if (!strncmp(line, "vehicle ", 8) && (after = PluginWord::Read(line + 8, mod, sizeof mod)) && sscanf_s(after, "%x", &id) == 1) {
				if (s_vehicleCount < 16) {
					UInt32 f = Resolve(mod, id);
					Config* c = ProfileForForm(f);
					if (VehicleForBase(f) != InvalidVehicle)
						s_vehicles[s_vehicleCount++] = f;
				}
			} else if (!strncmp(line, "driver ", 7) && (after = PluginWord::Read(line + 7, mod, sizeof mod)) && sscanf_s(after, "%x", &id) == 1) {
				TESForm* f = LookupForm(Resolve(mod, id));
				if (f && f->typeID == kFormType_TESNPC && s_driverCount < 16) {
					const char* name = ((TESNPC*)f)->fullName.name.m_data;
					strncpy_s(s_driverNames[s_driverCount], name && *name ? name : "Racer", _TRUNCATE);
					s_drivers[s_driverCount++] = f->refID;
				}
			} else if (!strncmp(line, "graphics ", 9)) {
				unsigned amber = 0, green = 0;
				valid = sscanf_s(line + 9, "%x %x", &amber, &green) == 2 && s_graphicCount < kMaxGates;
				if (valid) {
					s_graphics[s_graphicCount][0] = {amber ? Resolve(course.plugin, amber) : 0, 0};
					s_graphics[s_graphicCount++][1] = {green ? Resolve(course.plugin, green) : 0, 0};
				}
			} else if (!strncmp(line, "point ", 6)) {
				Point p;
				valid = sscanf_s(line + 6, "%f %f %f", &p.x, &p.y, &p.z) == 3 && Finite(p) && s_track.count < kMaxPoints;
				if (valid) s_track.points[s_track.count++] = p;
			} else if (!strncmp(line, "bank ", 5)) {
				float slope;
				valid = sscanf_s(line + 5, "%f", &slope) == 1 && std::isfinite(slope)
					&& std::fabs(slope) <= 1 && s_track.bankCount < kMaxPoints;
				if (valid) s_track.bank[s_track.bankCount++] = slope;
			} else if (!strncmp(line, "stand ", 6)) {
				Stand st;
				valid = sscanf_s(line + 6, "%f %f %f %f %f", &st.x0, &st.x1, &st.y, &st.z, &st.facing) == 5
					&& std::isfinite(st.x0) && std::isfinite(st.x1) && std::isfinite(st.y) && std::isfinite(st.z) && s_track.standCount < kMaxStands;
				if (valid) s_track.stands[s_track.standCount++] = st;
			} else if (!strncmp(line, "post ", 5)) {
				Post post;
				valid = sscanf_s(line + 5, "%f %f %f %f", &post.x, &post.y, &post.edgeX, &post.edgeY) == 4
					&& std::isfinite(post.x) && std::isfinite(post.y) && std::isfinite(post.edgeX) && std::isfinite(post.edgeY) && s_track.postCount < kMaxPosts;
				if (valid) s_track.posts[s_track.postCount++] = post;
			} else if (!strncmp(line, "hazard ", 7)) {
				Hazard h;
				valid = sscanf_s(line + 7, "%f %f %f %f %u", &h.distance, &h.lateral, &h.halfWidth, &h.halfLength, &h.tier) >= 4
					&& h.tier >= 1 && h.tier <= kMaxCourseLevel && s_track.hazardCount < kMaxHazards && ValidHazard(s_track, h);
				h.enabled = h.tier <= 2;
				if (valid) s_track.hazards[s_track.hazardCount++] = h;
			} else if (!strncmp(line, "jump ", 5)) {
				Jump j;
				valid = sscanf_s(line + 5, "%f %f %f %f", &j.distance, &j.lateral, &j.halfWidth, &j.height) == 4
					&& s_track.jumpCount < kMaxJumps && ValidJump(s_track, j);
				if (valid) s_track.jumps[s_track.jumpCount++] = j;
			}
			//category 0 obstacles and 1 raiders follow the course levels, 2 is a steeplechase rail
			else if (!strncmp(line, "course_ref ", 11)) {
				unsigned ref = 0, base = 0;
				CourseRef entry;
				valid = sscanf_s(line + 11, "%x %x %u %u", &ref, &base, &entry.category, &entry.tier) == 4
					&& entry.category <= 2 && entry.tier >= 1 && entry.tier <= kMaxCourseLevel && s_courseCount < kCourseRefs;
				if (valid) {
					entry.ref = {Resolve(course.plugin, ref), Resolve(course.plugin, base)};
					s_course[s_courseCount++] = entry;
				}
			} else if (!strncmp(line, "gate ", 5)) {
				Gate g;
				valid = sscanf_s(line + 5, "%f %f %f %f %f %f %f", &g.distance, &g.p.x, &g.p.y, &g.p.z,
							&g.forward.x, &g.forward.y, &g.halfWidth)
						== 7
					&& Finite(g.p) && Finite(g.forward)
					&& std::isfinite(g.distance) && std::isfinite(g.halfWidth) && g.halfWidth > 100
					&& std::fabs(Dot(g.forward, g.forward) - 1) < .01f && s_track.gateCount < kMaxGates;
				if (valid) s_track.gates[s_track.gateCount++] = g;
			} else valid = false;
			if (!valid) Log("race: invalid route line %u: %.200s", lineNumber, line);
		}
		fclose(file);
		bool dimensions = s_track.count == expected && expected >= 4 && s_track.gateCount >= 4
			&& (!s_track.bankCount || s_track.bankCount == s_track.count)
			&& s_graphicCount == s_track.gateCount
			&& std::isfinite(s_track.length) && s_track.length > 10000 && s_track.length < 1000000
			//vanilla road pieces are 316 wide to the verge, a corridor wider than the road is not a road
			&& std::isfinite(s_track.halfWidth) && s_track.halfWidth >= 300 && s_track.halfWidth < 4000
			&& s_vehicleCount && s_driverCount >= 1 && s_world && s_defaultLaps >= 1 && s_defaultLaps <= 10;
		if (valid && !dimensions) Log("race: invalid route dimensions, counts, world or race defaults");
		valid = valid && dimensions;
		TESForm* world = LookupForm(s_world);
		if (valid && (!world || world->typeID != kFormType_TESWorldSpace)) Log("race: world %08X unavailable or wrong type", s_world);
		valid = valid && world && world->typeID == kFormType_TESWorldSpace;
		for (unsigned i = 0; i < 4; ++i) {
			if (i == 2 && !s_forms[i] && !s_graphics[0][0].id && !s_graphics[0][1].id) continue;
			s_forms[i] = Resolve(course.plugin, s_forms[i]);
			TESForm* f = LookupForm(s_forms[i]);
			if (valid && (!f || f->typeID != (i == 3 ? kFormType_TESObjectACTI : kFormType_TESObjectSTAT)))
				Log("race: graphics base %u (%08X) unavailable or wrong type", i, s_forms[i]);
			valid = valid && f && f->typeID == (i == 3 ? kFormType_TESObjectACTI : kFormType_TESObjectSTAT);
		}
		for (unsigned i = 0; i < s_graphicCount; ++i)
			for (unsigned j = 0; j < 2; ++j) {
				//a scenery finish has no race-owned graphic or crossing flash.
				if (!i && !s_forms[2] && !s_graphics[0][0].id && !s_graphics[0][1].id) continue;
				Owned& graphic = s_graphics[i][j];
				graphic.base = s_forms[j ? 1 : i ? 0
												 : 2];
				TESObjectREFR* ref = Ref(graphic.id);
				if (valid && (!ref || !ref->baseForm || ref->baseForm->refID != graphic.base))
					Log("race: checkpoint %08X base %08X expected %08X", graphic.id, ref && ref->baseForm ? ref->baseForm->refID : 0, graphic.base);
				valid = valid && ref && ref->baseForm && ref->baseForm->refID == graphic.base;
				if (valid) {
					TESWorldSpace* parent = ThisCall<TESWorldSpace*>(kGetRefWorldspace, ref);
					if (!parent || parent->refID != s_world) Log("race: checkpoint %08X world %08X expected %08X", graphic.id, parent ? parent->refID : 0, s_world);
					valid = parent && parent->refID == s_world;
				}
				for (unsigned previous = 0; previous < i * 2 + j; ++previous)
					if (s_graphics[previous / 2][previous % 2].id == graphic.id) {
						if (valid) Log("race: duplicate checkpoint %08X", graphic.id);
						valid = false;
					}
			}
		for (unsigned i = 0; i < s_courseCount; ++i) {
			const auto& entry = s_course[i];
			//live references are checked at race start, after entering the race world.
			TESForm* base = LookupForm(entry.ref.base);
			bool identity = entry.ref.id && entry.ref.base && base
				&& (base->typeID == kFormType_TESObjectSTAT || (entry.category == 1 && base->typeID == kFormType_TESNPC));
			if (valid && !identity) Log("race: course entry %u ref %08X base %08X unavailable or wrong type", i, entry.ref.id, entry.ref.base);
			valid = valid && identity;
			for (unsigned j = 0; j < i; ++j)
				if (s_course[j].ref.id == entry.ref.id) {
					if (valid) Log("race: duplicate course reference %08X", entry.ref.id);
					valid = false;
				}
		}
		if (valid) {
			float step = s_track.length / s_track.count;
			for (unsigned i = 0; i < s_track.count; ++i) {
				float d = Distance(s_track.points[i], s_track.points[(i + 1) % s_track.count]);
				if (d < step * .8f || d > step * 1.2f) {
					if (valid) Log("race: route point %u spacing %.2f expected %.2f", i, d, step);
					valid = false;
				}
			}
			for (unsigned i = 0; i < s_track.gateCount; ++i)
				if ((i && s_track.gates[i].distance <= s_track.gates[i - 1].distance + 300)
					|| s_track.gates[i].distance >= s_track.length || (!i && s_track.gates[i].distance != 0)) {
					if (valid) Log("race: checkpoint %u invalid distance %.2f", i, s_track.gates[i].distance);
					valid = false;
				}
		}
		if (valid) BuildLine(s_track);
		Log("race: %s config %s, %u points %u gates, %.1f km, %u vehicle / %u driver bases, %u fixed hazards, %u jumps, %u course references",
			course.name, valid ? "loaded" : "INVALID", s_track.count, s_track.gateCount, s_track.length / 70000, s_vehicleCount, s_driverCount, s_track.hazardCount, s_track.jumpCount, s_courseCount);
		return s_loaded = valid;
	}
	static bool InWorld()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc ? ThisCall<TESWorldSpace*>(kGetRefWorldspace, pc) : nullptr;
		return world && world->refID == s_world;
	}
	static void HideGraphic(Owned& graphic)
	{
		Owned old = graphic;
		graphic = {};
		TESObjectREFR* ref = Ref(old.id);
		if (ref && ref->baseForm && ref->baseForm->refID == old.base && !ref->GetDisabled())
			ThisCall<void>(kAddr_RefrDisable, ref);
	}
	static bool RouteDefaults() { return s_courseIndex < kCourseCount && kCourses[s_courseIndex].routeDefaults; }
	bool SelectCourseForKind(VehicleKind kind)
	{
		if (Active() || kind == InvalidVehicle || s_courseIndex >= kCourseCount || kCourses[s_courseIndex].kind == kind) return false;
		const Course& current = kCourses[s_courseIndex];
		for (unsigned i = 0; i < kCourseCount; ++i) {
			const Course& row = kCourses[i];
			if (i == s_courseIndex || row.kind != kind || row.world != current.world || _stricmp(row.plugin, current.plugin)) continue;
			for (unsigned g = 0; g < s_graphicCount; ++g)
				for (unsigned j = 0; j < 2; ++j) {
					Owned graphic = s_graphics[g][j];
					HideGraphic(graphic);
				}
			unsigned previous = s_courseIndex;
			s_courseIndex = i;
			s_resetGraphics = true;
			s_coursePoll = 0;
			s_hudTime = 0;
			if (LoadTrack()) {
				Log("race: course %s selected for kind %u", row.name, (unsigned)kind);
				return true;
			}
			Log("race: course %s unavailable for kind %u, keeping %s", row.name, (unsigned)kind, current.name);
			s_courseIndex = previous;
			LoadTrack();
			return false;
		}
		return false;
	}
	static void Retire(Owned& owned)
	{
		Owned old = owned;
		owned = {};
		TESObjectREFR* ref = Ref(old.id);
		if (!ref || !ref->baseForm || ref->baseForm->refID != old.base) return;
		Log("race: retire %08X ptr %p base %08X flags %08X cell %08X at %.0f/%.0f/%.0f",
			old.id, ref, old.base, ref->flags, ref->parentCell ? ref->parentCell->refID : 0,
			ref->position.x, ref->position.y, ref->position.z);
		//unlink from the loader's persistent-ref lists while the reference is still intact.
		//the engine primitive owns the cell removal and the worldspace's critical section.
		UInt32 world = SpawnedActorWorld();
		ThisCall<void>(kSetRefPersists, ref, false);
		if (world != SpawnedActorWorld()) return;
		ref = Ref(old.id);
		if (ref && ref->baseForm && ref->baseForm->refID == old.base) SafeDeleteSpawnedRef(ref);
	}
	static UInt32 s_retiringLoans[kEntrants];
	static unsigned s_retiringCount = 0, s_loanEpoch = 0;
	bool IsLoanVehicle(unsigned id)
	{
		if (!id) return false;
		for (unsigned i = 0; i < s_retiringCount; ++i)
			if (id == s_retiringLoans[i]) return true;
		for (const auto& racer : s_racers)
			if (racer.owned && racer.vehicle == id) return true;
		for (unsigned i = 0; i < s_cleanupCount; ++i)
			if (s_loadCleanup[i].id == id) return true;
		TESObjectREFR* ref = Ref(id);
		unsigned low = ref && ref->baseForm ? BuiltinVehicleLow(ref->baseForm->refID) : 0;
		return low >= RepconnArenaRace::kFirstKart && low < RepconnArenaRace::kFirstKart + RepconnArenaRace::kColours;
	}
	static void RetireCar(Racer& r)
	{
		UInt32 vehicle = r.vehicle, driver = r.driver, vehicleBase = r.base, driverBase = r.driverBase;
		unsigned priorCount = s_retiringCount, loanGeneration = s_loanEpoch;
		if (vehicle && s_retiringCount < kEntrants) s_retiringLoans[s_retiringCount++] = vehicle;
		r.vehicle = r.driver = 0;
		r.car.present = false;
		r.mounted = false;
		r.positioned = false;
		r.returning = false;
		StopRideByVehicle(vehicle, false);
		if (loanGeneration != s_loanEpoch) return;
		Owned actor{driver, driverBase};
		Retire(actor);
		if (loanGeneration != s_loanEpoch) return;
		OneBody::ForgetHull(vehicle);
		if (loanGeneration != s_loanEpoch) return;
		Owned hull{vehicle, vehicleBase};
		Retire(hull);
		if (loanGeneration == s_loanEpoch) s_retiringCount = priorCount;
	}
	static void CleanupLoans()
	{
		static bool cleaning = false;
		if (!s_cleanupCount || cleaning) return;
		struct Guard {
			bool& value;
			Guard(bool& v) : value(v) { value = true; }
			~Guard() { value = false; }
		} guard(cleaning);
		unsigned epoch = s_loanEpoch;
		for (unsigned i = 0; i < s_cleanupCount;) {
			Owned ref = s_loadCleanup[i];
			if (ref.id == GetPlayerVehicle()) {
				++i;
				continue;
			}
			OneBody::ForgetHull(ref.id);
			if (epoch != s_loanEpoch) return;
			Retire(ref);
			if (epoch != s_loanEpoch) return;
			for (unsigned next = i + 1; next < s_cleanupCount; ++next) s_loadCleanup[next - 1] = s_loadCleanup[next];
			--s_cleanupCount;
		}
	}
	static void GoRemote(Racer& r, const char* reason)
	{
		if (r.car.cycle && !r.car.mount && !r.remote) r.motionReady = CaptureCycleMotion(r.vehicle, r.motionParams, r.motion);
		float hp = VehicleHealth(r.vehicle), fuel = VehicleFuel(r.vehicle);
		if (hp > 0) r.hp = hp;
		if (fuel >= 0) r.fuel = fuel;
		StopRideByVehicle(r.vehicle, false);
		Owned refs[2] = {{r.vehicle, r.base}, {r.driver, r.driverBase}};
		for (const Owned& owned : refs) {
			TESObjectREFR* ref = Ref(owned.id);
			if (ref && ref->baseForm && ref->baseForm->refID == owned.base && !ref->GetDisabled())
				ThisCall<void>(kAddr_RefrDisable, ref);
		}
		r.remote = true;
		r.returning = false;
		r.car.present = false;
		r.mounted = r.positioned = false;
		r.retry = 0;
		r.offTrack = 0;
		r.stalled = 0;
		r.recover = false;
		r.brain.stuck = r.brain.reversing = r.brain.lastSteer = 0;
		//resume from the last accounted route position if the reference unloaded between updates.
		Sample sample = RacingAt(s_track, r.progress.distance);
		r.previous = r.car.p = sample.p + Point{0, 0, 12};
		r.car.distance = r.progress.distance;
		r.car.lateral = sample.lateral;
		r.car.slip = 0;
		r.car.heading = std::atan2(sample.forward.x, sample.forward.y);
		Log("race: %s continuing remotely: %s at %.2f, distance %.0f, speed %.1f, hp %.1f; retained %08X/%08X",
			r.name, reason, s_time, Distance(r.car.p, s_racers[0].car.p), r.car.speed, r.hp, r.vehicle, r.driver);
	}
	static bool RoadReady(const Car& car, bool returning)
	{
		if (!Finite(car.p) || !std::isfinite(car.speed)) return false;
		TESForm* form = LookupForm(s_world);
		if (!form || form->typeID != kFormType_TESWorldSpace) return false;
		TESWorldSpace* world = (TESWorldSpace*)form;
		//a visible car can outlive the road's collision. leave space for its next physics steps.
		//spacing stays below one cell; the nine samples cover every cell in this square.
		float margin = 1536 + Clamp(std::fabs(car.speed), 0, 48) * kUnits * .5f + (returning ? 768 : 0);
		for (int x = -1; x <= 1; ++x)
			for (int y = -1; y <= 1; ++y) {
				TESObjectCELL* cell = world->GetCellAtPos(_mm_set_ps(0, car.p.z, car.p.y + y * margin, car.p.x + x * margin));
				if (!cell || !cell->IsAttached()) return false;
			}
		return true;
	}
	static float RoadSpeed(const Car& car)
	{
		if (!Finite(car.p) || !std::isfinite(car.speed) || !std::isfinite(car.distance)) return 0;
		TESForm* form = LookupForm(s_world);
		if (!form || form->typeID != kFormType_TESWorldSpace) return 0;
		TESWorldSpace* world = (TESWorldSpace*)form;
		constexpr float braking = 5, step = 512;
		constexpr unsigned samples = 40;
		float speed = Clamp(std::fabs(car.speed), 0, 48);
		float cruise = Clamp(DraftTopSpeed(car) * (car.cycle && !car.mount ? RaceCycle::kSprintCadence : 1), 0, 48);
		float clearance = car.halfLength + 256 + speed * kUnits * .3f;
		//keep seeing the boundary after stopping, so a shorter low-speed probe cannot release the brake.
		float horizon = clearance + cruise * cruise * kUnits / (2 * braking);
		float checked = 0;
		for (unsigned i = 0; i < samples; ++i) {
			float ahead = (std::min)(i * step, horizon);
			Sample sample = At(s_track, car.distance + ahead);
			Point side = {sample.forward.y, -sample.forward.x, 0};
			for (int lane = -1; lane <= 1; ++lane) {
				Point p = sample.p + side * (car.lateral + lane * (car.halfWidth + 64));
				TESObjectCELL* cell = world->GetCellAtPos(_mm_set_ps(0, p.z, p.y, p.x));
				if (!cell || !cell->IsAttached()) {
					float room = (std::max)(0.0f, checked - clearance) / kUnits;
					return (std::min)(cruise, std::sqrt(2 * braking * room));
				}
			}
			checked = ahead;
			if (ahead >= horizon) return cruise;
		}
		return 0;
	}
	static void UpdateRoad(Racer& r, float dt)
	{
		r.roadCheck -= dt;
		if (r.roadCheck > 0) return;
		r.roadCheck = .1f;
		r.roadSpeed = RoadSpeed(r.car);
		bool waiting = r.roadSpeed < 1;
		if (r.roadWaiting && r.roadSpeed < 5) waiting = true;
		if (waiting != r.roadWaiting) {
			r.roadWaiting = waiting;
			Log("race: %s %s at %.2f, distance %.0f, speed %.1f, road limit %.1f; keeping car %08X",
				r.name, waiting ? "waiting for road to load" : "loaded road available", s_time,
				Distance(r.car.p, s_racers[0].car.p), r.car.speed, r.roadSpeed, r.vehicle);
		}
	}
	static bool WantsCycleSprint(const Racer& r);
	static bool CycleFinish(const Racer& r);
	//a living mount never fills fvW, its ground speed is the position delta
	static void BankVelocity(const VehicleSessionState* bank, float& x, float& y)
	{
		if (bank->cfg.livingMount) {
			x = bank->trueWX;
			y = bank->trueWY;
		} else {
			x = bank->planarMotion.fvWX;
			y = bank->planarMotion.fvWY;
		}
	}
	//the planner cruises a mount at its gallop rung, the sprint rein and the trot are
	//scales on that cruise taken from the profile
	struct MountScales { float sprint = 1, trot = 1; };
	static MountScales MountScalesFor(const Car& car, const Config& c)
	{
		MountScales s;
		float top = car.topSpeed * kUnits;
		if (top > 0 && std::isfinite(c.topSpeed)) s.sprint = (std::max)(1.0f, c.topSpeed / top);
		//a spent horse keeps its canter rung under the ladder, the trot is the rest without it
		float rungs[HorseGaitPolicy::kRungs];
		HorseGaitPolicy::Caps(c, rungs);
		float rest = HorseGaitPolicy::Enabled(c, s_cfgGlobal.horseGaitLadder) ? rungs[2] : c.mountRunAnimSpeed;
		if (top > 0 && rest > 0) s.trot = Clamp(rest / top, .1f, 1);
		return s;
	}
	static float MountPaceScale(Racer& r, const Config& c, float& fraction)
	{
		MountScales s = MountScalesFor(r.car, c);
		fraction = MountStaminaFraction(r.vehicle);
		return RaceMount::PaceScale(r.mountEnergy, fraction, r.brain.personality, CycleFinish(r), s.sprint, s.trot);
	}
	static bool NavigationReady(const VehicleSessionState* bank)
	{
		return bank && bank->driving && !bank->transition.phase && !bank->airborne && !bank->rolloverPose.rollover
			&& EngineDemand::CanRun(bank->engineDemand, bank->cfg, bank->vehRefID) && std::isfinite(bank->hkFrame.upDot)
			&& bank->hkFrame.upDot >= RecoveryPolicy::kOverturnedUp;
	}
	static bool NavigationCast(Racer& r, TESObjectREFR* ref, const FlightShell::CastRequest& request,
		FlightShell::CastResult& result, const FlightQuery::Params& params)
	{
		if (s_navigationCasts >= kNavigationCastBudget || s_navigationCredit <= 0) return false;
		bool valid = FlightQuery::Execute(ref, request, result, params);
		++s_navigationCasts;
		++r.escapeCasts;
		s_navigationCredit -= result.queryMicros;
		s_navigationMicros += result.queryMicros;
		r.escapeQueryMicros += result.queryMicros;
		return valid && result.valid && !(result.rejectMask & (FlightShell::kReject_NonFinite | FlightShell::kReject_OutOfRange));
	}
	static unsigned RaceDriver(unsigned vehicle)
	{
		for (unsigned i = 0; i < s_entrants; ++i)
			if (s_racers[i].vehicle == vehicle) {
				if (i) return s_racers[i].driver;
				PlayerCharacter* player = PlayerCharacter::GetSingleton();
				return player ? player->refID : 0;
			}
		return 0;
	}
	//the other racers belong to the traffic sweep, which places them where they will be.
	//the cast can only stop at where they are, so it has to see through them
	static void ExcludeRacers(const Racer& r, FlightQuery::Params& params)
	{
		unsigned next = 3;
		for (unsigned i = 0; i < s_entrants && next + 1 < FlightQuery::Params::kExcludeSlots; ++i) {
			const Racer& other = s_racers[i];
			if (!other.vehicle || other.vehicle == r.vehicle || !other.car.present) continue;
			params.excludeRefID[next++] = other.vehicle;
			if (UInt32 driver = RaceDriver(other.vehicle)) params.excludeRefID[next++] = driver;
		}
	}
	static CarRaceNavigation::Hit CarWorldPath(void* context, const CarRaceNavigation::Path& path, unsigned ignore)
	{
		Racer& r = *(Racer*)context;
		TESObjectREFR* ref = Ref(r.vehicle);
		const auto* bank = SessionForVehicle(r.vehicle);
		if (!ref || !NavigationReady(bank) || !path.count) return {};
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto* body = (hkpRigidBody*)HkResolveBody(ref, &wrapper, &root);
		if (!body) return {};
		NiMatrix33 live;
		//jip's conversion operators are unlinked; retain the wrapper's ni-row/hk-column mapping.
		for (unsigned axis = 0; axis < 3; ++axis)
			std::memcpy(live.cr[axis], body->motion.motionState.transform.rotation.cr[axis], sizeof live.cr[axis]);
		FlightQuery::Params params;
		params.excludeRefID[0] = r.driver;
		params.excludeRefID[1] = ignore;
		if (ignore) params.excludeRefID[2] = RaceDriver(ignore);
		ExcludeRacers(r, params);
		params.driveSurface = true;
		params.supportMinNormalZ = RecoveryPolicy::kOverturnedUp;
		params.predictedPose = true;
		const Car& car = path.poses[0];
		if (!FlightQuery::ReadShapeAabb(ref, params.driveMin, params.driveMax)) return {};
		params.driveMargin = 25 + std::sqrt(car.halfLength * car.halfLength + car.halfWidth * car.halfWidth) * .09f;
		for (unsigned segment = 1; segment <= path.count; ++segment) {
			const Car& probe = path.poses[segment - 1];
			const Car& next = path.poses[segment];
			float moved = path.distances[segment - 1], step = path.distances[segment] - moved;
			params.driveDirection = {next.p.x - probe.p.x, next.p.y - probe.p.y, next.p.z - probe.p.z};
			params.driveOrigin = {probe.p.x, probe.p.y, probe.p.z};
			params.driveYaw = -Angle(next.heading - probe.heading);
			for (unsigned pose = 0; pose < 2; ++pose) {
				NiMatrix33 rotation(live), turn;
				//the sdk copy holds havok columns as ni rows, so the yaw increment is inverted.
				ThisCall(kAddr_MakeZRotation, &turn, -Angle((pose ? next.heading : probe.heading) - car.heading));
				rotation *= turn;
				//future probes follow the authored road plane; the first still uses the live body
				if (segment > 1 || pose) RaceRoadSurface::Frame(s_track, pose ? next : probe, rotation.cr);
				hkMatrix3x4 nativeRotation;
				for (unsigned axis = 0; axis < 3; ++axis) {
					std::memcpy(nativeRotation.cr[axis], rotation.cr[axis], sizeof rotation.cr[axis]);
					nativeRotation.cr[axis][3] = 0;
				}
				params.rotation = &nativeRotation;
				FlightShell::CastRequest request;
				request.shape = FlightShell::kShapeDriveEnvelope;
				request.useLiveOrientation = false;
				request.startPos = {probe.p.x, probe.p.y, probe.p.z};
				request.endPos = {next.p.x, next.p.y, next.p.z};
				FlightShell::CastResult result;
				bool valid = NavigationCast(r, ref, request, result, params);
				bool refined = valid && (result.startOverlap || result.trafficVeto || result.hasObstruction);
				bool confirmed = true;
				if (refined) {
					//the padded box can catch a bank or road edge that the live hull clears.
					request.shape = FlightShell::kShapeExactLive;
					float margin = params.driveMargin;
					params.driveMargin = 0;
					FlightShell::CastResult exact;
					bool exactValid = NavigationCast(r, ref, request, exact, params);
					params.driveMargin = margin;
					//a refusal or an exhausted budget leaves the padded room standing but
					//unconfirmed, the planner may slow for it and must not park on it.
					if (exactValid) result = exact;
					else confirmed = false;
				}
				if ((!valid || result.startOverlap || result.trafficVeto || result.hasObstruction) && s_time >= r.navigationTraceAfter) {
					r.navigationTraceAfter = s_time + 1;
					const auto& origin = body->motion.motionState.transform.translation;
					Log("race cast: ref %08X valid %u stage %u hits %u rejects %02X budget %u/%.0f segment %u pose %u moved %.1f overlap %u/%08X obstruction %u/%08X/%.6f traffic %u/%08X/%.6f normal %.3f/%.3f/%.3f startnormal %.3f/%.3f/%.3f refined %u",
						r.vehicle, valid, (unsigned)result.stage, result.hitCount, result.rejectMask, s_navigationCasts, s_navigationMicros, segment, pose, moved,
						result.startOverlap, result.startRefID, result.hasObstruction, result.obstructionRefID, result.obstructionFraction,
						result.trafficVeto, result.trafficRefID, result.trafficFraction,
						result.obstructionNormal.x, result.obstructionNormal.y, result.obstructionNormal.z,
						result.startNormal.x, result.startNormal.y, result.startNormal.z, refined);
					Log("race cast pose: ref %08X car %.2f/%.2f/%.2f body %.2f/%.2f/%.2f from %.2f/%.2f/%.2f to %.2f/%.2f/%.2f lo %.2f/%.2f/%.2f hi %.2f/%.2f/%.2f margin %.2f",
						r.vehicle, car.p.x, car.p.y, car.p.z, origin.x * kGameUnitsPerHavok, origin.y * kGameUnitsPerHavok, origin.z * kGameUnitsPerHavok,
						request.startPos.x, request.startPos.y, request.startPos.z, request.endPos.x, request.endPos.y, request.endPos.z,
						params.driveMin.x, params.driveMin.y, params.driveMin.z, params.driveMax.x, params.driveMax.y, params.driveMax.z, params.driveMargin);
					if (!valid) {
						Log("race cast rotation: ref %08X heading %.9g/%.9g/%.9g live %.9g/%.9g/%.9g %.9g/%.9g/%.9g %.9g/%.9g/%.9g turn %.9g/%.9g/%.9g %.9g/%.9g/%.9g %.9g/%.9g/%.9g cast %.9g/%.9g/%.9g %.9g/%.9g/%.9g %.9g/%.9g/%.9g",
							r.vehicle, car.heading, probe.heading, next.heading,
							live.cr[0][0], live.cr[0][1], live.cr[0][2], live.cr[1][0], live.cr[1][1], live.cr[1][2], live.cr[2][0], live.cr[2][1], live.cr[2][2],
							turn.cr[0][0], turn.cr[0][1], turn.cr[0][2], turn.cr[1][0], turn.cr[1][1], turn.cr[1][2], turn.cr[2][0], turn.cr[2][1], turn.cr[2][2],
							nativeRotation.cr[0][0], nativeRotation.cr[0][1], nativeRotation.cr[0][2], nativeRotation.cr[1][0], nativeRotation.cr[1][1], nativeRotation.cr[1][2], nativeRotation.cr[2][0], nativeRotation.cr[2][1], nativeRotation.cr[2][2]);
					}
				}
				if (!valid) return {moved, 0, PathStop::Unknown, false};
				if (result.startOverlap) return {moved, result.startRefID, PathStop::World, confirmed};
				if (result.trafficVeto && (!result.hasObstruction || result.trafficFraction <= result.obstructionFraction))
					return {moved + step * Clamp(result.trafficFraction, 0, 1), result.trafficRefID, PathStop::Vehicle, confirmed};
				if (result.hasObstruction)
					return {moved + step * Clamp(result.obstructionFraction, 0, 1), result.obstructionRefID, PathStop::World, confirmed};
			}
		}
		return {path.length, 0, PathStop::Clear, true};
	}
	static bool ReadPushObstacle(void* context, unsigned id, Point direction, CarRaceNavigation::Obstacle& out)
	{
		constexpr unsigned kEntityCollision = 1;
		Racer& r = *(Racer*)context;
		TESObjectREFR* ref = Ref(id);
		if (!id || id == r.vehicle || !ref || ref->IsActor() || ref->GetDisabled() || ref->IsDeleted()) return false;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto* body = (hkpRigidBody*)HkResolveBody(ref, &wrapper, &root);
		if (!body || !body->pWorld || body->collisionType != kEntityCollision) return false;
		unsigned motion = body->motion.type;
		bool dynamic = motion == hkpMotion::kMotionType_Dynamic || motion == hkpMotion::kMotionType_Sphere
			|| motion == hkpMotion::kMotionType_Box || motion == hkpMotion::kMotionType_ThinBox;
		float inverse = body->motion.bodyMassInv;
		if (!dynamic || !std::isfinite(inverse) || inverse <= 0 || !std::isfinite(body->friction)) return false;
		const auto* bank = SessionForVehicle(id);
		bool vehicle = OneBody::IsHull(id);
		if (vehicle) {
			const Config* config = bank ? &bank->cfg : ProfileForForm(OneBody::ProfileFormForHull(id));
			if (!config || !UsesTyreContact(*config) || HasExposedRider(*config)) return false;
		}
		out.id = id;
		out.mass = 1 / inverse;
		out.movable = true;
		const auto& position = body->motion.motionState.transform.translation;
		out.p = {position.x * kGameUnitsPerHavok, position.y * kGameUnitsPerHavok, position.z * kGameUnitsPerHavok};
		const auto& velocity = body->motion.linVelocity;
		out.speed = bank ? bank->planarMotion.fvWX * direction.x + bank->planarMotion.fvWY * direction.y
						 : (velocity.x * direction.x + velocity.y * direction.y) / (HavokBody::kVelScale * kUnits);
		//a stationary vehicle may be holding its brakes; never assume free rolling from its mass.
		float resistance = vehicle ? (bank && bank->actions.brake < .1f && !bank->dynamics.parkingBrake ? .5f : 5.0f)
								   : (std::max)(.25f, body->friction) * 9.81f;
		out.resistance = out.mass * resistance;
		return Finite(out.p) && std::isfinite(out.mass) && std::isfinite(out.speed);
	}
	static bool PushWorldRoom(void* context, const CarRaceNavigation::Obstacle& obstacle, Point direction, float distance)
	{
		Racer& r = *(Racer*)context;
		TESObjectREFR* ref = Ref(obstacle.id);
		if (!ref) return false;
		FlightQuery::Params params;
		params.driveSurface = true;
		params.supportMinNormalZ = RecoveryPolicy::kOverturnedUp;
		params.excludeRefID[0] = r.vehicle;
		params.excludeRefID[1] = RaceDriver(obstacle.id);
		params.excludeRefID[2] = r.driver;
		params.driveDirection = {direction.x * distance, direction.y * distance, 0};
		FlightShell::CastRequest request;
		request.useLiveOrientation = true;
		request.startPos = {obstacle.p.x, obstacle.p.y, obstacle.p.z};
		request.endPos = {obstacle.p.x + direction.x * distance, obstacle.p.y + direction.y * distance, obstacle.p.z};
		FlightShell::CastResult result;
		return NavigationCast(r, ref, request, result, params) && !result.startOverlap
			&& !result.hasObstruction && !result.trafficVeto;
	}
	static bool RaceGroundHeight(void*, Point p, float& out)
	{
		TES* tes = TES::GetSingleton();
		NiPoint2 xy{p.x, p.y};
		float z = 0;
		//0x4572E0 reads the landscape heightmap, no cast, and fails outside a loaded cell
		if (!tes || !tes->GetTerrainHeight(&xy, &z) || !std::isfinite(z)) return false;
		out = z;
		return true;
	}
	static Command CarRoadCommand(Racer& r, const Car& car, const Car* traffic, unsigned count, float dt)
	{
		const auto* bank = SessionForVehicle(r.vehicle);
		CarRaceNavigation::Access access;
		access.context = &r;
		access.query = CarWorldPath;
		access.obstacle = ReadPushObstacle;
		access.pushRoom = PushWorldRoom;
		access.ground = RaceGroundHeight;
		access.time = s_time;
		access.ready = r.roadSpeed >= 1 && NavigationReady(bank);
		access.plan = s_navigationOwner == r.vehicle;
		access.priority = r.escapePermitted;
		const Racer& player = s_racers[0];
		if (player.mounted && player.car.present && player.car.racing && player.vehicle != r.vehicle) access.hounded = player.vehicle;
		if (bank) {
			access.mass = bank->cfg.mass;
			if (access.plan) r.navigationDriveForce = AvailableDriveForce(r.vehicle);
			access.driveForce = r.navigationDriveForce;
		}
		for (unsigned i = 1; i < s_entrants; ++i)
			if (s_racers[i].vehicle == r.escapeLease.owner && i != (unsigned)(&r - s_racers)) {
				access.yieldBack = CarRaceNavigation::NeedsRoom(s_racers[i].navigation)
					&& CarRaceNavigation::YieldBack(car, s_racers[i].car);
			}
		return CarRaceNavigation::Drive(s_track, r.navigation, r.brain, car, traffic, count, dt, access);
	}
	static Command RoadCommand(Racer& r, const Car* traffic, unsigned count, float dt)
	{
		r.brain.itemLine = Dynamite::Lane(r.vehicle, s_track, traffic, count, s_time, r.brain.itemLane);
		Car car = r.car;
		if (car.cycle && WantsCycleSprint(r) && r.roadSpeed >= r.car.topSpeed) car.topSpeed *= RaceCycle::kSprintCadence;
		car.topSpeed = (std::min)(DraftTopSpeed(car), r.roadSpeed);
		car.draft = 0;
		car.allowDraft = car.allowDraft && s_slipstream;
		if (r.roadSpeed < r.car.topSpeed) {
			r.brain.stuck = r.brain.reversing = r.brain.hitTime = 0;
			r.recover = false;
		}
		Command cmd;
		if (car.cycle) cmd = Drive(s_track, r.brain, car, traffic, dt, count);
		else cmd = CarRoadCommand(r, car, traffic, count, dt);
		if (r.roadSpeed < 1) {
			cmd.throttle = cmd.reverse = 0;
			cmd.brake = 1;
			cmd.recover = false;
			cmd.pace = 0;
			r.brain.stuck = r.brain.reversing = 0;
			r.brain.carEscape = {};
			r.brain.backing = false;
			r.navigation = {};
		}
		return cmd;
	}
	static void ClearDraft()
	{
		s_draftPoll = 0;
		for (auto& d : s_drafts) d = {};
		for (auto& r : s_racers) r.car.draft = 0;
	}
	static void Fail(Racer& r, const char* reason)
	{
		if (r.progress.finished || r.progress.dnf) return;
		r.progress.dnf = true;
		r.dnfReason = reason;
		Log("race: %s DNF: %s at %.2f", r.name, reason, s_time);
	}
	static void CheckFuel(Racer& r, const VehicleSessionState* session, float dt)
	{
		if (r.progress.finished || r.progress.dnf) return;
		constexpr float kStoppedSpeed = .75f, kDryStopSeconds = 2;
		bool emptyFuel = VehiclePersistence::EmptyFuel(r.vehicle);
		if (!session || !session->driving || !session->cfg.fuelOn || session->transition.phase
			|| !emptyFuel
			|| !std::isfinite(session->trueHorizMS) || !std::isfinite(session->trueVzMS)
			|| !std::isfinite(session->planarMotion.fvWX) || !std::isfinite(session->planarMotion.fvWY)
			|| session->trueHorizMS >= kStoppedSpeed || std::fabs(session->trueVzMS) >= kStoppedSpeed
			|| std::hypot(session->planarMotion.fvWX, session->planarMotion.fvWY) >= kStoppedSpeed) {
			r.fuelStopped = 0;
			return;
		}
		if (!std::isfinite(dt) || dt <= 0 || dt > .1f) return;
		r.fuelStopped += dt;
		if (r.fuelStopped >= kDryStopSeconds) {
			Fail(r, session->cfg.reactorCoolant ? "Coolant depleted" : "Out of fuel");
			if (&r == s_racers) {
				CornerMessage(session->cfg.reactorCoolant ? "DNF: coolant depleted. You may exit your vehicle."
														  : "DNF: out of fuel. You may exit your vehicle.");
				s_hudTime = 0;
			}
		}
	}
	//the rails come down with the race so a cycling field or a fresh visit sees a clean circuit
	static void LowerRails()
	{
		if (!InWorld()) return;
		for (unsigned i = 0; i < s_courseCount; ++i) {
			const auto& entry = s_course[i];
			if (entry.category != 2) continue;
			TESObjectREFR* ref = Ref(entry.ref.id);
			if (ref && ref->baseForm && ref->baseForm->refID == entry.ref.base && !ref->GetDisabled())
				ThisCall<void>(kAddr_RefrDisable, ref);
		}
	}
	static void Stop(const char* reason)
	{
		Dynamite::Stop();
		s_kickRequested = false;
		++s_kickGeneration;
		s_kickEffectCount = 0;
		RaceAudio::Cancel();
		ClearDraft();
		RaceWeapons::Set(0, nullptr, 0);
		s_phase = Results;
		s_phaseTime = 0;
		RaceActorCollision::Reset();
		strncpy_s(s_notice, reason, _TRUNCATE);
		for (unsigned i = 0; i < s_entrants; ++i) Fail(s_racers[i], "Race stopped");
		for (unsigned i = 1; i < s_entrants; ++i) RetireCar(s_racers[i]);
		RaceRoad::End();
		unsigned generation = s_kickGeneration;
		RaceParkedVehicles::Restore();
		if (generation != s_kickGeneration) return;
		LowerRails();
		if (s_racers[0].owned && s_racers[0].vehicle != GetPlayerVehicle()) RetireCar(s_racers[0]);
		HideGraphic(s_gate);
		HideGraphic(s_flash);
		s_gateIndex = ~0u;
		CornerMessage(reason);
		Log("race: %s at %.2f seconds", reason, s_time);
	}
	static void Complete()
	{
		Dynamite::Stop();
		unsigned place = 1;
		for (unsigned i = 1; i < s_entrants; ++i)
			if (Score(s_track, s_racers[i].progress) > Score(s_track, s_racers[0].progress)) ++place;
		bool prize = RaceRewards::RecordFinish(s_racers[0].progress.finished && !s_racers[0].estimated,
			s_racers[0].progress.dnf, place, s_entrants);
		if (s_racers[0].progress.finished && !s_racers[0].estimated && !s_racers[0].progress.dnf && s_courseIndex < kCourseCount) {
			//the results board is the race's card
			StuntXP::Carded();
			StuntXP::Race(StuntXPPolicy::NameHash(kCourses[s_courseIndex].name), place);
		}
		const Config* profile = ProfileForForm(s_racers[0].base);
		VehicleAwards::RecordFinish(s_courseIndex < kCourseCount ? kCourses[s_courseIndex].name : nullptr,
			profile && profile->motorcycle, s_racers[0].progress.finished, s_racers[0].progress.dnf,
			s_racers[0].estimated, place, s_entrants);
		char message[128];
		if (s_racers[0].progress.dnf) std::snprintf(message, sizeof message, "DNF  |  %s", s_racers[0].dnfReason);
		else std::snprintf(message, sizeof message, "RACE COMPLETE  |  You finished %u / %u%s", place, s_entrants,
			prize ? "  |  Formula Racer unlocked! Return home, then claim in F10 Garage." : "");
		for (unsigned i = 0; i < s_entrants; ++i) {
			const auto& r = s_racers[i];
			Log("race: result %s %s %.2f %s", r.name, r.estimated ? "estimated" : r.progress.finished ? "finished"
																									  : "DNF",
				r.progress.finishTime, r.dnfReason);
			RacePodium::Offer(r.driver, r.name, !i, r.progress.finished && !r.progress.dnf, r.remote, r.progress.finishTime);
		}
		//Stop retires every driver
		RacePodium::Capture();
		Stop(message);
	}
	static void FormatRaceTime(char* out, size_t size, float time)
	{
		if (!std::isfinite(time) || time < 0) {
			std::snprintf(out, size, "--");
			return;
		}
		std::snprintf(out, size, "%02d:%05.2f", (int)time / 60, std::fmod(time, 60.0f));
	}
	static RaceFinish::Action FinishAction()
	{
		if (!s_hudVisible) return RaceFinish::None;
		if (s_phase == Running && (s_racers[0].progress.finished || s_racers[0].progress.dnf)) return RaceFinish::End;
		if (s_phase == Results) return s_resultsOpen ? RaceFinish::Close : RaceFinish::Show;
		return RaceFinish::None;
	}
	static void FinishPrompt(char* out, size_t size, RaceFinish::Action action)
	{
		out[0] = 0;
		if (action == RaceFinish::None) return;
		char binding[256] = {};
		ControlPushText(eCtrlID_Activate, binding);
		const char* verb = action == RaceFinish::End ? "end race" : action == RaceFinish::Show ? "view results"
																							   : "close results";
		std::snprintf(out, size, "Press %s to %s%s", *binding ? binding : "Activate", verb,
			RaceTravel::CanReturn() ? ". Return home from the F10 Racing page" : "");
	}
	static void PublishResults()
	{
		if (s_phase != Results && !(s_phase == Running && (s_racers[0].progress.finished || s_racers[0].progress.dnf))) return;
		RaceFinish::Board board;
		board.count = s_entrants;
		board.laps = s_laps;
		board.final = s_phase == Results;
		board.quickFinish = s_phase == Running;
		FinishPrompt(board.prompt, sizeof board.prompt, FinishAction());
		strncpy_s(board.course, s_courseIndex < kCourseCount ? kCourses[s_courseIndex].name : "Racing", _TRUNCATE);
		RacePresentation::BestLap(board.bestLap, sizeof board.bestLap);
		strncpy_s(board.summary, s_phase == Results ? s_notice : s_racers[0].progress.finished ? "Your finish is recorded. You may exit without penalty."
																							   : "DNF. The remaining drivers are still racing.",
			_TRUNCATE);
		unsigned order[kEntrants];
		for (unsigned i = 0; i < s_entrants; ++i) order[i] = i;
		std::sort(order, order + s_entrants, [](unsigned a, unsigned b) {
			double x = Score(s_track, s_racers[a].progress), y = Score(s_track, s_racers[b].progress);
			return x == y ? a < b : x > y;
		});
		const Racer& winner = s_racers[order[0]];
		for (unsigned i = 0; i < s_entrants; ++i) {
			const Racer& r = s_racers[order[i]];
			auto& row = board.rows[i];
			row.player = order[i] == 0;
			row.estimated = r.estimated;
			row.dnf = r.progress.dnf;
			board.estimated |= r.estimated;
			strncpy_s(row.name, r.name, _TRUNCATE);
			strncpy_s(row.car, r.carName, _TRUNCATE);
			if (r.progress.finished) {
				strcpy_s(row.state, r.estimated ? "ESTIMATED" : "FINISHED");
				FormatRaceTime(row.time, sizeof row.time, r.progress.finishTime);
				if (!i) strcpy_s(row.gap, "WINNER");
				else std::snprintf(row.gap, sizeof row.gap, "+%.2fs", r.progress.finishTime - winner.progress.finishTime);
			} else if (r.progress.dnf) {
				strncpy_s(row.state, r.dnfReason, _TRUNCATE);
				strcpy_s(row.time, "DNF");
			} else {
				std::snprintf(row.state, sizeof row.state, "LAP %u / %u", (std::min)(s_laps, r.progress.laps + 1), s_laps);
				float finish = RaceFinish::Estimate(s_track, r.progress, r.pace, s_laps, s_time, r.car.topSpeed);
				FormatRaceTime(row.time, sizeof row.time, finish);
				strcpy_s(row.gap, "ETA");
			}
		}
		s_results = board;
	}
	static Point Position(TESObjectREFR* ref) { return {ref->position.x, ref->position.y, ref->position.z}; }
	static bool StepFlyby(float dt)
	{
		RaceFlyby::Vec grid[kEntrants];
		unsigned count = 0;
		TESObjectREFR* player = Ref(s_racers[0].vehicle);
		if (player)
			for (unsigned i = 0; i < s_entrants; ++i)
				if (TESObjectREFR* veh = Ref(s_racers[i].vehicle)) grid[count++] = {veh->position.x, veh->position.y, veh->position.z};
		return RacePresentation::StepFlyby(dt, grid, count, player ? player->rotation.z : 0);
	}
	static TESObjectREFR* CourseReference(const CourseRef& entry)
	{
		TESObjectREFR* ref = Ref(entry.ref.id);
		if (!ref || !ref->baseForm || ref->baseForm->refID != entry.ref.base) {
			Log("race: course reference %08X base %08X expected %08X", entry.ref.id, ref && ref->baseForm ? ref->baseForm->refID : 0, entry.ref.base);
			return nullptr;
		}
		TESWorldSpace* world = ThisCall<TESWorldSpace*>(kGetRefWorldspace, ref);
		if (!world || world->refID != s_world) {
			Log("race: course reference %08X world %08X expected %08X", entry.ref.id, world ? world->refID : 0, s_world);
			return nullptr;
		}
		return ref;
	}
	static bool ApplyCourse()
	{
		if (!InWorld()) return false;
		for (unsigned i = 0; i < s_courseCount; ++i)
			if (!CourseReference(s_course[i])) return false;
		unsigned changed = 0, kinds[8], kindCount = 0;
		for (unsigned i = 0; i < s_courseCount; ++i) {
			const auto entry = s_course[i];
			if (!InWorld()) return false;
			TESObjectREFR* ref = CourseReference(entry);
			if (!ref) return false;
			bool enabled = entry.category == 2 ? s_raceJumps : entry.tier <= (entry.category ? s_raceRaiders : s_raceObstacles);
			if (enabled && entry.category == 1 && kindCount < 8 && std::find(kinds, kinds + kindCount, entry.ref.base) == kinds + kindCount)
				kinds[kindCount++] = entry.ref.base;
			if (ref->GetDisabled() == enabled) {
				if (enabled) ThisCall<void>(kRefrEnable, ref);
				else ThisCall<void>(kAddr_RefrDisable, ref);
				++changed;
			}
		}
		for (unsigned i = 0; i < s_track.hazardCount; ++i) s_track.hazards[i].enabled = s_track.hazards[i].tier <= s_raceObstacles;
		RaceActorPreload::Hold(kinds, kindCount);
		s_coursePoll = 0;
		Log("race: course obstacles level %u raiders level %u rails %u, %u/%u references changed", s_raceObstacles, s_raceRaiders, s_raceJumps, changed, s_courseCount);
		return true;
	}
	static void UpdateCourse(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || !s_loaded || !InWorld()) return;
		s_coursePoll -= dt;
		if (s_coursePoll > 0) return;
		s_coursePoll = .2f;
		unsigned fixed = 0;
		for (unsigned i = 0; i < s_courseCount; ++i) {
			const auto entry = s_course[i];
			TESObjectREFR* ref = Ref(entry.ref.id);
			if (!ref || !ref->baseForm || ref->baseForm->refID != entry.ref.base || ref->GetDisabled()) continue;
			NiNode* root = ref->GetRefNiNode();
			BSFadeNode* fade = root ? root->GetFadeNode() : nullptr;
			if (!fade || (fade->m_flags & NiAVObject::kNiFlag_IgnoreFade)) continue;
			//cloning clears the nif's ignore-fade bit; use the native flag/fade primitives.
			ThisCall<void>(0x43B370, fade, true, NiAVObject::kNiFlag_IgnoreFade);
			ThisCall<void>(0x476AB0, fade);
			CdeclCall<void>(0xB6BB30, fade, 1.0f);
			++fixed;
		}
		if (fixed) Log("race: prepared distance visibility for %u course models", fixed);
	}
	static void ConfigureCar(Car& car, const Config& c, unsigned cornerPercent = s_aiCornerPercent)
	{
		car.mount = c.livingMount != 0;
		if (car.mount) {
			//a horse takes the exposed rider planner, cruising at the gallop rung with the
			//sprint added by the pace policy. the corner figure stays on the cycle path
			car.cycle = true;
			car.allowDraft = false;
			car.allowContact = false;
			car.halfWidth = 30;
			car.halfLength = 80;
			car.wheelbase = 120;
			//pace reductions use natural deceleration, planned for the slowest horse stat.
			car.braking = PlanningBraking(c);
			float cruise = c.mountGallopAnimSpeed > 0 ? c.mountGallopAnimSpeed : c.topSpeed * .7f;
			if (HorseGaitPolicy::Enabled(c, s_cfgGlobal.horseGaitLadder)) {
				float rungs[HorseGaitPolicy::kRungs];
				HorseGaitPolicy::Caps(c, rungs);
				cruise = rungs[3];
			}
			car.topSpeed = Clamp(cruise / kUnits, .5f, 48);
			if (std::isfinite(c.jumpVelocity) && c.jumpVelocity > 0) car.jumpApexSeconds = c.jumpVelocity / 9.81f;
			car.canterSpeed = (std::max)(0.0f, c.mountCanterThreshold) / kUnits;
			car.gallopSpeed = (std::max)(0.0f, c.mountGallopThreshold) / kUnits;
			return;
		}
		car.cycle = c.bicycle && !c.motorcycle;
		car.allowDraft = CanSlipstream(c);
		car.allowContact = !car.cycle;
		car.wheelbase = EffectiveDynamicsFrontDistance(c) + EffectiveDynamicsRearDistance(c);
		car.halfLength = (std::max)(car.cycle ? 50.0f : 150.0f, car.wheelbase * .65f);
		car.halfWidth = car.cycle ? 35.0f : (std::max)(65.0f, c.dynamicsHalfTrack + 20);
		car.topSpeed = Clamp(c.topSpeed / kUnits, car.cycle ? .5f : 12.0f, 48);
		car.braking = PlanningBraking(c);
		//the steering controller blends toward the high speed figure once the car is moving,
		//so min() would pin the planner to the standing start number. Pace already applies
		//the planning margin.
		auto corner = DrivingDynamics::ResolveSteeringEnvelope(car.topSpeed,
			c.steerLateralG * c.lateralGripScale, c.steerHighSpeedG * c.lateralGripScale,
			c.steerBlendStart, c.steerBlendEnd, c.steerHighSpeedRate);
		//a mount has no tyres to lose
		car.grip = c.livingMount ? 1.0f : RoadWetness::PlanningGrip();
		car.cornerAcceleration = (std::max)(1.0f, corner.lateralG * 9.81f * cornerPercent / 100.0f * car.grip);
	}

	static void ReadParkedCar(Car& car, TESObjectREFR* ref)
	{
		auto sample = Project(s_track, car.p, car.distance);
		float heading = std::atan2(sample.forward.x, sample.forward.y);
		float angle = Angle(ref->rotation.z + kPi / 2 - heading);
		float c = std::fabs(std::cos(angle)), s = std::fabs(std::sin(angle));
		float width = car.halfWidth * c + car.halfLength * s;
		float length = car.halfLength * c + car.halfWidth * s;
		FlightShell::Vec3 lo, hi;
		if (FlightQuery::ReadShapeAabb(ref, lo, hi, true)) {
			//a fallen hull's height also occupies the road; use havok's live pitch/roll bounds.
			car.p = {(lo.x + hi.x) * .5f, (lo.y + hi.y) * .5f, car.p.z};
			float x = (hi.x - lo.x) * .5f, y = (hi.y - lo.y) * .5f;
			width = (std::max)(width, x * std::fabs(sample.forward.y) + y * std::fabs(sample.forward.x));
			length = (std::max)(length, x * std::fabs(sample.forward.x) + y * std::fabs(sample.forward.y));
			sample = Project(s_track, car.p, car.distance);
		}
		car.halfWidth = width;
		car.halfLength = length;
		car.heading = heading;
		car.speed = car.slip = 0;
		car.distance = sample.distance;
		car.lateral = sample.lateral;
	}
	static bool ReadCar(Racer& r)
	{
		TESObjectREFR* veh = Ref(r.vehicle);
		if (!veh || !veh->baseForm || veh->baseForm->refID != r.base) return false;
		r.car.p = Position(veh);
		if (!Finite(r.car.p)) return false;
		r.car.present = veh->GetRefNiNode() != nullptr;
		r.car.id = r.vehicle;
		r.car.racing = !r.progress.finished && !r.progress.dnf;
		VehicleSessionState* bank = SessionForVehicle(r.vehicle);
		if (bank && bank->driving) {
			float vx, vy;
			BankVelocity(bank, vx, vy);
			r.car.heading = bank->heading;
			r.car.speed = vx * std::sin(bank->heading) + vy * std::cos(bank->heading);
			r.car.rack = -(bank->dynamics.patch[0].steer + bank->dynamics.patch[1].steer) * .5f;
			const Config& c = bank->cfg;
			ConfigureCar(r.car, c, r.rival ? s_rivalCornerPercent : s_aiCornerPercent);
			if (!r.car.cycle) {
				if (r.hullHalfLength <= 0 && s_time >= r.hullCheckAfter) {
					r.hullCheckAfter = s_time + .5f;
					FlightShell::Vec3 lo, hi;
					if (FlightQuery::ReadShapeAabb(veh, lo, hi)) {
						r.hullHalfLength = (std::max)(std::fabs(lo.x), std::fabs(hi.x));
						r.hullHalfWidth = (std::max)(std::fabs(lo.y), std::fabs(hi.y));
					}
				}
				//the measured hull replaces the full-size car fallback; keep the wheelbase covered
				if (r.hullHalfLength > 0) r.car.halfLength = (std::max)(r.car.wheelbase * .65f, r.hullHalfLength);
				r.car.halfWidth = (std::max)(r.car.halfWidth, r.hullHalfWidth);
			}
			float speed = std::sqrt(vx * vx + vy * vy);
			r.car.slip = speed > 2 ? Angle(std::atan2(vx, vy) - bank->heading) : 0;
			float steering = c.lateralGripScale * RoadWetness::SteeringGrip(UsesTyreContact(c));
			auto envelope = DrivingDynamics::ResolveSteeringEnvelope(speed, c.steerLateralG * steering,
				c.steerHighSpeedG * steering, c.steerBlendStart, c.steerBlendEnd, c.steerHighSpeedRate);
			r.car.steerLock = DrivingDynamics::SpeedSensitiveSteeringLimit(speed, r.car.wheelbase / kUnits,
								  envelope.lateralG, c.steerMax, c.steerMin)
				* kPi / 180;
		} else {
			const Config* cfg = bank ? &bank->cfg : ProfileForForm(r.base);
			if (cfg) ConfigureCar(r.car, *cfg, r.rival ? s_rivalCornerPercent : s_aiCornerPercent);
			ReadParkedCar(r.car, veh);
		}
		return true;
	}
	static bool ReadForeignCar(UInt32 id, Car& car)
	{
		bool entrant = false;
		for (unsigned i = 0; i < s_entrants; ++i)
			if (s_racers[i].vehicle == id) entrant = true;
		if (entrant) return false;
		TESObjectREFR* ref = Ref(id);
		if (!ref || ref->GetDisabled() || !ref->GetRefNiNode() || !ref->parentCell
			|| !ref->parentCell->worldSpace || ref->parentCell->worldSpace->refID != s_world) return false;
		Point p = Position(ref);
		if (!Finite(p)) return false;
		float nearest = 6000, hint = 0;
		for (unsigned i = 0; i < s_entrants; ++i) {
			float distance = Distance(p, s_racers[i].car.p);
			if (distance < nearest) {
				nearest = distance;
				hint = s_racers[i].car.distance;
			}
		}
		if (nearest >= 6000) return false;
		const Config* cfg = ProfileForForm(OneBody::ProfileFormForHull(id));
		if (!cfg) return false;
		car = Car();
		ConfigureCar(car, *cfg);
		auto sample = Project(s_track, p, hint);
		if (sample.error > s_track.halfWidth + car.halfLength || std::fabs(p.z - sample.p.z) > 128) return false;
		car.id = id;
		car.p = p;
		car.present = true;
		car.racing = false;
		car.allowContact = car.allowDraft = false;
		car.distance = sample.distance;
		car.lateral = sample.lateral;
		car.heading = ref->rotation.z + kPi / 2;
		auto* bank = SessionForVehicle(id);
		if (bank && bank->driving) {
			car.heading = bank->heading;
			car.speed = bank->planarMotion.fvWX * std::sin(car.heading) + bank->planarMotion.fvWY * std::cos(car.heading);
		} else {
			ReadParkedCar(car, ref);
		}
		return true;
	}
	static void ReadForeignTraffic(float dt)
	{
		s_trafficPoll -= dt;
		if (s_trafficPoll > 0) {
			for (unsigned i = 0; i < s_foreignCount;)
				if (ReadForeignCar(s_foreignTraffic[i].id, s_foreignTraffic[i])) ++i;
				else s_foreignTraffic[i] = s_foreignTraffic[--s_foreignCount];
			return;
		}
		s_trafficPoll = .25f;
		unsigned previousCount = s_foreignCount;
		UInt32 previous[kForeignVehicles]{};
		for (unsigned i = 0; i < previousCount; ++i) previous[i] = s_foreignTraffic[i].id;
		s_foreignCount = 0;
		s_foreignOverflow = false;
		UInt32 ids[64], after = 0;
		unsigned generation = s_kickGeneration;
		for (;;) {
			unsigned count = OneBody::CopyHullRefsAfter(after, ids, 64);
			for (unsigned n = 0; n < count; ++n) {
				UInt32 id = ids[n];
				Car car;
				if (!ReadForeignCar(id, car)) continue;
				bool cleared = RaceParkedVehicles::Clear(id);
				if (generation != s_kickGeneration || !Active()) return;
				if (cleared) continue;
				if (s_foreignCount == kForeignVehicles) {
					s_foreignOverflow = true;
					continue;
				}
				s_foreignTraffic[s_foreignCount++] = car;
				bool known = false;
				for (unsigned i = 0; i < previousCount; ++i)
					if (previous[i] == id) known = true;
				if (!known) Log("race traffic: foreign %08X route %.0f lateral %.1f speed %.2f body %.1f/%.1f",
					id, car.distance, car.lateral, car.speed, car.halfWidth, car.halfLength);
			}
			if (count < 64) break;
			after = ids[count - 1];
		}
	}
	static TESObjectREFR* Place(UInt32 baseID, Point p, float yaw)
	{
		TESForm* base = LookupForm(baseID);
		TESForm* world = LookupForm(s_world);
		DataHandler* data = DataHandler::GetSingleton();
		if (!data || !base || !world || world->typeID != kFormType_TESWorldSpace
			|| (base->typeID != kFormType_TESObjectSTAT && base->typeID != kFormType_TESNPC)) return nullptr;
		NiVector3 pos{p.x, p.y, p.z}, rot{0, 0, yaw};
		//the sdk does not expose PlaceObject. it assigns the cell and full transform before 3d loads.
		return ThisCall<TESObjectREFR*>(0x4698A0, data, base, &pos, &rot,
			(TESObjectCELL*)nullptr, (TESWorldSpace*)world, (TESObjectREFR*)nullptr, 0, (ExtraDataList*)nullptr);
	}
	static bool Spawn(Racer& r)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		r.vehicle = SpawnVehicle(r.base, pc);
		TESObjectREFR* veh = Ref(r.vehicle);
		if (!veh) return false;
		r.owned = true;
		Point p = r.car.p;
		MoveToRef(veh, pc, p.x - pc->position.x, p.y - pc->position.y, p.z - pc->position.z);
		veh = Ref(r.vehicle);
		if (!veh) return false;
		ThisCall<void>(kSetRefPersists, veh, true);
		if (r.car.mount) SetAngleZ(veh, 0, 0, r.car.heading);
		else {
			SetAngleZ(veh, 0, 0, r.car.heading - kPi / 2);
			OneBody::Relocate(veh, {p.x, p.y, p.z}, r.car.heading);
		}
		r.pending = 0;
		r.positioned = false;
		r.mounted = false;
		return true;
	}
	static Point MountStandPoint(const Racer& r, TESObjectREFR* veh, float& yaw)
	{
		NiVector3 feet;
		float standYaw = 0;
		const Config* c = ProfileForForm(r.base);
		yaw = r.car.heading;
		if (c && HorseMount::MountGroundPoint(veh, *c, false, feet, standYaw)) {
			yaw = standYaw;
			return {feet.x, feet.y, feet.z};
		}
		return r.car.p + Point{-std::cos(r.car.heading), std::sin(r.car.heading), 0} * 90;
	}
	static bool Ready(Racer& r, bool player, float dt)
	{
		r.pending += dt;
		TESObjectREFR* veh = Ref(r.vehicle);
		//a resumed driver owns the live body; parked configuration waits until dismount
		bool seated = player && GetPlayerVehicle() == r.vehicle && s_playerSession.driveActive;
		if (!veh || !veh->GetRefNiNode() || (r.car.mount ? !IsLivingMountActor(veh) : !seated && !OneBody::ReadyForDrive(r.vehicle))) return false;
		if (!r.positioned) {
			Point p = r.returning ? r.staging : r.car.p;
			//spawn and wake already moved the mount, the hull waits for its body
			if (seated && !r.car.mount) {
				unsigned generation = s_kickGeneration;
				if (s_playerSession.transition.phase || !RoadReady(r.car, false)
					|| !RaceGrid::PlacePlayer(r.vehicle, {p.x, p.y, p.z}, r.car.heading)
					|| generation != s_kickGeneration) return false;
			} else if (r.car.mount) SetAngleZ(veh, 0, 0, r.car.heading);
			else if (!OneBody::Relocate(veh, {p.x, p.y, p.z}, r.car.heading)) return false;
			r.positioned = true;
			if (!r.car.mount && r.hp > 0) {
				float excess = OneBody::Health(r.vehicle) - r.hp;
				if (excess > 0) OneBody::Damage(r.vehicle, excess, false);
			}
			if (r.fuel >= 0) SetVehicleFuel(r.vehicle, r.fuel);
		}
		if (player) {
			if (GetPlayerVehicle() == r.vehicle) {
				bool ready = s_playerSession.driveActive && !s_playerSession.transition.phase;
				if (ready) r.boarded = true;
				return ready;
			}
			if (!r.mounted && RoadReady(r.car, false)) r.mounted = MountRacePlayer(r.vehicle);
			return false;
		}
		if (!r.driver) {
			Point at = r.car.p + Point{0, 0, 80};
			float yaw = r.car.heading;
			//the rider stands at the mount point and climbs on, the driver drops into the seat
			if (r.car.mount) at = MountStandPoint(r, veh, yaw);
			TESObjectREFR* driver = Place(r.driverBase, at, yaw);
			if (!driver || !driver->IsActor()) return false;
			r.driver = driver->refID;
			ThisCall<void>(kSetRefPersists, driver, true);
		}
		VehicleSessionState* bank = SessionForVehicle(r.vehicle);
		if (bank && bank->driving && bank->driveActive && bank->aiNpc.RefID() == r.driver) {
			r.mounted = true;
			return true;
		}
		r.retry -= dt;
		if (RideStateForVehicle(r.vehicle) == kState_None && r.retry <= 0) {
			r.retry = 1;
			TESObjectREFR* driver = Ref(r.driver);
			veh = Ref(r.vehicle);
			if (!veh || !driver || !driver->IsActor()) return false;
			RideRequest request;
			request.vehicle = veh;
			request.driver = (Actor*)driver;
			request.navMode = kNav_Race;
			request.source = kRide_Race;
			const char* error = nullptr;
			if (!StartRide(request, &error)) {
				Log("race: driver refused: %s car %08X driver %08X knocked %u", error ? error : "unknown",
					r.vehicle, r.driver, r.knockedOff);
				return false;
			}
		}
		return false;
	}
	static void Start()
	{
		LogScope scope;
		if (s_courseIndex >= kCourseCount) {
			CornerMessage("Enter a supported race world first.");
			return;
		}
		if (!s_loaded && !LoadTrack()) {
			CornerMessage("Race content could not load. Check new_vegas_drivables.log.");
			return;
		}
		if (!RaceWeapons::InitHooks()) {
			CornerMessage("Race weapon rules unavailable. Check new_vegas_drivables.log.");
			return;
		}
		if (!InWorld() || (s_start.world && s_start.world != s_world)) {
			CornerMessage("Enter the selected race world first.");
			return;
		}
		if (s_phase == Preparing || s_phase == Countdown || s_phase == Running) {
			CornerMessage("A race is already running.");
			return;
		}
		VehicleKind requested = GetPlayerVehicle() ? VehicleForBase(ConfigMenu::GetRiddenProfile())
			: s_start.playerBase                   ? VehicleForBase(s_start.playerBase)
												   : InvalidVehicle;
		if (SelectCourseForKind(requested) && !s_loaded) {
			CornerMessage("Race content could not load. Check new_vegas_drivables.log.");
			return;
		}
		bool buggyCourse = s_courseIndex == kIvanpahBuggyCourse;
		bool kartCourse = CourseIsKart(s_courseIndex);
		if (kartCourse && !s_start.setup && !RepconnArenaRace::Defaults(s_start, Resolve)) {
			CornerMessage("The arena's go-karts are unavailable.");
			return;
		}
		if (buggyCourse && !s_start.setup) {
			s_start.setup = true;
			s_start.opponents = 3;
			s_start.obstacles = s_start.raiders = 0;
			if (!s_start.playerBase) s_start.playerBase = s_playerVehicle;
			if (!s_start.count) {
				s_start.count = 1;
				s_start.vehicles[0] = s_playerVehicle;
			}
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		Point anchor = GetPlayerVehicle() && Ref(GetPlayerVehicle()) ? Position(Ref(GetPlayerVehicle())) : Position(pc);
		UInt32 own = GetPlayerVehicle();
		bool stageOwn = own && OneBody::IsHull(own);
		VehicleKind ownKind = own ? VehicleForBase(ConfigMenu::GetRiddenProfile()) : InvalidVehicle;
		if (stageOwn && (!s_playerSession.driveActive || s_playerSession.transition.phase)) {
			CornerMessage("Finish entering the vehicle before starting a race.");
			return;
		}
		if (own && !stageOwn) {
			Sample sample = Project(s_track, anchor, 0);
			float heading = std::atan2(sample.forward.x, sample.forward.y);
			bool narrow = ownKind == Bicycles || ownKind == Horses;
			float vx = 0, vy = 0;
			BankVelocity(&s_playerSession, vx, vy);
			if ((!OneBody::IsHull(own) && !IsLivingMountActor(Ref(own))) || ownKind == InvalidVehicle
				|| !s_playerSession.driveActive || s_playerSession.transition.phase
				|| std::fabs(vx) + std::fabs(vy) > 1
				|| sample.distance > (narrow || buggyCourse || kartCourse ? -250 : -900) || sample.distance < (narrow || buggyCourse || kartCourse ? -2500 : -6000)
				|| sample.error > (std::min)(600.0f, s_track.halfWidth - (narrow ? 35.0f : 65.0f))
				|| std::fabs(Angle(s_playerSession.heading - heading)) > .35f) {
				CornerMessage("Stop behind the finish, facing along the course, or enter on foot for a loan vehicle.");
				return;
			}
		}
		UInt32 ownBase = own ? ConfigMenu::GetRiddenProfile() : 0;
		if (own && !stageOwn && s_start.playerBase && s_start.playerBase != ownBase) {
			CornerMessage("Your selected vehicle differs from the one you are riding. Start on foot to borrow it.");
			return;
		}
		UInt32 playerBase = own ? ownBase : s_start.playerBase;
		if (!playerBase) playerBase = RouteDefaults() ? s_playerVehicle : LoanCarBase();
		VehicleKind kind = VehicleForBase(playerBase);
		if (kind == InvalidVehicle) {
			CornerMessage("Selected race vehicle is unavailable.");
			return;
		}
		//a mixed field lines up on the car grid
		VehicleKind grid = kind;
		unsigned pool[16]{}, poolCount = 0;
		if (s_start.count) {
			for (unsigned i = 0; i < s_start.count; ++i) {
				if (VehicleForBase(s_start.vehicles[i]) != kind) grid = Cars;
				if (VehicleForBase(s_start.vehicles[i]) == InvalidVehicle) {
					CornerMessage("An assigned opponent vehicle is unavailable.");
					return;
				}
			}
		} else {
			poolCount = GetVehiclePool(pool, 16, kind);
			if (!poolCount) {
				CornerMessage("No eligible vehicles are available for this event.");
				return;
			}
		}
		unsigned free = 0;
		for (UInt32 i = 0; i < s_aiSessionCap; ++i)
			if (!s_aiSessions[i].driving) ++free;
		unsigned entrants = (std::min)(s_start.setup ? s_start.opponents : s_opponents, s_driverCount) + 1;
		if (free < entrants - 1) {
			char message[128];
			std::snprintf(message, sizeof message, "Race needs %u free driver slots; %u available.", entrants - 1, free);
			CornerMessage(message);
			return;
		}
		if (Distance(anchor, s_track.gates[0].p) > 7000) {
			//load the grid through race travel before spawning the field in distant cells
			StartRequest request = s_start;
			request.playerBase = playerBase;
			request.laps = s_requestedLaps;
			if (!RaceTravel::Begin(s_courseIndex, request)) CornerMessage("Could not travel to the starting grid. Check new_vegas_drivables.log.");
			else ConfigMenu::Close();
			return;
		}
		s_raceObstacles = s_start.setup ? s_start.obstacles : kind != Cars ? 0
																		   : s_obstacleLevel;
		s_raceRaiders = s_start.setup ? s_start.raiders : kind != Cars ? 0
																	   : s_raiderLevel;
		s_raceJumps = kind == Horses;
		if (!ApplyCourse()) {
			CornerMessage("Race hazards unavailable. Check new_vegas_drivables.log.");
			return;
		}
		if (s_loadRoad && !RaceRoad::Begin(s_world, s_track)) {
			CornerMessage("Race corridor unavailable. Check new_vegas_drivables.log.");
			return;
		}
		ConfigMenu::Close();
		s_resultsOpen = s_resultsOffered = false;
		s_results = {};
		s_finishInput = {};
		s_finishRequest = RaceFinish::None;
		ConfigMenu::SetRaceResults(s_results, false);
		RacePodium::Release();
		s_speechPoll = s_speechAfter = 0;
		s_speechVehicle = s_speechTopic = 0;
		for (unsigned i = 1; i < s_entrants; ++i) RetireCar(s_racers[i]);
		if (s_racers[0].owned && s_racers[0].vehicle != own) RetireCar(s_racers[0]);
		s_entrants = entrants;
		s_raceRoad = s_loadRoad;
		s_foreignCount = 0;
		s_foreignOverflow = false;
		s_trafficPoll = 0;
		for (auto& r : s_racers) r = Racer();
		s_navigationOwner = s_navigationAfter = s_navigationCasts = 0;
		s_navigationMicros = s_navigationCredit = 0;
		s_kickRequested = false;
		s_kickSide = 0;
		s_kickPoll = 0;
		++s_kickGeneration;
		s_kickEffectCount = 0;
		HideGraphic(s_gate);
		HideGraphic(s_flash);
		s_gateIndex = ~0u;
		s_rng = (std::uint32_t)GetTickCount() ^ pc->refID ^ (std::uint32_t)std::time(nullptr);
		if (!s_rng) s_rng = 1;
		s_laps = s_requestedLaps ? s_requestedLaps : RouteDefaults() ? s_defaultLaps
																	 : s_settingLaps;
		s_phase = Preparing;
		s_time = s_phaseTime = s_hudTime = 0;
		s_notice[0] = 0;
		RacePresentation::Reset();
		RaceGridRevs::Reset();
		RaceAudio::Start();
		RaceAnnouncer::Reset();
		s_playerDoneTime = -1;
		ClearDraft();
		s_hoverReports = 0;
		s_hoverReportWait = 0;
		s_hoverPoll = 0;
		for (auto& label : s_hoverLabels) label = {};
		RaceWeapons::Set(s_world, s_drivers, s_entrants - 1);
		for (unsigned i = 0; i < s_entrants; ++i) {
			Racer& r = s_racers[i];
			r = Racer();
			r.brain.personality = RaceContactPolicy::Competitor(Roll(s_rng));
			r.rival = i == 1;
			if (r.rival) r.brain.personality = {1, 1, 1, 1};
			r.base = i ? s_start.count ? s_start.vehicles[(i - 1) % s_start.count] : pool[Next(s_rng) % poolCount] : playerBase;
			if (i) r.driverBase = s_drivers[i - 1];
			unsigned slot = (i + s_entrants - 1) % s_entrants;
			float row = kartCourse ? RepconnArenaRace::kGridRow : grid == Bicycles ? 350.0f
				: grid == Horses                                                   ? 420.0f
				: buggyCourse                                                      ? 650.0f
																				   : 1200.0f;
			float distance = (kartCourse ? -RepconnArenaRace::kGridBack : grid == Bicycles ? -500.0f
									 : grid == Horses                                      ? -600.0f
									 : buggyCourse                                         ? -650.0f
																						   : -1800.0f)
				- row * (slot / 2);
			float lane = kartCourse ? RepconnArenaRace::kGridLane : grid == Bicycles ? 110.0f
				: grid == Horses                                                     ? 140.0f
				: buggyCourse                                                        ? 150.0f
																					 : 360.0f;
			float lateral = slot % 2 ? lane : -lane;
			if (own && !stageOwn && i) {
				Sample origin = Project(s_track, anchor, 0);
				distance = origin.distance - row * (1 + (i - 1) / 2);
				float ownLane = kartCourse ? RepconnArenaRace::kGridLane : grid == Bicycles ? 110.0f
					: grid == Horses                                                        ? 140.0f
					: buggyCourse                                                           ? 150.0f
																							: 350.0f;
				lateral = i % 2 ? -ownLane : ownLane;
			}
			Sample sample = At(s_track, distance);
			r.car.p = sample.p + Point{sample.forward.y, -sample.forward.x, 0} * lateral + Point{0, 0, 12};
			r.car.heading = std::atan2(sample.forward.x, sample.forward.y);
			r.car.distance = r.progress.distance = distance;
			r.car.lateral = lateral;
			if (const Config* c = ProfileForForm(r.base)) ConfigureCar(r.car, *c, r.rival ? s_rivalCornerPercent : s_aiCornerPercent);
			strcpy_s(r.name, i ? s_driverNames[i - 1] : "You");
			if (!i && own) {
				r.vehicle = own;
				r.base = Ref(own)->baseForm->refID;
				r.mounted = r.boarded = true;
				if (!stageOwn) {
					r.positioned = true;
					ReadCar(r);
					r.progress.distance = Project(s_track, r.car.p, 0).distance;
				}
			} else if (!Spawn(r)) {
				Stop("Race cancelled: a vehicle could not spawn.");
				return;
			}
			if (i || !own) {
				const Config* c = ProfileForForm(r.base);
				if (c && c->fuelOn) {
					//normal race servicing stays blocked
					Persist(r.vehicle, *c).fuel = r.fuel = c->fuelCap;
					Log("race: %s car %08X fuel %.1f", r.name, r.vehicle, r.fuel);
				}
			}
			TESForm* base = LookupForm(r.base);
			const char* carName = base ? FormFullName(base) : nullptr;
			strncpy_s(r.carName, carName && *carName ? carName : "Race car", _TRUNCATE);
			r.previous = r.car.p;
			Log("race: entrant %u %s base %08X aggression %.2f bravery %.2f skill %.2f composure %.2f%s",
				i, r.name, r.base, r.brain.personality.aggression, r.brain.personality.bravery, r.brain.personality.skill, r.brain.personality.composure,
				r.rival ? " rival" : "");
			if (i && r.car.cycle && !r.car.mount) Log("race cycle: %s pedal %.2f cadence %.2f", r.name,
				CycleEffort(r.brain.personality), 1 + (CycleEffort(r.brain.personality) - 1) * .5f);
			if (r.car.mount)
				if (const Config* c = ProfileForForm(r.base)) {
					MountScales s = MountScalesFor(r.car, *c);
					Log("race mount: %s top %.1f gallop %.1f trot %.1f sprint x%.2f", r.name, c->topSpeed, r.car.topSpeed * kUnits, c->mountRunAnimSpeed, s.sprint);
				}
		}
		Log("race: catch-up pace max %.0f%%, car gap %.0f-%.0fm cycle gap %.0f-%.0fm, %.0fs in/%.0fs out, after %.0fs",
			kCatchupMax * 100, kCatchupStartGapM, kCatchupFullGapM, kCycleCatchupStartGapM, kCycleCatchupFullGapM, kCatchupBuildSeconds, kCatchupReleaseSeconds, kCatchupDelaySeconds);
	}
	static bool SettingsPath(char* path)
	{
		if (!GetModuleFileNameA(nullptr, path, MAX_PATH)) return false;
		char* slash = strrchr(path, '\\');
		if (!slash) return false;
		*slash = 0;
		strcat_s(path, MAX_PATH, "\\Data\\config\\DrivablesRacing.ini");
		return true;
	}
	bool GetSettings(RaceSettings::Values& values)
	{
		char path[MAX_PATH] = {};
		if (!SettingsPath(path)) return false;
		for (unsigned i = 0; i < RaceSettings::Count; ++i) {
			const auto& def = RaceSettings::kDefinitions[i];
			values.value[i] = RaceSettings::Normalize(i, GetPrivateProfileIntA("Race", def.key, def.initial, path));
		}
		return true;
	}
	bool SaveSettings(const RaceSettings::Values& values)
	{
		if (!RaceSettings::Valid(values)) return false;
		char path[MAX_PATH] = {}, temporary[MAX_PATH] = {};
		if (!SettingsPath(path)) return false;
		strcpy_s(temporary, path);
		strcat_s(temporary, ".tmp");
		if (!DeleteFileA(temporary) && GetLastError() != ERROR_FILE_NOT_FOUND) {
			Log("race: cannot clear settings temp error %u", GetLastError());
			return false;
		}
		if (!CopyFileA(path, temporary, FALSE) && GetLastError() != ERROR_FILE_NOT_FOUND) {
			Log("race: cannot stage settings error %u", GetLastError());
			return false;
		}
		for (unsigned i = 0; i < RaceSettings::Count; ++i) {
			char value[16];
			std::snprintf(value, sizeof value, "%u", values.value[i]);
			if (!WritePrivateProfileStringA("Race", RaceSettings::kDefinitions[i].key, value, temporary)) {
				Log("race: cannot write settings %s error %u", RaceSettings::kDefinitions[i].key, GetLastError());
				DeleteFileA(temporary);
				return false;
			}
		}
		WritePrivateProfileStringA(nullptr, nullptr, nullptr, temporary);
		if (!MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
			Log("race: cannot replace settings error %u", GetLastError());
			DeleteFileA(temporary);
			return false;
		}
		WritePrivateProfileStringA(nullptr, nullptr, nullptr, path);
		ReloadSettings();
		return true;
	}
	void ReloadSettings()
	{
		char path[MAX_PATH] = {};
		if (!SettingsPath(path)) return;
		s_opponents = (std::max)(1u, (std::min)(kEntrants - 1, GetPrivateProfileIntA("Race", "iOpponents", kEntrants - 1, path)));
		s_settingLaps = (std::max)(1u, (std::min)(10u, GetPrivateProfileIntA("Race", "iLaps", 2, path)));
		s_loadRoad = GetPrivateProfileIntA("Race", "bLoadDistantRoad", 1, path) != 0;
		s_catchup = GetPrivateProfileIntA("Race", "bLightCatchup", 1, path) != 0;
		s_slipstream = GetPrivateProfileIntA("Race", "bSlipstream", 1, path) != 0;
		s_checkpointBeep = GetPrivateProfileIntA("Race", "bCheckpointBeep", 1, path) != 0;
		s_aiCornerPercent = (std::max)(50u, (std::min)(200u, GetPrivateProfileIntA("Race", "iAiCornerPercent", 115, path)));
		s_rivalCornerPercent = (std::max)(50u, (std::min)(200u, GetPrivateProfileIntA("Race", "iRivalCornerPercent", 125, path)));
		s_obstacleLevel = (std::min)(kMaxCourseLevel, GetPrivateProfileIntA("Race", "iObstacles", 2, path));
		s_raiderLevel = (std::min)(kMaxCourseLevel, GetPrivateProfileIntA("Race", "iRaiders", 2, path));
		RaceAudio::ReloadSettings(path);
		RaceCrowd::ReloadSettings(path);
		Dynamite::ReloadSettings(path);
		RaceAnnouncer::ReloadSettings(path);
		s_playerCar = GetPrivateProfileIntA("Race", "iPlayerCar", kDefaultPlayerCar, path);
		if (s_playerCar >= kPlayerCarCount) s_playerCar = kDefaultPlayerCar;
		s_settingsLoaded = true;
		s_hudTime = 0;
		Log("race: settings opponents %u laps %u road %u catch-up %u player car %u (%s)%s", s_opponents, s_settingLaps, s_loadRoad, s_catchup,
			s_playerCar, kPlayerCars[s_playerCar].name, Active() ? "; car/field/laps/road apply next race" : "");
		Log("race: slipstream %u checkpoint beep %u ai corner %u%% rival corner %u%%", s_slipstream, s_checkpointBeep, s_aiCornerPercent, s_rivalCornerPercent);
		Log("race navigation: casts %u credit %.0f/%.0f",
			kNavigationCastBudget, kNavigationMicroBudget, kNavigationMicroCeiling);
		if (Active()) CornerMessage("Race settings saved. Catch-up, slipstream and sounds apply now; car, field, laps, hazards and road loading apply next race.");
	}
	bool QueueStart(unsigned laps)
	{
		StartRequest request;
		request.laps = laps;
		return QueueSetup(request);
	}
	bool QueueSetup(const StartRequest& request)
	{
		if (request.laps > 10 || request.count > 16 || (request.setup && (!request.opponents || request.opponents > 7 || request.obstacles > 3 || request.raiders > 3))) return false;
		if (request.playerBase && VehicleForBase(request.playerBase) == InvalidVehicle) return false;
		if (request.hour >= RaceConditions::HourCount) return false;
		for (unsigned i = 0; i < request.count; ++i)
			if (VehicleForBase(request.vehicles[i]) == InvalidVehicle) return false;
		std::lock_guard<std::mutex> lock(s_requestMutex);
		s_queuedStart = request;
		InterlockedExchange(&s_request, (LONG)request.laps + 1);
		return true;
	}
	void QueueEnd()
	{
		std::lock_guard<std::mutex> lock(s_requestMutex);
		s_queuedStart = {};
		InterlockedExchange(&s_request, -1);
	}
	unsigned GetVehiclePool(unsigned* bases, unsigned capacity, VehicleKind kind)
	{
		unsigned count = 0;
		for (unsigned i = 0; i < s_vehicleCount && count < capacity; ++i)
			if (VehicleForBase(s_vehicles[i]) == kind) bases[count++] = s_vehicles[i];
		if (count) return count;
		ConfigMenu::VehicleProfile profile;
		for (unsigned i = 0; i < ConfigMenu::GetProfileCount() && count < capacity; ++i)
			if (ConfigMenu::GetProfile(i, profile) && VehicleForBase(profile.formID) == kind) bases[count++] = profile.formID;
		return count;
	}
	bool CanOpenSetup() { return s_loaded && s_courseIndex < kCourseCount && InWorld() && !Active(); }
	bool GetLiveStatus(LiveStatus& out)
	{
		out = {};
		if (!Active() || s_courseIndex >= kCourseCount) return false;
		const Racer& player = s_racers[0];
		unsigned place = 1;
		for (unsigned i = 1; i < s_entrants; ++i)
			if (Score(s_track, s_racers[i].progress) > Score(s_track, player.progress)) ++place;
		out.course = kCourses[s_courseIndex].name;
		out.place = place;
		out.entrants = s_entrants;
		out.lap = (std::min)(player.progress.laps + 1, s_laps);
		out.laps = s_laps;
		out.time = s_time;
		out.finished = player.progress.finished;
		out.dnf = player.progress.dnf;
		return true;
	}
	unsigned LiveStandings(StandingRow* out, unsigned capacity)
	{
		if ((s_phase != Countdown && s_phase != Running) || !s_hudVisible || s_resultsOpen || !InWorld()) return 0;
		unsigned order[kEntrants];
		for (unsigned i = 0; i < s_entrants; ++i) order[i] = i;
		std::sort(order, order + s_entrants, [](unsigned a, unsigned b) {
			double x = Score(s_track, s_racers[a].progress), y = Score(s_track, s_racers[b].progress);
			return x == y ? a < b : x > y;
		});
		//gaps run to the best car still on the course, a finish score is a time and not a distance
		double lead = -1e30;
		for (unsigned i = 0; i < s_entrants; ++i)
			if (!s_racers[i].progress.finished && !s_racers[i].progress.dnf) lead = (std::max)(lead, Score(s_track, s_racers[i].progress));
		unsigned count = (std::min)(s_entrants, capacity);
		for (unsigned i = 0; i < count; ++i) {
			const Racer& r = s_racers[order[i]];
			StandingRow& row = out[i];
			row = StandingRow();
			row.racer = order[i];
			row.player = order[i] == 0;
			row.finished = r.progress.finished;
			row.dnf = r.progress.dnf;
			strncpy_s(row.name, r.name, _TRUNCATE);
			if (!row.finished && !row.dnf) {
				double behind = lead - Score(s_track, r.progress);
				row.lapsDown = s_track.length > 0 && behind >= s_track.length ? (unsigned)(behind / s_track.length) : 0;
				row.gapMetres = (float)(behind / kUnits);
			}
		}
		return count;
	}
	bool CurrentRequest(StartRequest& out, bool& loan)
	{
		if (!Active() || !s_racers[0].base) return false;
		out = s_start;
		out.laps = s_laps;
		out.playerBase = s_racers[0].base;
		loan = s_racers[0].owned;
		return true;
	}
	unsigned CourseCount() { return kCourseCount; }
	bool CourseAt(unsigned index, CourseInfo& out)
	{
		if (index >= kCourseCount) return false;
		const auto& c = kCourses[index];
		out = {c.plugin, c.route, c.name, c.world, c.kind, c.routeDefaults};
		return true;
	}
	unsigned CourseWorld(unsigned index) { return index < kCourseCount ? Resolve(kCourses[index].plugin, kCourses[index].world) : 0; }
	bool CourseIsBuggy(unsigned index) { return index == kIvanpahBuggyCourse; }
	bool CourseIsKart(unsigned index) { return index < kCourseCount && kCourses[index].world == RepconnArenaRace::kWorld; }
	unsigned CourseHome(unsigned index) { return index < kCourseCount ? Resolve("FalloutNV.esm", kCourses[index].home) : 0; }
	unsigned CurrentCourse() { return s_courseIndex; }
	unsigned ResolveForm(const char* mod, unsigned low) { return Resolve(mod, low); }
	unsigned LoanCar()
	{
		if (!s_settingsLoaded) ReloadSettings();
		return LoanCarBase();
	}
	void SettingsDefaults(unsigned& laps, unsigned& opponents, unsigned& obstacles, unsigned& raiders)
	{
		if (!s_settingsLoaded) ReloadSettings();
		laps = s_settingLaps;
		opponents = s_opponents;
		obstacles = s_obstacleLevel;
		raiders = s_raiderLevel;
	}
	bool GetStartDefaults(StartRequest& request)
	{
		if (!CanOpenSetup()) return false;
		request = {};
		request.setup = true;
		request.world = s_world;
		bool buggyCourse = s_courseIndex == kIvanpahBuggyCourse;
		request.playerBase = GetPlayerVehicle() ? ConfigMenu::GetRiddenProfile() : RouteDefaults() ? s_playerVehicle
																								   : LoanCarBase();
		request.opponents = buggyCourse ? 3 : s_opponents;
		request.laps = RouteDefaults() ? s_defaultLaps : s_settingLaps;
		bool clear = VehicleForBase(request.playerBase) != Cars;
		request.obstacles = clear || buggyCourse ? 0 : s_obstacleLevel;
		request.raiders = clear || buggyCourse ? 0 : s_raiderLevel;
		if (buggyCourse) {
			request.count = 1;
			request.vehicles[0] = s_playerVehicle;
		}
		if (CourseIsKart(s_courseIndex)) return RepconnArenaRace::Defaults(request, Resolve);
		return true;
	}
	bool Active() { return s_phase == Preparing || s_phase == Countdown || s_phase == Running; }
	bool PassesActors(UInt32 vehicle)
	{
		if (!vehicle || !Active()) return false;
		for (unsigned i = 0; i < s_entrants; ++i)
			if (s_racers[i].vehicle == vehicle) return VehicleForBase(s_racers[i].base) == Cars;
		return false;
	}
	const Track* LoadedCourse() { return s_loaded && InWorld() ? &s_track : nullptr; }
	unsigned RacerPositions(Point* out, unsigned capacity)
	{
		unsigned count = 0;
		if (!Active()) return 0;
		for (unsigned i = 0; i < kEntrants && count < capacity; ++i)
			if (s_racers[i].vehicle && Finite(s_racers[i].car.p)) out[count++] = s_racers[i].car.p;
		return count;
	}
	bool LeaderPosition(Point& out)
	{
		if (s_phase != Running) return false;
		int best = -1;
		double score = 0;
		for (unsigned i = 0; i < s_entrants; ++i) {
			const Racer& r = s_racers[i];
			if (!r.vehicle || r.progress.finished || r.progress.dnf || !Finite(r.car.p)) continue;
			double x = Score(s_track, r.progress);
			if (best < 0 || x > score) {
				best = (int)i;
				score = x;
			}
		}
		if (best < 0) return false;
		out = s_racers[best].car.p;
		return true;
	}
	bool FlybyView(NiVector3& position, NiVector3& target, float& weight)
	{
		return s_phase == Preparing && RacePresentation::FlybyView(position, target, weight);
	}
	bool MayUse(UInt32 vehicle, UInt32 actor)
	{
		if (!Active()) return true;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (pc && actor == pc->refID) return vehicle && vehicle == s_racers[0].vehicle
			&& (!s_racers[0].knockedOff || (s_racers[0].remountWait <= 0 && !PlayerPushPending() && !pc->GetHasKnockedState()));
		for (unsigned i = 0; i < s_entrants; ++i) {
			const auto& r = s_racers[i];
			if (vehicle && vehicle == r.vehicle) return actor && actor == r.driver;
			if (actor && actor == r.driver) return vehicle && vehicle == r.vehicle;
		}
		return true;
	}
	bool ServiceBlocked(UInt32 vehicle)
	{
		if (Active() && vehicle)
			for (unsigned i = 0; i < s_entrants; ++i) {
				const auto& r = s_racers[i];
				if (r.vehicle == vehicle) return !r.progress.finished && !r.progress.dnf;
			}
		return false;
	}
	static void LogCycleObstruction(const Racer& r, TESObjectREFR* ref)
	{
		if (!r.car.cycle || std::fabs(r.car.speed) > .3f || !r.mounted || r.progress.dnf) return;
		FlightQuery::Params params;
		params.excludeRefID[0] = r.driver;
		for (float direction : {1.0f, -1.0f}) {
			FlightShell::CastRequest request;
			request.startPos = {ref->position.x, ref->position.y, ref->position.z};
			request.endPos = request.startPos;
			request.endPos.x += std::sin(r.car.heading) * 120 * direction;
			request.endPos.y += std::cos(r.car.heading) * 120 * direction;
			FlightShell::CastResult result;
			bool valid = FlightQuery::Execute(ref, request, result, params);
			Log("race obstruction: %08X direction %.0f valid %u hit %u fraction %.3f normal %.2f/%.2f/%.2f traffic %08X fraction %.3f overlap %u rejects %X us %.0f",
				r.vehicle, direction, valid, result.hasObstruction, result.obstructionFraction,
				result.obstructionNormal.x, result.obstructionNormal.y, result.obstructionNormal.z,
				result.trafficRefID, result.trafficFraction, result.startOverlap, result.rejectMask, result.queryMicros);
		}
	}
	void LogPhysics()
	{
		if (!Active() || !RaceRoad::Active()) return;
		TESForm* form = LookupForm(s_world);
		if (!form || form->typeID != kFormType_TESWorldSpace) return;
		TESWorldSpace* world = (TESWorldSpace*)form;
		TES* tes = TES::GetSingleton();
		GridCellArray* grid = tes ? tes->gridCellArray : nullptr;
		Log("race physics: time %.2f phase %u world %08X grid (%d,%d) size %u",
			s_time, (unsigned)s_phase, s_world, grid ? grid->worldXY.x : 0,
			grid ? grid->worldXY.y : 0, grid ? grid->gridSize : 0);
		for (unsigned i = 0; i < s_entrants; ++i) {
			Racer& r = s_racers[i];
			TESObjectREFR* ref = Ref(r.vehicle);
			if (!ref) continue;
			Point p = Position(ref);
			if (!Finite(p)) continue;
			Log("race grip: car %u wetness %.2f plans grip %.2f corner %.2f braking %.2f speed %.2f", i, RoadWetness::g_amount,
				r.car.grip, r.car.cornerAcceleration, r.car.braking, r.car.speed);
			TESObjectCELL* cell = world->GetCellAtPos(_mm_set_ps(0, p.z, p.y, p.x));
			UInt8* wrapper = nullptr;
			NiAVObject* root = nullptr;
			hkpRigidBody* body = (hkpRigidBody*)HkResolveBody(ref, &wrapper, &root);
			Log("race physics: car %u %08X pos %.1f/%.1f/%.1f parent %08X cell %08X stage %u land %p render %p root %p motion %d route %.0f lap %u finished %u dnf %u",
				i, r.vehicle, p.x, p.y, p.z, ref->parentCell ? ref->parentCell->refID : 0,
				cell ? cell->refID : 0, cell ? (unsigned)cell->loadingStage : 0,
				cell ? (void*)cell->land : nullptr, cell ? (void*)cell->renderData : nullptr,
				(void*)root, body ? (int)body->motion.type : -1, r.progress.distance,
				r.progress.laps, (unsigned)r.progress.finished, (unsigned)r.progress.dnf);
			const auto* bank = SessionForVehicle(r.vehicle);
			Log("race control: car %u mounted %u knocked %u remount %.1f remote %u road %.1f speed %.2f lateral %.1f target %.1f tactic %u rival %08X backing %u path %.0f command %.2f/%.2f/%.2f/%.2f input %.2f/%.2f/%.2f/%.2f wheel %.3f age %.2f driving %u active %u mount %u engine %u",
				i, r.mounted, r.knockedOff, r.remountWait, r.remote, r.roadSpeed, r.car.speed, r.car.lateral,
				r.brain.laneTarget, (unsigned)r.brain.tactic, r.brain.rival, r.brain.backing, r.brain.pathRoom,
				r.command.throttle, r.command.brake, r.command.reverse, r.command.steer,
				bank ? bank->actions.throttle : 0, bank ? bank->actions.brake : 0, bank ? bank->actions.reverse : 0,
				bank ? bank->actions.steer : 0, bank ? bank->dynamics.patch[0].steer : 0,
				r.controlTime >= 0 ? s_time - r.controlTime : -1, bank ? bank->driving : 0, bank ? bank->driveActive : 0,
				bank ? bank->transition.phase : 0, bank ? bank->engineDemand.running : 0);
			Log("race decision: car %u blocker %u/%08X heading %.3f top %.2f braking %.2f pedalling %.2f foreign %u overflow %u axle %.1f park %u acceleration %.2f actual %.2f",
				i, (unsigned)r.brain.pathStop, r.brain.pathBlocker, r.car.heading, r.car.topSpeed,
				r.brakeTime, r.pedalTime, s_foreignCount, s_foreignOverflow,
				bank ? bank->dynamics.axleTorque : 0, bank ? bank->dynamics.parkingBrake : 0,
				bank ? bank->dynamics.accelerationLong : 0, bank ? bank->trueHorizMS : 0);
			r.brakeTime = r.pedalTime = 0;
			if (r.car.cycle && !r.car.mount) Log("race effort: car %u target %.2f hold %.2f sprint %u reserve %.1f burst %.2f rest %.2f catchup %.3f",
				i, r.brain.pedalTarget, r.brain.pedal, r.energy.active, r.energy.reserve, r.energy.burst, r.energy.rest, r.brain.catchup);
			Log("race escape: car %u stuck %.2f reverse %.0f/%.0f station %.0f lane %.1f until %.0f body %.1f/%.1f pose %.3f/%.3f/%.3f",
				i, r.brain.stuck, r.brain.backTravel, r.brain.backMinimum, r.brain.backStart - r.car.distance,
				r.brain.escapeLane, r.brain.escapeUntil, r.car.halfWidth, r.car.halfLength,
				ref->rotation.x, ref->rotation.y, ref->rotation.z);
			LogCycleObstruction(r, ref);
			if (!r.car.cycle) {
				Log("race navigation: car %u mode %u ready %u up %.3f priority %08X stuck %.2f reverse %.0f room %.0f requested %.0f pace %.1f lead %.1f deviation %.1f blocker %u/%08X proven %u shove %08X progress %.0f stalled %.2f plans %u choices %u casts %u us %.0f hound %u target %.1f corner %.1f rack %.2f boost %u",
					i, (unsigned)r.navigation.mode, NavigationReady(bank), bank ? bank->hkFrame.upDot : 0, r.escapeLease.owner,
					r.navigation.stuck, r.navigation.reverseTravel, r.navigation.room, r.navigation.requested,
					r.navigation.pace, r.navigation.lead, r.navigation.deviation,
					(unsigned)r.navigation.hit.stop, r.navigation.hit.id, r.navigation.hit.complete,
					r.navigation.pushID, r.navigation.pushTravel, r.navigation.pushStill,
					r.navigation.plans, r.navigation.choices, r.escapeCasts, r.escapeQueryMicros, r.navigation.hound,
					r.navigation.target, (std::min)(r.navigation.corner, 999.0f), r.car.rack, bank ? bank->actions.boost : 0);
				r.escapeCasts = 0;
				r.escapeQueryMicros = 0;
			}
			if (!body) continue;
			hkpWorld* physics = body->pWorld;
			Log("race physics: car %u body %p world %p velocity hk %.3f/%.3f/%.3f",
				i, (void*)body, (void*)physics, body->motion.linVelocity.x,
				body->motion.linVelocity.y, body->motion.linVelocity.z);
			if (physics) Log("race physics: car %u bounds gu min %.1f/%.1f/%.1f max %.1f/%.1f/%.1f",
				i, physics->vector310.x * kGameUnitsPerHavok, physics->vector310.y * kGameUnitsPerHavok,
				physics->vector310.z * kGameUnitsPerHavok, physics->vector320.x * kGameUnitsPerHavok,
				physics->vector320.y * kGameUnitsPerHavok, physics->vector320.z * kGameUnitsPerHavok);
		}
	}
	static bool KeepRoadVehicle(const Racer& r)
	{
		if (!Active() || !RaceRoad::Active()) return false;
		if (!r.vehicle || r.remote || r.progress.dnf || !r.mounted) return false;
		TESObjectREFR* veh = Ref(r.vehicle);
		if (!veh || !veh->GetRefNiNode()) return false;
		Point p = Position(veh);
		TESForm* form = LookupForm(s_world);
		if (!Finite(p) || !form || form->typeID != kFormType_TESWorldSpace) return false;
		if (!veh->parentCell || veh->parentCell->worldSpace != (TESWorldSpace*)form) return false;
		TESObjectCELL* cell = ((TESWorldSpace*)form)->GetCellAtPos(_mm_set_ps(0, p.z, p.y, p.x));
		if (!cell || !cell->IsAttached()) return false;
		Sample road = Project(s_track, p, r.progress.distance);
		return road.error < 2000 && std::fabs(p.z - road.p.z) < 768;
	}
	static void LogPlayerBoundary(RoadCorrection correction)
	{
		Racer& r = s_racers[0];
		unsigned bit = 1u << (unsigned)correction;
		if (r.boundaryLogged & bit) return;
		TESObjectREFR* veh = Ref(r.vehicle);
		if (!veh) return;
		r.boundaryLogged |= bit;
		const char* action = correction == RoadCorrection::RiderRecovery ? "rider recovery"
			: correction == RoadCorrection::BodyRecovery                 ? "body recovery"
																		 : "velocity reflection";
		Log("race boundary: player %s held at %.2f car %08X pos %.1f/%.1f/%.1f route %.0f",
			action, s_time, r.vehicle, veh->position.x, veh->position.y, veh->position.z, r.progress.distance);
	}
	bool KeepRoadActor(Actor* actor)
	{
		if (!actor || !RaceRoad::Active()) return false;
		if (actor == PlayerCharacter::GetSingleton()) {
			if (!s_entrants || !s_playerSession.driving || !s_playerSession.driveActive
				|| s_playerSession.vehRefID != s_racers[0].vehicle
				|| !KeepRoadVehicle(s_racers[0])) return false;
			RaceRoad::BoundaryHeld(0);
			LogPlayerBoundary(RoadCorrection::RiderRecovery);
			return true;
		}
		for (unsigned i = 0; i < s_entrants; ++i) {
			const Racer& r = s_racers[i];
			//a mount is the vehicle actor itself, its driver rides it like a hull
			bool horse = r.car.mount && r.vehicle && actor->refID == r.vehicle;
			if (!horse && (!i || actor->refID != r.driver)) continue;
			VehicleSessionState* bank = SessionForVehicle(r.vehicle);
			if (!bank || !bank->driving || !bank->driveActive || !KeepRoadVehicle(r)
				|| (i ? !IsAiBank(bank) || bank->aiNpc.RefID() != r.driver : bank != &s_playerSession)) return false;
			RaceRoad::BoundaryHeld(0);
			return true;
		}
		return false;
	}
	bool KeepRoadBody(bhkRigidBody* body, RoadCorrection correction)
	{
		if (!body || !RaceRoad::Active()) return false;
		for (unsigned i = 0; i < s_entrants; ++i) {
			const Racer& r = s_racers[i];
			VehicleSessionState* bank = SessionForVehicle(r.vehicle);
			if (!bank || (i ? !IsAiBank(bank) : bank != &s_playerSession)
				|| !bank->driving || !bank->driveActive || bank->hkWorldObj != (UInt8*)body) continue;
			if (!KeepRoadVehicle(r)) return false;
			if (!i) LogPlayerBoundary(correction);
			return true;
		}
		return false;
	}
	bool Activate(TESObjectREFR* target, TESObjectREFR* activator)
	{
		if (!s_loaded || !target || !target->baseForm || target->baseForm->refID != s_forms[3]) return false;
		if (activator == PlayerCharacter::GetSingleton()) {
			if (Active()) QueueEnd();
			else ConfigMenu::RequestRaceSetup();
		}
		return true;
	}
	bool Hold(UInt32 vehicle)
	{
		if (s_phase != Preparing && s_phase != Countdown) return false;
		for (const auto& r : s_racers)
			if (r.vehicle == vehicle && vehicle) return true;
		return false;
	}
	float GridRev(UInt32 vehicle, float throttle)
	{
		for (unsigned i = 0; i < s_entrants && vehicle; ++i)
			if (s_racers[i].vehicle == vehicle) return i ? RaceGridRevs::Throttle(i) : throttle;
		return 0;
	}
	float DragScale(UInt32 vehicle)
	{
		if (s_phase != Running || !s_slipstream || !vehicle) return 1;
		for (unsigned i = 0; i < s_entrants; ++i) {
			const Racer& r = s_racers[i];
			if (r.vehicle != vehicle || s_drafts[i].vehicle != vehicle) continue;
			if (!r.car.allowDraft || r.car.cycle || !r.car.present || r.remote || r.returning || r.progress.dnf || r.progress.finished) return 1;
			return 1 - kDraftDragReduction * Clamp(r.car.draft, 0, 1);
		}
		return 1;
	}
	float PedalEffortScale(UInt32 vehicle, float& catchup)
	{
		catchup = 0;
		if (!vehicle || s_phase != Running) return 1;
		for (unsigned i = 1; i < s_entrants; ++i) {
			const Racer& r = s_racers[i];
			if (r.vehicle == vehicle && r.car.cycle && !r.car.mount && !r.progress.dnf && !r.progress.finished) {
				if (s_catchup && !r.knockedOff) catchup = r.brain.catchup;
				return CycleEffort(r.brain.personality);
			}
		}
		return 1;
	}

	static bool CycleFinish(const Racer& r)
	{
		return r.progress.started && r.progress.laps + 1 >= s_laps
			&& s_track.length - Wrap(r.car.distance, s_track.length) < 7000;
	}
	static bool WantsCycleSprint(const Racer& r)
	{
		if (s_phase != Running || !r.car.cycle || r.car.mount || r.knockedOff || r.progress.dnf || r.progress.finished) return false;
		bool finish = CycleFinish(r);
		if (!RaceCycle::CanSprint(r.energy, r.brain.personality, finish)) return false;
		return r.energy.burst > 0 || finish || s_time > 3;
	}
	bool StepCycleSprint(UInt32 vehicle, float dt, bool permitted, bool requested, bool& boost)
	{
		for (unsigned i = 1; i < s_entrants; ++i) {
			Racer& r = s_racers[i];
			if (!vehicle || r.vehicle != vehicle || !r.car.cycle || r.car.mount || s_phase != Running) continue;
			boost = RaceCycle::StepEnergy(r.energy, r.brain.personality, dt,
				permitted && !r.knockedOff && !r.progress.dnf && !r.progress.finished, requested, CycleFinish(r));
			return true;
		}
		return false;
	}

	static void UpdateDraft(float dt)
	{
		if (s_phase != Running || !s_slipstream) {
			ClearDraft();
			return;
		}
		Car field[kEntrants];
		for (unsigned i = 0; i < s_entrants; ++i) {
			Racer& r = s_racers[i];
			VehicleSessionState* bank = r.vehicle ? SessionForVehicle(r.vehicle) : nullptr;
			field[i] = r.car;
			field[i].present = r.car.allowDraft && !r.car.cycle && r.car.present && r.mounted && !r.remote && !r.returning
				&& !r.progress.dnf && !r.progress.finished && bank && bank->driving && bank->driveActive
				&& bank->engineDemand.running && !bank->airborne && !bank->transition.phase;
			if (s_drafts[i].vehicle != r.vehicle || !field[i].present) {
				s_drafts[i] = {};
				r.car.draft = 0;
				if (field[i].present) {
					s_drafts[i].vehicle = r.vehicle;
					s_draftPoll = 0;
				}
			}
		}
		s_draftPoll -= Clamp(dt, 0, .1f);
		if (s_draftPoll <= 0) {
			s_draftPoll = .1f;
			for (unsigned i = 0; i < s_entrants; ++i) {
				DraftSlot& draft = s_drafts[i];
				draft.wanted = 0;
				draft.leader = 0;
				if (!field[i].present) continue;
				unsigned best = kEntrants;
				float strength = 0;
				for (unsigned j = 0; j < s_entrants; ++j)
					if (j != i) {
						float candidate = DraftStrength(field[i], field[j], s_track.length);
						if (candidate > strength) {
							strength = candidate;
							best = j;
						}
					}
				if (best == kEntrants) continue;
				TESObjectREFR* vehicle = Ref(s_racers[i].vehicle);
				if (!vehicle || !vehicle->GetRefNiNode()) continue;
				Point from = field[i].p + Point{0, 0, 120}, to = field[best].p + Point{0, 0, 120};
				float fraction = 1;
				bool complete = false;
				TESObjectREFR* owner = nullptr;
				bool hit = ProbeRay(from.x, from.y, from.z, to.x, to.y, to.z, VehicleFilterInfo(vehicle, 37),
					&fraction, nullptr, &owner, nullptr, nullptr, nullptr, false, &complete);
				UInt32 blocker = owner ? owner->refID : 0;
				const Racer& leader = s_racers[best];
				if (complete && (!hit || blocker == leader.vehicle || blocker == leader.driver)) {
					draft.wanted = strength;
					draft.leader = leader.vehicle;
				}
			}
		}
		for (unsigned i = 0; i < s_entrants; ++i)
			s_racers[i].car.draft = DraftAmount(s_racers[i].car.draft, s_drafts[i].wanted, dt);
	}
	static void DraftHud(bool playing)
	{
		HUDMainMenu* hud = HUDMainMenu::Get();
		Tile* tile = hud && hud->tile ? TileChild(hud->tile, "drvRaceDraft") : nullptr;
		if (!tile) return;
		float amount = playing && s_phase == Running && s_slipstream && !s_racers[0].progress.finished
				&& !s_racers[0].progress.dnf
			? s_racers[0].car.draft
			: 0;
		TileFloat((UInt8*)tile, "_draft", amount);
		TileFloat((UInt8*)tile, "alpha", 255 * Clamp(amount * 3, 0, 1));
		TileFloat((UInt8*)tile, "visible", amount > .01f ? 1.0f : 0.0f);
	}
	void MountFenceControls(UInt32 vehicle, Point position, bool grounded, bool airborne,
		float trotSpeed, float dt, LivingMount::State& motion, LivingMount::Input& command)
	{
		if (s_phase != Running || !vehicle || !s_track.jumpCount || s_cur->vehRefID != vehicle) return;
		unsigned& index = s_cur->livingMountRaceEntrant;
		if (index >= s_entrants || s_racers[index].vehicle != vehicle) {
			index = 0;
			while (index < s_entrants && s_racers[index].vehicle != vehicle) ++index;
			if (index == s_entrants) return;
		}
		Racer& r = s_racers[index];
		if (!r.car.mount || r.remote || r.progress.finished || r.progress.dnf) return;
		auto result = RaceFence::Observe(r.fencePenalty, s_track, position, grounded, airborne,
			r.car.halfLength, r.car.halfWidth, r.car.topSpeed, dt);
		RaceFence::Limit(r.fencePenalty, grounded, trotSpeed, motion, command);
		if (result.missed) {
			RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Fence, index);
			Log("race fence: %s missed %u height %.1f lateral %.1f; trot recovery %.2fs",
				r.name, result.fence, result.height, result.lateral, RaceFence::kRecoverySeconds);
			PlayAttachedVehicleSound("Data\\Sound\\fx\\drivables\\hap_horse\\pain\\", .75f);
			PlayVehicleSound("Data\\Sound\\fx\\fx\\melee\\sledge\\wood\\", .45f);
			if (!index) CornerMessage("Missed fence! Recovering...");
		}
	}
	void RiderControls(UInt32 vehicle, DriveActions& actions, bool kickDown)
	{
		if (vehicle && vehicle == s_racers[0].vehicle) {
			if (s_phase == Running && s_racers[0].car.cycle && !s_racers[0].car.mount && kickDown && !s_kickDown) {
				s_kickRequested = true;
				s_kickSide = actions.steer < -RaceStrike::kSteerSideThreshold ? -1
					: actions.steer > RaceStrike::kSteerSideThreshold         ? 1
																			  : 0;
				bool camera = false;
				if (!s_kickSide) {
					NiVector3 origin, direction;
					camera = CameraAimRay(origin, direction);
					if (camera) s_kickSide = RaceStrike::LookSide(s_racers[0].car.heading, {direction.x, direction.y, direction.z});
				}
				Log("race kick fire: vehicle %08X side %d steer %.2f camera %u", vehicle, s_kickSide, actions.steer, camera);
			}
			s_kickDown = kickDown;
		}
	}
	static Actor* KickRider(unsigned index)
	{
		const Racer& r = s_racers[index];
		if (!r.vehicle || (index && !r.driver) || !r.car.cycle || r.car.mount || !r.car.present || !r.mounted
			|| r.knockedOff || r.remote || r.returning || r.recover || r.progress.dnf || r.progress.finished) return nullptr;
		VehicleSessionState* bank = SessionForVehicle(r.vehicle);
		if (!bank || !bank->driving || !bank->driveActive || !bank->cfg.bicycle
			|| bank->cfg.motorcycle || bank->airborne || bank->transition.phase
			|| (index ? !IsAiBank(bank) || bank->aiNpc.RefID() != r.driver : bank != &s_playerSession)) return nullptr;
		TESObjectREFR* ref = index ? Ref(r.driver) : PlayerCharacter::GetSingleton();
		Actor* actor = ref && ref->IsActor() ? (Actor*)ref : nullptr;
		if (!actor || !actor->GetRefNiNode() || actor->GetDead()
			|| (index ? !CycleAnim::Active(bank->cycleAnim) : !CycleAnim::Active())) return nullptr;
		return actor;
	}
	static void UpdateKicks(float dt)
	{
		s_kickPoll -= dt;
		bool poll = s_kickPoll <= 0;
		if (poll) s_kickPoll = .25f;
		bool ready[kEntrants] = {};
		if (poll || s_kickRequested)
			for (unsigned i = 0; i < s_entrants; ++i) ready[i] = KickRider(i) != nullptr;
		for (unsigned i = 0; i < s_entrants; ++i) {
			Racer& r = s_racers[i];
			RaceStrike::Advance(r.strike, dt);
			if (!i && s_kickRequested && (r.strike.side || r.strike.cooldown > 0 || r.strike.stagger > 0))
				Log("race kick blocked: swing %d cooldown %.2f stagger %.2f", r.strike.side, r.strike.cooldown, r.strike.stagger);
			if (!r.strike.side && (r.strike.cooldown > 0 || r.strike.stagger > 0 || (i ? !poll || s_time < 3 : !s_kickRequested))) continue;
			Actor* rider = KickRider(i);
			if (!rider) {
				if (!i && s_kickRequested) Log("race kick blocked: rider unavailable mounted %u off %u", r.mounted, r.knockedOff);
				r.strike.target = 0;
				r.strike.side = 0;
				continue;
			}
			VehicleSessionState* bank = SessionForVehicle(r.vehicle);
			int side = i ? CycleAnim::KickSide(bank->cycleAnim) : CycleAnim::KickSide();
			if (r.strike.side) {
				if ((r.strike.age > .4f && !side) || (side && side != r.strike.side)) {
					r.strike.target = 0;
					r.strike.side = 0;
					continue;
				}
				bool contact = i ? CycleAnim::KickContact(bank->cycleAnim, rider)
								 : CycleAnim::KickContact((PlayerCharacter*)rider);
				if (r.strike.spent || !contact) continue;
				unsigned best = kEntrants;
				float closest = 1e9f;
				UInt32 targetDriver = 0;
				for (unsigned j = 0; j < s_entrants; ++j)
					if (j != i) {
						const Racer& target = s_racers[j];
						if (target.strike.grace > 0 || RaceStrike::Reach(r.car, target.car) != r.strike.side) continue;
						float distance = Distance(r.car.p, target.car.p);
						if (distance >= closest) continue;
						Actor* targetRider = KickRider(j);
						if (targetRider) {
							best = j;
							closest = distance;
							targetDriver = targetRider->refID;
						}
					}
				if (best == kEntrants || s_kickEffectCount >= kEntrants) continue;
				Racer& target = s_racers[best];
				TESObjectREFR* vehicle = Ref(r.vehicle);
				if (!vehicle || !vehicle->GetRefNiNode()) continue;
				Point from = r.car.p + Point{0, 0, 90}, to = target.car.p + Point{0, 0, 90};
				float fraction = 1;
				bool complete = false;
				TESObjectREFR* owner = nullptr;
				bool hit = ProbeRay(from.x, from.y, from.z, to.x, to.y, to.z, VehicleFilterInfo(vehicle, 37),
					&fraction, nullptr, &owner, nullptr, nullptr, nullptr, false, &complete);
				UInt32 blocker = owner ? owner->refID : 0;
				if (complete && (!hit || blocker == target.vehicle || blocker == targetDriver)) {
					r.strike.target = target.vehicle;
					if (RaceStrike::Hit(r.strike, target.strike))
						s_kickEffects[s_kickEffectCount++] = {i, best, r.vehicle, target.vehicle,
							rider->refID, targetDriver, Next(s_rng) % 100 < RaceStrike::kKnockChance};
				}
				continue;
			}
			unsigned best = kEntrants;
			float closest = 1e9f;
			int wanted = 0;
			for (unsigned j = 0; j < s_entrants; ++j)
				if (j != i) {
					const Racer& target = s_racers[j];
					int reach = RaceStrike::Reach(r.car, target.car);
					if (!reach || (!i && s_kickSide && reach != s_kickSide) || target.strike.grace > 0
						|| !ready[j]) continue;
					float distance = Distance(r.car.p, target.car.p);
					if (distance < closest) {
						closest = distance;
						best = j;
						wanted = reach;
					}
				}
			if (best == kEntrants) {
				if (i) continue;
				wanted = s_kickSide ? s_kickSide : 1;
			}
			if ((i ? r.energy.reserve : CycleActionPoints()) < RaceCycle::kKickCost) continue;
			unsigned generation = s_kickGeneration;
			UInt32 sourceVehicle = r.vehicle, sourceActor = rider->refID;
			bool started = i ? CycleAnim::StartKick(bank->cycleAnim, rider, wanted)
							 : CycleAnim::StartKick((PlayerCharacter*)rider, wanted);
			if (started) {
				if (i) r.energy.reserve -= RaceCycle::kKickCost;
				else {
					s_kickRequested = false;
					started = SpendCycleActionPoints(RaceCycle::kKickCost);
					if (s_phase != Running || generation != s_kickGeneration || r.vehicle != sourceVehicle) return;
					Actor* current = KickRider(i);
					if (!current || current->refID != sourceActor || !started) return;
				}
				RaceStrike::Begin(r.strike, 0, wanted);
			}
			if (!i) Log("race kick request: side %d started %u", wanted, started);
		}
		s_kickRequested = false;
	}
	static void SpeakRaceTopic(unsigned index, unsigned topicIndex);
	static void DispatchKicks()
	{
		KickEffect effects[kEntrants];
		unsigned count = s_kickEffectCount, generation = s_kickGeneration;
		for (unsigned i = 0; i < count; ++i) effects[i] = s_kickEffects[i];
		s_kickEffectCount = 0;
		for (unsigned i = 0; i < count; ++i) {
			const KickEffect effect = effects[i];
			if (s_phase != Running || generation != s_kickGeneration) return;
			if (effect.source >= s_entrants || effect.target >= s_entrants
				|| s_racers[effect.source].vehicle != effect.sourceVehicle
				|| s_racers[effect.target].vehicle != effect.targetVehicle) continue;
			Actor* source = KickRider(effect.source);
			Actor* target = KickRider(effect.target);
			if (!source || !target || source->refID != effect.sourceActor || target->refID != effect.targetActor
				|| target->GetIsGhost()) continue;
			NiVector3 at = target->position;
			PlayRandomFromFolder("Data\\Sound\\fx\\drivables\\bicycle\\kick_impact\\", 1.0f, &at);
			RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Kick, effect.source);
			target->DamageHealthAndFatigue(RaceStrike::kDamage, 0, source);
			if (s_phase != Running || generation != s_kickGeneration) return;
			if (s_racers[effect.source].vehicle != effect.sourceVehicle
				|| s_racers[effect.target].vehicle != effect.targetVehicle) continue;
			TESObjectREFR* ref = Ref(effect.targetActor);
			if (ref && ref->IsActor() && ((Actor*)ref)->GetDead()) {
				Fail(s_racers[effect.target], "Driver died");
				if (effect.target) StopRideByVehicle(effect.targetVehicle, false);
				continue;
			}
			source = KickRider(effect.source);
			target = KickRider(effect.target);
			if (!source || !target || source->refID != effect.sourceActor || target->refID != effect.targetActor) continue;
			bool knocked = false;
			if (effect.knock) {
				s_racers[effect.target].knockedOff = true;
				s_racers[effect.target].remountWait = RaceStrike::kRemountDelay;
				knocked = KnockRider(effect.targetVehicle, effect.targetActor, effect.sourceVehicle);
				if (s_phase != Running || generation != s_kickGeneration) return;
				if (s_racers[effect.target].vehicle != effect.targetVehicle) continue;
				Racer& r = s_racers[effect.target];
				r.knockedOff = knocked;
				if (knocked) {
					r.mounted = false;
					r.positioned = true;
					r.pending = 0;
					r.retry = 0;
					r.strike.target = 0;
					r.strike.side = 0;
					r.car.speed = 0;
					Personality personality = r.brain.personality;
					r.brain = Driver();
					r.brain.personality = personality;
				}
			}
			Log("race kick: %08X -> %08X damage %.0f knocked %u", effect.sourceVehicle, effect.targetVehicle, RaceStrike::kDamage, knocked);
			if (!effect.target) CornerMessage(knocked ? "Knocked off! Get back on your bicycle to continue." : "A competitor kicked you!");
			else if (s_racers[effect.target].driver == effect.targetActor)
				SpeakRaceTopic(effect.target, kSpeechHit);
		}
	}
	bool RecoveringKick(UInt32 vehicle, UInt32 rider)
	{
		if (s_phase != Running) return false;
		for (unsigned i = 0; i < s_entrants; ++i) {
			const Racer& r = s_racers[i];
			if (r.vehicle == vehicle && r.knockedOff) return i ? r.driver == rider : PlayerCharacter::GetSingleton() && PlayerCharacter::GetSingleton()->refID == rider;
		}
		return false;
	}
	void DynamiteBlast(UInt32 vehicle, UInt32 rider, Point origin, float falloff)
	{
		if (s_phase != Running) return;
		unsigned generation = s_kickGeneration;
		for (unsigned i = 0; i < s_entrants; ++i) {
			if (s_racers[i].vehicle != vehicle) continue;
			Actor* actor = KickRider(i);
			if (!actor || actor->refID != rider) return;
			RaceAnnouncer::Moment(RaceAnnouncerCore::Moment::Dynamite, i);
			bool knock = falloff > .55f;
			if (knock) {
				s_racers[i].knockedOff = true;
				s_racers[i].remountWait = RaceStrike::kRemountDelay;
			}
			bool knocked = BlastRider(vehicle, rider, origin, falloff);
			if (generation != s_kickGeneration || s_phase != Running || s_racers[i].vehicle != vehicle) return;
			auto& r = s_racers[i];
			r.knockedOff = knocked;
			if (knocked) {
				r.mounted = false;
				r.positioned = true;
				r.pending = r.retry = 0;
				r.strike.target = 0;
				r.strike.side = 0;
				r.car.speed = 0;
				Personality personality = r.brain.personality;
				r.brain = Driver();
				r.brain.personality = personality;
			}
			if (i) SpeakRaceTopic(i, kSpeechHit);
			return;
		}
	}
	static void UpdateDynamite(float dt)
	{
		RaceDynamite::Rider riders[kEntrants];
		for (unsigned i = 0; i < s_entrants; ++i) {
			const Racer& r = s_racers[i];
			auto& rider = riders[i];
			rider.car = r.car;
			rider.lap = r.progress.laps;
			rider.slot = i;
			Actor* actor = KickRider(i);
			rider.actor = i ? r.driver : PlayerCharacter::GetSingleton()->refID;
			rider.eligible = actor && !r.strike.side;
			if (auto bank = SessionForVehicle(r.vehicle))
				rider.velocity = {bank->planarMotion.fvWX * kUnits, bank->planarMotion.fvWY * kUnits, bank->trueVzMS * kUnits};
		}
		Dynamite::Update(s_track, riders, s_entrants, s_time, dt);
	}
	static void RecoverKick(Racer& r, bool player, float dt)
	{
		bool exists = ReadCar(r);
		if (!exists || VehicleHealth(r.vehicle) <= 0) {
			Fail(r, exists ? "Vehicle wrecked" : "Vehicle lost");
			return;
		}
		r.previous = r.car.p;
		TESObjectREFR* ref = player ? PlayerCharacter::GetSingleton() : Ref(r.driver);
		Actor* actor = ref && ref->IsActor() ? (Actor*)ref : nullptr;
		if (!actor || actor->GetDead()) {
			Fail(r, actor ? "Driver died" : "Driver lost");
			return;
		}
		r.remountWait = (std::max)(0.0f, r.remountWait - dt);
		if (r.remountWait > 0 || (player && PlayerPushPending()) || actor->GetHasKnockedState() || !actor->baseProcess || !actor->GetRefNiNode()) return;
		bool mounted = player ? GetPlayerVehicle() == r.vehicle && s_playerSession.driveActive && !s_playerSession.transition.phase
							  : Ready(r, false, dt);
		if (!mounted) return;
		r.knockedOff = false;
		r.mounted = true;
		r.pending = 0;
		r.offTrack = 0;
		ReadCar(r);
		r.previous = r.car.p;
		Log("race remount: %s remounted %08X", r.name, r.vehicle);
	}
	static bool UpdateKickRecovery(unsigned index, float dt)
	{
		Racer& r = s_racers[index];
		if (!index && GetPlayerVehicle() != r.vehicle && !r.knockedOff) {
			if (!r.car.cycle) {
				Fail(r, "Left the vehicle");
				return true;
			}
			r.knockedOff = true;
			r.mounted = false;
			r.strike.target = 0;
			r.strike.side = 0;
		}
		if (!r.knockedOff) return false;
		if (!index && r.car.cycle && r.remountUntil <= 0) {
			r.remountUntil = s_time + (r.car.mount ? RaceMount::kRemountSeconds : RaceCycle::kRemountSeconds);
			r.mounted = false;
			s_hudTime = 0;
			CornerMessage(r.car.mount ? "Get back on your horse within 25 seconds to continue."
									  : "Get back on your bicycle within 25 seconds to continue.");
			Log("race remount: %s off %08X at %.2f deadline %.2f", r.name, r.vehicle, s_time, r.remountUntil);
		}
		if (!index && r.remountUntil > 0 && s_time >= r.remountUntil) {
			Fail(r, "Did not remount within 25 seconds");
			s_hudTime = 0;
			CornerMessage(r.car.mount ? "DNF: you did not get back on your horse in time."
									  : "DNF: you did not get back on your bicycle in time.");
			return true;
		}
		RecoverKick(r, index == 0, dt);
		if (!index && !r.knockedOff) {
			r.remountUntil = 0;
			s_hudTime = 0;
		}
		return true;
	}
	static void CheckpointBeep()
	{
		if (s_checkpointBeep) RaceAudio::Checkpoint();
	}
	bool Controls(UInt32 vehicle, DriveActions& actions, float dt, bool held)
	{
		if (!Active()) return false;
		for (unsigned i = 1; i < s_entrants; ++i) {
			Racer& r = s_racers[i];
			if (!vehicle || r.vehicle != vehicle || !Active()) continue;
			actions = DriveActions();
			actions.analogueSteer = true;
			if (s_phase != Running || r.progress.dnf || r.remote) {
				actions.brake = 1;
				return true;
			}
			if (r.progress.finished) {
				r.brain.catchup = 0;
				ReadCar(r);
				Sample sample = Project(s_track, r.car.p, r.progress.distance);
				r.progress.distance = r.car.distance = sample.distance;
				r.car.lateral = sample.lateral;
				r.brain.laneTarget = 520;
				r.brain.passTime = 1;
				Car slow = r.car;
				slow.topSpeed = 6;
				Command cmd = Drive(s_track, r.brain, slow, nullptr, dt);
				actions.steer = cmd.steer;
				if (s_time - r.progress.finishTime < 5) {
					actions.throttle = cmd.throttle;
					actions.brake = cmd.brake;
				} else actions.brake = 1;
				return true;
			}
			if (s_foreignOverflow) {
				actions.brake = 1;
				r.command = {};
				r.command.brake = 1;
				r.controlTime = s_time;
				r.brakeTime += dt;
				return true;
			}
			Car traffic[kTraffic];
			unsigned count = 0;
			for (unsigned j = 0; j < s_entrants; ++j) {
				if (i == j || !s_racers[j].car.present) continue;
				Point d = r.car.p - s_racers[j].car.p;
				float d2 = Dot(d, d);
				if (d2 > 6000 * 6000.0f) continue;
				Car& other = traffic[count++];
				other = s_racers[j].car;
				other.distance = r.car.distance + Wrap(other.distance - r.car.distance + s_track.length * .5f, s_track.length) - s_track.length * .5f;
			}
			for (unsigned j = 0; j < s_foreignCount; ++j) {
				if (Distance(r.car.p, s_foreignTraffic[j].p) > 6000) continue;
				Car& other = traffic[count++];
				other = s_foreignTraffic[j];
				other.distance = r.car.distance + Wrap(other.distance - r.car.distance + s_track.length * .5f, s_track.length) - s_track.length * .5f;
			}
			if (r.car.mount) {
				const VehicleSessionState* bank = SessionForVehicle(r.vehicle);
				float stamina = MountStaminaFraction(r.vehicle);
				//a struck rail reads as a sudden stop beside a fence with no launch pending,
				//the planner then walks up and hops it. the mount bank has no airborne flag
				float along = 1e30f;
				for (unsigned j = 0; j < s_track.jumpCount; ++j) {
					float d = Wrap(s_track.jumps[j].distance - r.car.distance + s_track.length * .5f, s_track.length) - s_track.length * .5f;
					if (std::fabs(d) < std::fabs(along)) along = d;
				}
				if (r.jumpStruck && (along < -100 || along > 600)) r.jumpStruck = false;
				if (!r.jumpStruck && std::fabs(along) < 600 && r.jumpSpeedPrev - r.car.speed > 4 && bank && bank->controllerSupport.launchMS <= 0) {
					r.jumpStruck = true;
					Log("race jump: %s struck the rail at %.0f", r.name, r.car.distance);
				}
				r.jumpSpeedPrev = r.car.speed;
				r.car.refuse = r.jumpStruck || (stamina >= 0 && stamina < .08f) || (bank && bank->livingMountStamina.exhausted);
			}
			float escape = r.brain.escapeUntil, lane = r.brain.laneTarget;
			Command cmd = RoadCommand(r, traffic, count, dt);
			if (held) r.brain.stuck = 0;
			if (r.car.cycle && r.brain.escapeUntil > 0 && r.brain.escapeUntil != escape && s_time >= r.routeLogAfter) {
				r.routeLogAfter = s_time + 1;
				Log("race avoidance: time %.2f car %u %08X speed %.2f lane %.1f target %.1f -> %.1f room %.0f blocker %08X backing %u command %.2f/%.2f/%.2f/%.2f",
					s_time, i, r.vehicle, r.car.speed, r.car.lateral, lane, r.brain.laneTarget, r.brain.pathRoom,
					r.brain.planBlocker, r.brain.backing, cmd.throttle, cmd.brake, cmd.reverse, cmd.steer);
			}
			if (r.car.cycle && cmd.brake > .05f && r.command.brake <= .05f && s_time >= r.brakeLogAfter) {
				r.brakeLogAfter = s_time + 1;
				const Car* blocker = nullptr;
				for (unsigned j = 0; j < count; ++j)
					if (traffic[j].id == r.brain.pathBlocker) {
						blocker = traffic + j;
						break;
					}
				Log("race brake: time %.2f car %u %08X route %.0f speed %.2f lateral %.1f heading %.3f target %.1f road %.1f backing %u path %.0f stop %u blocker %08X along %.1f side %.1f speed %.2f heading %.3f command %.2f/%.2f/%.2f/%.2f",
					s_time, i, r.vehicle, r.car.distance, r.car.speed, r.car.lateral, r.car.heading, r.brain.laneTarget,
					r.roadSpeed, r.brain.backing, r.brain.pathRoom, (unsigned)r.brain.pathStop, r.brain.pathBlocker,
					blocker ? blocker->distance - r.car.distance : 0, blocker ? blocker->lateral - r.car.lateral : 0,
					blocker ? blocker->speed : 0, blocker ? blocker->heading : 0, cmd.throttle, cmd.brake, cmd.reverse, cmd.steer);
			}
			r.command = cmd;
			r.controlTime = s_time;
			r.brakeTime += cmd.brake > .05f ? dt : 0;
			r.pedalTime += cmd.throttle > .5f ? dt : 0;
			actions.throttle = cmd.throttle;
			actions.brake = cmd.brake;
			actions.reverse = cmd.reverse;
			actions.steer = cmd.steer;
			r.recover |= cmd.recover;
			if (r.car.mount) {
				const VehicleSessionState* bank = SessionForVehicle(r.vehicle);
				const Config* c = bank ? &bank->cfg : ProfileForForm(r.base);
				float fraction = -1, scale = c ? MountPaceScale(r, *c, fraction) : 1;
				RaceMount::Reins reins = RaceMount::SpeedReins(cmd, scale, c ? c->mountRunAnimSpeed : 0, c ? c->topSpeed : 0);
				actions.throttle = reins.forward;
				actions.brake = reins.brake;
				actions.boost = reins.boost;
				actions.jump = cmd.jump;
				if (cmd.jump) {
					const JumpState& j = r.brain.jump;
					Log("race jump: %s fence %u ahead %.0f speed %.2f lead %.0f error %.2f gait %s", r.name, j.index, j.ahead, r.car.speed, j.lead, j.error,
						r.car.refuse ? "walk" : j.launchTime > .5f ? "canter"
							: j.launchTime > 0                     ? "gallop"
																   : "hop");
				}
				if (s_time >= r.mountLogAfter) {
					r.mountLogAfter = s_time + 1;
					Log("race mount: car %u pace %.2f scale %.2f forward %.2f boost %u stamina %.2f resting %u speed %.2f",
						i, cmd.pace, scale, actions.throttle, actions.boost, fraction, r.mountEnergy.resting, r.car.speed);
				}
				return true;
			}
			//a car's boost is the same charge the player has, permitted by the same config
			actions.boost = r.car.cycle ? cmd.brake == 0 && cmd.reverse == 0 && WantsCycleSprint(r) : cmd.boost;
			return true;
		}
		return false;
	}
	static Owned GateGraphic(unsigned index, unsigned form)
	{
		if (index >= s_graphicCount) return {};
		Owned graphic = s_graphics[index][form == 1 ? 1 : 0];
		TESObjectREFR* ref = Ref(graphic.id);
		if (!ref || !ref->baseForm || ref->baseForm->refID != graphic.base) return {};
		//keep the reference alive while the model loader and renderer use its 3d.
		if (ref->GetDisabled()) ThisCall<void>(kRefrEnable, ref);
		Log("race: fixed gate %u/%u ref %08X", index, form, graphic.id);
		return graphic;
	}
	static void Gates(float dt)
	{
		s_flashTime -= dt;
		if (s_flashTime <= 0) HideGraphic(s_flash);
		if (!Active() || s_racers[0].progress.finished || s_racers[0].progress.dnf) {
			HideGraphic(s_gate);
			return;
		}
		unsigned next = s_racers[0].progress.next;
		if (next != s_gateIndex) {
			HideGraphic(s_gate);
			s_gateIndex = next;
		}
		float distance = Distance(s_racers[0].car.p, s_track.gates[next].p);
		if (distance < 6500 && !s_gate.id) s_gate = GateGraphic(next, next ? 0 : 2);
		if (distance > 8000) HideGraphic(s_gate);
	}
	static void Hud(bool visible)
	{
		HUDMainMenu* hud = HUDMainMenu::Get();
		Tile* root = hud ? hud->tile : nullptr;
		Tile* status = root ? TileChild(root, "drvRaceStatus") : nullptr;
		if (!status) return;
		TileFloat((UInt8*)status, "visible", visible ? 1.0f : 0.0f);
		s_hudVisible = visible;
		if (!visible) return;
		char line[768];
		if (s_phase == Idle) {
			unsigned opponents = s_courseIndex == kIvanpahBuggyCourse ? 3 : s_opponents;
			unsigned laps = RouteDefaults() ? s_defaultLaps : s_settingLaps;
			std::snprintf(line, sizeof line, "%s  |  %u RACERS  |  %u LAP%s", s_courseIndex < kCourseCount ? kCourses[s_courseIndex].name : "RACING", (std::min)(opponents, s_driverCount) + 1, laps, laps == 1 ? "" : "S");
		} else if (s_phase == Preparing) std::snprintf(line, sizeof line, "ASSEMBLING %u RACERS  |  %s", s_entrants,
			s_raceRoad && !RaceRoad::Ready() ? "LOADING ROAD" : "MOUNTING DRIVERS");
		else if (s_phase == Countdown) std::snprintf(line, sizeof line, "READY  %d", (int)std::ceil(3 - s_phaseTime));
		else if (s_phase == Results) strncpy_s(line, s_notice, _TRUNCATE);
		else if (s_racers[0].progress.dnf) std::snprintf(line, sizeof line, "DNF  |  %s  |  Waiting for the field", s_racers[0].dnfReason);
		else if (s_racers[0].progress.finished) {
			unsigned place = 1;
			for (unsigned i = 1; i < s_entrants; ++i)
				if (Score(s_track, s_racers[i].progress) > Score(s_track, s_racers[0].progress)) ++place;
			std::snprintf(line, sizeof line, "FINISHED %u / %u  |  You may exit your vehicle", place, s_entrants);
		} else if (s_racers[0].remountUntil > 0)
			std::snprintf(line, sizeof line, "GET BACK ON YOUR %s  |  %.0f s", s_racers[0].car.mount ? "HORSE" : "BICYCLE",
				std::ceil((std::max)(0.0f, s_racers[0].remountUntil - s_time)));
		else {
			unsigned place = 1;
			const Racer& player = s_racers[0];
			for (unsigned i = 1; i < s_entrants; ++i)
				if (Score(s_track, s_racers[i].progress) > Score(s_track, player.progress)) ++place;
			float distance = Distance(player.car.p, s_track.gates[player.progress.next].p) / kUnits;
			Sample direction = At(s_track, player.progress.distance);
			bool wrong = std::fabs(Angle(std::atan2(direction.forward.x, direction.forward.y) - player.car.heading)) > 1.8f;
			std::snprintf(line, sizeof line, "%u / %u    LAP %u / %u    %02d:%05.2f    %s %.0f m%s", place, s_entrants,
				(std::min)(player.progress.laps + 1, s_laps), s_laps, (int)s_time / 60, std::fmod(s_time, 60.0f),
				player.progress.next ? "CHECKPOINT" : "FINISH", distance, wrong ? "    WRONG WAY" : "");
		}
		TileString((UInt8*)status, "string", line);
		TileFloat((UInt8*)status, "red", s_flashTime > 0 ? 90.0f : 255.0f);
		TileFloat((UInt8*)status, "green", s_flashTime > 0 ? 255.0f : 193.0f);
		Tile* detail = TileChild(root, "drvRaceDetail");
		if (!detail) return;
		if (s_phase == Results || (s_phase != Idle && (s_racers[0].progress.finished || s_racers[0].progress.dnf))) {
			FinishPrompt(line, sizeof line, FinishAction());
			if (!*line) strcpy_s(line, "Waiting for the other racers.");
		} else if (s_phase == Idle) std::snprintf(line, sizeof line, "Activate the race board to choose vehicles and laps\nSaved car: %s  |  Catch-up %s  |  Road loading %s",
			kPlayerCars[s_playerCar].name, s_catchup ? "ON" : "OFF", s_loadRoad ? "ON" : "OFF");
		else if (s_phase == Preparing) std::snprintf(line, sizeof line, "Driving %s", s_racers[0].carName);
		else if (s_phase == Countdown) strcpy_s(line, s_racers[0].car.mount ? "Wait for GO  |  No weapons or servicing  |  Off your horse: 25 s to remount" : s_racers[0].car.cycle ? "Wait for GO  |  No weapons or servicing  |  Off your bicycle: 25 s to get back on"
																																													: "Wait for GO  |  No weapons, vehicle swaps or servicing  |  Exit = DNF");
		else if (s_phase == Running && s_time < 2) strcpy_s(line, "GO!");
		else if (s_phase == Running && s_racers[0].car.cycle) {
			*line = 0;
			const Racer& player = s_racers[0];
			float ahead = 1e30f;
			for (unsigned j = 0; player.car.mount && j < s_track.jumpCount; ++j)
				ahead = (std::min)(ahead, Wrap(s_track.jumps[j].distance - player.car.distance, s_track.length));
			if (ahead < 2000) std::snprintf(line, sizeof line, "FENCE  %.0f m", ahead / kUnits);
		} else *line = 0;
		TileString((UInt8*)detail, "string", line);
	}
	static void UpdateHoverFade(HoverFade& fade, UInt32 target, float dt)
	{
		constexpr float kDwell = .2f, kLimit = 2, kFadeIn = .15f, kFadeOut = .25f;
		dt = Clamp(dt, 0, .1f);
		if (target != fade.focus) {
			fade.focus = target;
			fade.dwell = 0;
		} else fade.dwell = (std::min)(kLimit, fade.dwell + dt);
		UInt32 wanted = target && fade.dwell >= kDwell && fade.dwell < kLimit ? target : 0;
		if (fade.shown != wanted) {
			fade.alpha = (std::max)(0.0f, fade.alpha - dt / kFadeOut);
			if (fade.alpha == 0) fade.shown = wanted;
		}
		if (wanted && fade.shown == wanted)
			fade.alpha = (std::min)(1.0f, fade.alpha + dt / kFadeIn);
	}
	static void HoverName(bool playing, float dt)
	{
		constexpr float kHoverWidth = .12f, kHoverHeight = .18f, kNameHeight = 170, kCarCentreHeight = 60, kNameRange = 20000;
		struct ProbeState { unsigned loaded = 0, projected = 0, candidates = 0, clear = 0, blocked = 0; };
		static ProbeState probe;
		bool running = playing && Active(), report = false;
		if (running && s_hoverReports < 12) {
			s_hoverReportWait -= Clamp(dt, 0, .1f);
			if (s_hoverReportWait <= 0) {
				report = true;
				++s_hoverReports;
				s_hoverReportWait = 2;
			}
		}
		HUDMainMenu* hud = HUDMainMenu::Get();
		Tile* group = hud && hud->tile ? TileChild(hud->tile, "drvRaceNames") : nullptr;
		if (!group) {
			for (auto& label : s_hoverLabels) label = {};
			s_hoverPoll = 0;
			if (report) Log("race labels: HUD group missing, root %u", hud && hud->tile ? 1u : 0u);
			return;
		}
		if (!s_projectionAttempted && running) {
			s_projectionAttempted = true;
			HMODULE module = GetModuleHandleA("johnnyguitar.dll");
			if (module) s_projectScreen = (ProjectScreen)GetProcAddress(module, "JG_WorldToScreen");
			Log("race labels: JohnnyGuitar projection %s", s_projectScreen ? "ready" : "unavailable");
		}
		Tile* labels[kEntrants - 1] = {};
		for (unsigned i = 1; i < kEntrants; ++i) {
			auto& h = s_hoverLabels[i - 1];
			labels[i - 1] = TileChild(group, kHoverTiles[i - 1]);
			UInt32 vehicle = running && i < s_entrants && labels[i - 1] ? s_racers[i].vehicle : 0;
			if (h.vehicle != vehicle) {
				h = {};
				h.vehicle = vehicle;
				s_hoverPoll = 0;
			} else if (!vehicle) h = {};
		}
		if (running) {
			s_hoverPoll -= Clamp(dt, 0, .1f);
			if (s_hoverPoll <= 0 && s_projectScreen) {
				s_hoverPoll = 1.0f / 15;
				probe = {};
				NiVector3 origin, direction;
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				bool camera = pc && CameraAimRay(origin, direction);
				constexpr UInt32 kPickLayer = 37;
				if (camera) s_hoverFilter = VehicleFilterInfo(pc, kPickLayer);
				for (unsigned i = 1; i < s_entrants; ++i) {
					auto& h = s_hoverLabels[i - 1];
					h.target = 0;
					h.blocked = true;
					const Racer& r = s_racers[i];
					if (!camera || !h.vehicle || r.remote || r.returning) continue;
					TESObjectREFR* ref = Ref(r.vehicle);
					NiNode* root = ref ? ref->GetRefNiNode() : nullptr;
					if (!root) continue;
					++probe.loaded;
					NiVector3 centre = root->m_transformWorld.translate;
					centre.z += kCarCentreHeight;
					float dx = centre.x - origin.x, dy = centre.y - origin.y, dz = centre.z - origin.z;
					float distance2 = dx * dx + dy * dy + dz * dz;
					if (!std::isfinite(distance2) || distance2 > kNameRange * kNameRange) continue;
					NiVector3 screen{};
					if (!s_projectScreen(&centre, screen, 2) || !std::isfinite(screen.x) || !std::isfinite(screen.y)) continue;
					++probe.projected;
					float x = (screen.x - .5f) / kHoverWidth, y = (screen.y - .5f) / kHoverHeight;
					h.blocked = false;
					if (x * x + y * y >= 1) continue;
					++probe.candidates;
					NiVector3 above = centre;
					above.z += kNameHeight - kCarCentreHeight;
					TESObjectREFR* owner = nullptr;
					bool complete = false;
					float fraction = 1;
					//each rendered car has its own sightline and timer, independent of the reticle.
					bool hit = ProbeRay(origin.x, origin.y, origin.z, above.x, above.y, above.z, s_hoverFilter,
						&fraction, nullptr, &owner, nullptr, nullptr, nullptr, false, &complete);
					UInt32 blocker = owner ? owner->refID : 0;
					h.blocked = !complete || (hit && blocker != r.vehicle && blocker != r.driver);
					if (h.blocked) ++probe.blocked;
					else {
						h.target = r.vehicle;
						++probe.clear;
					}
				}
			}
		}
		unsigned shown = 0, found = 0;
		for (unsigned i = 1; i < kEntrants; ++i) {
			Tile* label = labels[i - 1];
			if (!label) continue;
			++found;
			auto& h = s_hoverLabels[i - 1];
			UpdateHoverFade(h.fade, h.target, dt);
			const Racer& r = s_racers[i];
			TESObjectREFR* vehicle = h.fade.shown && h.fade.shown == r.vehicle && !r.remote && !r.returning ? Ref(r.vehicle) : nullptr;
			NiNode* node = vehicle ? vehicle->GetRefNiNode() : nullptr;
			NiVector3 screen{};
			bool visible = false;
			if (node && s_projectScreen) {
				NiVector3 above = node->m_transformWorld.translate;
				above.z += kNameHeight;
				visible = s_projectScreen(&above, screen, 2) && std::isfinite(screen.x) && std::isfinite(screen.y)
					&& screen.x >= 0 && screen.x <= 1 && screen.y >= 0 && screen.y <= 1;
			}
			//a normal look-away fades; lost geometry or an obstructed sightline hides immediately.
			if (!visible || h.blocked) {
				visible = false;
				h.fade.shown = 0;
				h.fade.alpha = 0;
			}
			visible = visible && h.fade.alpha > 0;
			TileFloat((UInt8*)label, "alpha", 255 * h.fade.alpha);
			TileFloat((UInt8*)label, "visible", visible ? 1.0f : 0.0f);
			if (!visible) {
				h.printed = 0;
				continue;
			}
			++shown;
			if (h.printed != r.vehicle) {
				TileString((UInt8*)label, "string", r.name);
				h.printed = r.vehicle;
			}
			TileFloat((UInt8*)label, "_raceX", screen.x);
			TileFloat((UInt8*)label, "_raceY", screen.y);
		}
		if (report) Log("race labels: multi tiles %u/7 projected %u/%u candidates %u clear %u blocked %u visible %u filter %08X",
			found, probe.projected, probe.loaded, probe.candidates, probe.clear, probe.blocked, shown, s_hoverFilter);
	}
	static void UpdateSpeech(float dt)
	{
		if ((s_speechPoll -= dt) > 0) return;
		s_speechPoll = .1f;
		s_speechVehicle = s_speechTopic = 0;
		const Racer& player = s_racers[0];
		if (player.progress.finished || player.progress.dnf || !player.car.present) return;
		UInt32 contactVehicle = HkRecentPlayerContact();
		for (unsigned i = 1; i < s_entrants; ++i) {
			Racer& r = s_racers[i];
			bool nearby = r.mounted && r.car.present && !r.remote && !r.progress.finished && !r.progress.dnf
				&& Distance(player.car.p, r.car.p) < 2200 && std::fabs(player.car.p.z - r.car.p.z) < 500;
			float gap = (float)(Score(s_track, player.progress) - Score(s_track, r.progress));
			bool passed = r.pass.Update(gap, nearby && player.progress.started && r.progress.started);
			if (!nearby || s_time < r.speechAfter || s_time < s_speechAfter || s_speechVehicle) continue;
			bool contact = contactVehicle == r.vehicle && contactVehicle && (std::max)(player.car.speed, r.car.speed) > 4;
			if (!contact && !passed) continue;
			s_speechVehicle = r.vehicle;
			s_speechTopic = contact ? kSpeechHit : kSpeechPassed;
			if (contact && player.car.speed > 12 && Next(s_rng) % 3 == 0) s_speechTopic = kSpeechAssault;
			r.speechAfter = s_time + 12 + Next(s_rng) % 7;
			s_speechAfter = s_time + 4;
		}
	}
	static void SpeakRaceTopic(unsigned index, unsigned topicIndex)
	{
		if (!index || index >= s_entrants || s_phase != Running) return;
		constexpr UInt32 kTopics[] = {0xDD, 0xE4, 0xF7};
		constexpr const char* kTopicNames[] = {"Hit", "Assault", "CombatToLost"};
		if (topicIndex >= sizeof kTopics / sizeof *kTopics) return;
		UInt32 vehicle = s_racers[index].vehicle, driverID = s_racers[index].driver, baseID = s_racers[index].driverBase;
		unsigned generation = s_kickGeneration;
		if (!vehicle || !driverID || !baseID) return;
		auto resolve = [&]() -> Actor* {
			if (s_phase != Running || generation != s_kickGeneration || index >= s_entrants) return nullptr;
			const Racer& r = s_racers[index];
			if (r.vehicle != vehicle || r.driver != driverID || r.driverBase != baseID || r.remote
				|| r.returning || r.progress.dnf || r.progress.finished) return nullptr;
			TESObjectREFR* ref = Ref(driverID);
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!ref || !ref->IsActor() || !ref->baseForm || ref->baseForm->refID != baseID || !pc) return nullptr;
			Actor* speaker = (Actor*)ref;
			//the sdk omits actor::istalking; the native query includes process-owned speech
			if (!speaker->baseProcess || speaker->GetDead() || !speaker->GetRefNiNode()
				|| ThisCall<bool>(0x8A67F0, speaker) || Distance(Position(speaker), Position(pc)) > 2500) return nullptr;
			return speaker;
		};
		Actor* speaker = resolve();
		TESForm* topic = LookupForm(kTopics[topicIndex]);
		if (!speaker || !topic || topic->typeID != kFormType_TESTopic) return;
		s_racers[index].speechAfter = (std::max)(s_racers[index].speechAfter, s_time + 4);
		s_speechAfter = (std::max)(s_speechAfter, s_time + 1);
		auto item = ((TESTopic*)topic)->CreateDialogueItem(speaker, PlayerCharacter::GetSingleton(), nullptr, nullptr, true);
		if (!item) {
			Log("race speech: driver %08X topic %s no eligible voice", driverID, kTopicNames[topicIndex]);
			return;
		}
		if (!resolve()) {
			item->Destroy();
			return;
		}
		item->FirstResponse();
		auto response = item->GetCurrentResponse();
		if (!response || !response->voiceFileName.m_data || !response->voiceFileName.m_data[0]
			|| response->voiceFileName.m_dataLen >= 512) {
			item->Destroy();
			Log("race speech: driver %08X topic %s no voiced response", driverID, kTopicNames[topicIndex]);
			return;
		}
		char path[512];
		std::memcpy(path, response->voiceFileName.m_data, response->voiceFileName.m_dataLen);
		path[response->voiceFileName.m_dataLen] = 0;
		UInt32 info = item->currentTopicInfo ? item->currentTopicInfo->refID : 0;
		UInt32 emotion = response->emotionType, intensity = (UInt32)response->emotionValue;
		int textLength = response->responseText.m_dataLen;
		item->RunResult(0);
		item->Destroy();
		speaker = resolve();
		if (!speaker) return;
		Sound sound;
		//actor speech reaches speech-mod hooks without asking either rider to play a dialogue idle
		float duration = speaker->SpeakSoundFunction(path, sound, emotion, intensity, textLength,
			nullptr, nullptr, nullptr, true, false, false, true, false);
		Log("race speech: driver %08X topic %s info %08X handle %08X duration %.2f file %s",
			driverID, kTopicNames[topicIndex], info, sound.soundKey, duration, path);
	}
	static void DispatchSpeech()
	{
		UInt32 vehicle = s_speechVehicle;
		unsigned topicIndex = s_speechTopic;
		s_speechVehicle = s_speechTopic = 0;
		if (!vehicle) return;
		for (unsigned i = 1; i < s_entrants; ++i)
			if (s_racers[i].vehicle == vehicle) {
				SpeakRaceTopic(i, topicIndex);
				return;
			}
	}
	void CaptureFinishInput()
	{
		OSInputGlobals* input = OSInputGlobals::GetSingleton();
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		Dynamite::CaptureInput(s_phase == Running && s_racers[0].car.cycle && !s_racers[0].car.mount && GetPlayerVehicle() == s_racers[0].vehicle
			&& input && ui && ui->currentMode == 1 && !ConsoleIsOpen() && !ConfigMenu::IsOpen());
		if (!input || !ui || ui->currentMode != 1 || ConsoleIsOpen() || ConfigMenu::IsOpen()) {
			s_finishInput = {};
			s_finishRequest = RaceFinish::None;
			return;
		}
		RaceFinish::Action action = FinishAction();
		if (action == RaceFinish::None && !s_finishInput.Blocks()) return;
		bool down = input->GetControlState(eCtrlID_Activate, kKeyState_Held);
		RaceFinish::Action pressed = s_finishInput.Update(action, down);
		if (pressed != RaceFinish::None) s_finishRequest = pressed;
		if (!s_finishInput.Blocks()) return;
		//the native action query has no per-poll consume operation. mask only its mapped inputs.
		unsigned key = input->keyBinds[eCtrlID_Activate], mouse = input->mouseBinds[eCtrlID_Activate];
		if (key != 0xFF) input->currKeyStates[key] = input->lastKeyStates[key] = 0;
		if (mouse < 2 && input->ltrtButtonState) mouse = 1 - mouse;
		if (mouse < 8) input->currButtonStates[mouse] = input->lastButtonStates[mouse] = 0;
		else if (mouse == 8 || mouse == 9) {
			if ((mouse == 8 && input->currMouseWheelScroll > 0) || (mouse == 9 && input->currMouseWheelScroll < 0)) input->currMouseWheelScroll = 0;
			if ((mouse == 8 && input->lastMouseWheelScroll > 0) || (mouse == 9 && input->lastMouseWheelScroll < 0)) input->lastMouseWheelScroll = 0;
		}
		unsigned button = input->controllerBinds[eCtrlID_Activate];
		//use the native controller-code mapping, which differs from xinput button bit numbers.
		UInt16 mask = (UInt16)((unsigned(__stdcall*)(unsigned))0xA24080)(button);
		XINPUT_GAMEPAD_EX* states[] = {(XINPUT_GAMEPAD_EX*)0x11F35A8, (XINPUT_GAMEPAD_EX*)0x11F35B8};
		for (auto state : states) {
			state->wButtons &= ~mask;
			if (button == kXboxCtrl_LT) state->bLeftTrigger = 0;
			else if (button == kXboxCtrl_RT) state->bRightTrigger = 0;
			else if ((button == kXboxCtrl_LS_UP && state->sThumbLY > 0) || (button == kXboxCtrl_LS_DOWN && state->sThumbLY < 0)) state->sThumbLY = 0;
			else if ((button == kXboxCtrl_LS_LEFT && state->sThumbLX < 0) || (button == kXboxCtrl_LS_RIGHT && state->sThumbLX > 0)) state->sThumbLX = 0;
		}
	}
	static void ResultsInput()
	{
		RaceFinish::Action action = s_finishRequest;
		s_finishRequest = RaceFinish::None;
		if (action != RaceFinish::None) Log("race: activate finish prompt action %u phase %u", (unsigned)action, (unsigned)s_phase);
		if (action == RaceFinish::End && (s_racers[0].progress.finished || s_racers[0].progress.dnf)
			&& (s_phase == Running || s_phase == Results)) {
			if (s_phase == Running) {
				for (unsigned i = 1; i < s_entrants; ++i) {
					Racer& r = s_racers[i];
					if (r.progress.finished || r.progress.dnf) continue;
					float time = RaceFinish::Estimate(s_track, r.progress, r.pace, s_laps, s_time, r.car.topSpeed);
					if (time < 0) {
						Fail(r, "No finish estimate");
						continue;
					}
					r.progress.finishTime = time;
					r.progress.finished = true;
					r.estimated = true;
					Log("race: quick finish estimated %s %.2f at %.2f", r.name, time, s_time);
				}
				Complete();
			}
			s_resultsOpen = s_resultsOffered = true;
			s_hudTime = 0;
		} else if (action == RaceFinish::Show && s_phase == Results) {
			s_resultsOpen = s_resultsOffered = true;
			s_hudTime = 0;
		} else if (action == RaceFinish::Close && s_phase == Results && s_resultsOpen) {
			s_resultsOpen = false;
			s_phase = Idle;
			s_hudTime = 0;
			ConfigMenu::SetRaceResults(s_results, false);
			RacePodium::Release();
			Hud(false);
			return;
		}
		float vx = 0, vy = 0;
		BankVelocity(&s_playerSession, vx, vy);
		if (s_phase == Results && !s_resultsOffered
			&& (!GetPlayerVehicle() || std::fabs(vx) + std::fabs(vy) < 1)) {
			s_resultsOffered = true;
			s_resultsOpen = true;
			s_hudTime = 0;
		}
	}
	static void HideReturning(const Racer& r, bool hidden)
	{
		Owned refs[2] = {{r.vehicle, r.base}, {r.driver, r.driverBase}};
		for (const Owned& owned : refs) {
			TESObjectREFR* ref = Ref(owned.id);
			if (ref && ref->baseForm && ref->baseForm->refID == owned.base)
				if (NiNode* root = ref->GetRefNiNode()) root->SetHidden(hidden);
		}
	}
	static bool Wake(Racer& r)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return false;
		Sample sample = At(s_track, r.car.distance);
		r.staging = sample.p + Point{sample.forward.y, -sample.forward.x, 0} * (s_track.halfWidth + r.car.halfWidth + 512) + Point{0, 0, 12};
		Owned refs[2] = {{r.vehicle, r.base}, {r.driver, r.driverBase}};
		for (const Owned& owned : refs) {
			TESObjectREFR* ref = Ref(owned.id);
			if (!ref || !ref->baseForm || ref->baseForm->refID != owned.base) return false;
		}
		for (const Owned& owned : refs) {
			TESObjectREFR* ref = Ref(owned.id);
			if (!ref) return false;
			Point at = r.staging;
			if (owned.id == r.driver) at = r.car.mount ? at + Point{-std::cos(r.car.heading), std::sin(r.car.heading), 0} * 90 : at + Point{0, 0, 80};
			MoveToRef(ref, pc, at.x - pc->position.x, at.y - pc->position.y, at.z - pc->position.z);
			ref = Ref(owned.id);
			if (!ref || !ref->baseForm || ref->baseForm->refID != owned.base) return false;
			if (ref->GetDisabled()) ThisCall<void>(kRefrEnable, ref);
		}
		r.pending = 0;
		r.positioned = r.mounted = false;
		r.returning = true;
		HideReturning(r, true);
		Log("race: %s loading retained car %08X and driver %08X at %.2f; race clock continues", r.name, r.vehicle, r.driver, s_time);
		return true;
	}
	static bool StalledOutOfView(Racer& r, float dt)
	{
		double score = Score(s_track, r.progress);
		//a car the race holds for its road is waiting, not stalled
		if (r.roadWaiting || score > r.headway + kHeadwayStep) {
			r.headway = score;
			r.stalled = 0;
		} else r.stalled += dt;
		if (r.stalled < kStallRemoteSeconds) return false;
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESObjectREFR* veh = Ref(r.vehicle);
		return pc && veh && Distance(Position(veh), Position(pc)) > kRemoteNear && !SpawnSafety::InView(veh);
	}
	static void Remote(Racer& r, float dt)
	{
		Point before = r.car.p;
		Car paceCar = r.car;
		if (paceCar.cycle && !paceCar.mount && WantsCycleSprint(r)) paceCar.topSpeed *= RaceCycle::kSprintCadence;
		float target = Pace(s_track, r.progress.distance, paceCar, r.brain.personality, r.brain.catchup);
		if (r.car.mount) {
			float fraction = -1;
			if (const Config* c = ProfileForForm(r.base)) target *= MountPaceScale(r, *c, fraction);
		}
		if (r.car.cycle && !r.car.mount) {
			if (!r.motionReady) r.car.speed = 0;
			else {
				DrivingDynamics::FrameInput input;
				input.dt = dt;
				input.engineOn = true;
				input.driveDirection = 1;
				input.drivetrain = input.integrate = true;
				input.throttle = CycleThrottle(r.brain, r.car.speed, target, dt);
				input.brake = Clamp((r.car.speed - target) * .35f, 0, 1);
				input.positivePowerAllowed = input.throttle > 0;
				bool boost = false;
				StepCycleSprint(r.vehicle, dt, input.throttle > 0 && input.brake == 0, WantsCycleSprint(r), boost);
				input.boost = boost;
				for (unsigned w = 0; w < DrivingDynamics::kPatchCount; ++w) {
					bool active = w == 0 || w == 2;
					input.hit[w] = input.supported[w] = active;
					input.support[w] = active ? 1.0f : 0;
					input.freeRolling[w] = true;
					input.surfaceFriction[w] = RoadWetness::Grip(1);
				}
				r.motion.heading = 0;
				r.motion.left = r.motion.yawRate = 0;
				r.motion.forward = r.car.speed;
				r.motion.positionX = r.motion.positionY = 0;
				DrivingDynamics::Parameters params = r.motionParams;
				float catchup = 0, effort = PedalEffortScale(r.vehicle, catchup);
				RaceCycle::ApplyEffort(params, effort, input.boost, catchup);
				if (!DrivingDynamics::StepFrame(r.motion, params, input)) r.car.speed = 0;
				else r.car.speed = Clamp(r.motion.forward, 0, target);
			}
		} else r.car.speed += Clamp(target - r.car.speed, -5 * dt, 3 * dt);
		r.progress.distance += r.car.speed * kUnits * dt;
		Sample sample = r.car.cycle ? At(s_track, r.progress.distance) : RacingAt(s_track, r.progress.distance);
		if (r.car.cycle) {
			sample.lateral = CycleLineOffset(s_track, r.progress.distance, r.car);
			sample.p = sample.p + Point{sample.forward.y, -sample.forward.x, 0} * sample.lateral;
		}
		r.car.p = sample.p + Point{0, 0, 12};
		r.car.distance = r.progress.distance;
		r.car.lateral = sample.lateral;
		Point direction = r.car.cycle ? sample.forward : RacingAt(s_track, r.progress.distance + 256).p - RacingAt(s_track, r.progress.distance - 256).p;
		r.car.heading = std::atan2(direction.x, direction.y);
		Advance(s_track, r.progress, before, r.car.p, s_laps, s_time, dt);
		r.previous = r.car.p;
		float distance = Distance(r.car.p, s_racers[0].car.p);
		if (r.returning) {
			HideReturning(r, true);
			if (r.progress.finished) {
				GoRemote(r, "finished while loading");
				return;
			}
			if (Ready(r, false, dt) && RoadReady(r.car, false)) {
				TESObjectREFR* veh = Ref(r.vehicle);
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				if (veh && veh->baseForm && veh->baseForm->refID == r.base && pc) {
					MoveToRef(veh, pc, r.car.p.x - pc->position.x, r.car.p.y - pc->position.y, r.car.p.z - pc->position.z);
					veh = Ref(r.vehicle);
					bool placed = veh && veh->baseForm && veh->baseForm->refID == r.base;
					//a mount restarts from its ride start, a hull resumes rolling at the remote speed
					if (placed && r.car.mount) SetAngleZ(veh, 0, 0, r.car.heading);
					else placed = placed && OneBody::Relocate(veh, {r.car.p.x, r.car.p.y, r.car.p.z}, r.car.heading)
						&& ResumeRaceMotion(r.vehicle, r.car.speed, dt);
					if (placed) {
						r.remote = r.returning = false;
						r.car.present = true;
						r.mounted = true;
						r.roadCheck = 0;
						r.brain.lane = r.brain.laneTarget = r.car.lateral;
						HideReturning(r, false);
						Log("race: %s resumed retained car %08X at %.2f, distance %.0f, speed %.1f; load %.2fs",
							r.name, r.vehicle, s_time, distance, r.car.speed, r.pending);
						return;
					}
				}
			}
			HideReturning(r, true);
			if (r.pending > 12) {
				GoRemote(r, "return deferred while models load");
				r.retry = 3;
			}
			return;
		}
		r.retry -= dt;
		if (!r.progress.finished && distance < 7000 && (distance > kRemoteNear || (r.car.cycle && !r.car.mount && !r.motionReady)) && r.retry <= 0) {
			r.retry = 3;
			if (RoadReady(r.car, true) && !Wake(r)) {
				GoRemote(r, "retained return not ready");
				r.retry = 3;
			}
		}
	}
	static void UpdateAudio(bool playing, float dt)
	{
		//the crowd is heard while a race runs and over the results, never while just visiting
		if (!playing || !s_loaded || !InWorld() || !(Active() || s_phase == Results)) {
			RaceAudio::Update(nullptr, nullptr, 0, dt);
			return;
		}
		Point racers[kEntrants];
		unsigned count = RacerPositions(racers, kEntrants);
		RaceAudio::Update(&s_track, racers, count, dt);
	}
	static void Announce(bool playing, float dt)
	{
		using AnnouncerPhase = RaceAnnouncerCore::Phase;
		RaceAnnouncerCore::Facts f;
		f.phase = !s_loaded || !InWorld() ? AnnouncerPhase::Idle : s_phase == Preparing ? AnnouncerPhase::Grid
			: s_phase == Countdown                                                      ? AnnouncerPhase::Countdown
			: s_phase == Running                                                        ? AnnouncerPhase::Running
			: s_phase == Results                                                        ? AnnouncerPhase::Results
																						: AnnouncerPhase::Idle;
		f.time = s_time;
		f.track = &s_track;
		f.course = s_courseIndex < kCourseCount ? kCourses[s_courseIndex].name : "";
		f.ride = s_racers[0].carName;
		f.gridOpen = RacePresentation::FlybyRunning() || s_phase == Countdown;
		f.entrants = s_entrants;
		f.laps = s_laps;
		f.raiders = s_raceRaiders;
		f.kind = VehicleForBase(s_racers[0].base);
		f.buggy = s_courseIndex == kIvanpahBuggyCourse;
		f.kart = CourseIsKart(s_courseIndex);
		for (unsigned i = 0; i < s_entrants && f.phase != AnnouncerPhase::Idle; ++i) {
			const Racer& r = s_racers[i];
			const VehicleSessionState* bank = r.remote ? nullptr : SessionForVehicle(r.vehicle);
			f.racers[i] = {Score(s_track, r.progress), r.progress.distance, r.car.p.x, r.car.p.y, r.car.heading, r.car.lateral, r.car.draft, r.stalled, r.car.speed, r.progress.finishTime, r.progress.laps,
				r.progress.started, r.progress.finished, r.progress.dnf, r.estimated, r.car.present && !r.remote, r.knockedOff, bank && bank->airborne, r.dnfReason, r.name};
		}
		RaceAnnouncer::Update(f, playing, dt);
	}
	static void SelectTrack()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		TESWorldSpace* world = pc ? ThisCall<TESWorldSpace*>(kGetRefWorldspace, pc) : nullptr;
		UInt32 current = world ? world->refID : 0;
		if (current == s_observedWorld && s_attempted) return;
		s_observedWorld = current;
		if (Active()) Stop("Race abandoned: left the race world.");
		for (unsigned i = 0; i < s_graphicCount; ++i)
			for (unsigned j = 0; j < 2; ++j) {
				Owned graphic = s_graphics[i][j];
				HideGraphic(graphic);
			}
		s_resultsOpen = s_resultsOffered = false;
		s_results = {};
		s_finishInput = {};
		s_finishRequest = RaceFinish::None;
		ConfigMenu::SetRaceResults(s_results, false);
		s_phase = Idle;
		s_hudTime = 0;
		s_coursePoll = 0;
		s_loaded = false;
		s_attempted = true;
		s_world = 0;
		s_graphicCount = s_courseCount = 0;
		RaceActorPreload::Release();
		RacePodium::Release();
		s_courseIndex = kCourseCount;
		Hud(false);
		if (!current) return;
		for (unsigned i = 0; i < kCourseCount; ++i) {
			if (current != Resolve(kCourses[i].plugin, kCourses[i].world)) continue;
			s_courseIndex = i;
			s_resetGraphics = true;
			LoadTrack();
			break;
		}
	}
	void Update(float dt)
	{
		if (s_mutating) return;
		s_mutating = true;
		struct Guard {
			~Guard() { s_mutating = false; }
		} guard;
		InterfaceManager* ui = InterfaceManager::GetSingleton();
		bool playing = ui && ui->currentMode == 1 && !ConsoleIsOpen() && !ConfigMenu::IsOpen();
		if (!s_settingsLoaded) ReloadSettings();
		UpdateAudio(playing, dt);
		Announce(playing, dt);
		HoverName(playing, dt);
		if (!playing) {
			Dynamite::Paused();
			s_kickRequested = false;
			ConfigMenu::SetRaceResults(s_results, false);
			ClearDraft();
			DraftHud(false);
			if (s_hudVisible) Hud(false);
			return;
		}
		Dynamite::Cleanup();
		unsigned parkingGeneration = s_kickGeneration;
		RaceParkedVehicles::Update();
		if (parkingGeneration != s_kickGeneration) return;
		SelectTrack();
		ConfigMenu::SetRaceResults(s_results, s_resultsOpen && (s_phase == Running || s_phase == Results));
		UpdateCourse(dt);
		DraftHud(true);
		if (s_loaded && s_resetGraphics) {
			s_resetGraphics = false;
			for (unsigned i = 0; i < s_graphicCount; ++i)
				for (unsigned j = 0; j < 2; ++j) {
					Owned graphic = s_graphics[i][j];
					HideGraphic(graphic);
				}
			Log("race: reset %u fixed checkpoint references", s_graphicCount * 2);
		}
		unsigned cleanupEpoch = s_loanEpoch;
		CleanupLoans();
		if (cleanupEpoch != s_loanEpoch) return;
		LONG request = 0;
		if (InterlockedCompareExchange(&s_request, 0, 0)) {
			std::lock_guard<std::mutex> lock(s_requestMutex);
			request = InterlockedExchange(&s_request, 0);
			s_start = s_queuedStart;
			s_queuedStart = {};
		}
		if (request > 0 && s_start.setup)
			RaceConditions::Choose(s_start.world ? s_start.world : s_world, {s_start.weather, s_start.hour});
		if (request < 0) {
			if (Active()) Stop("Race abandoned.");
			else {
				s_phase = Idle;
				Hud(false);
			}
		}
		if (request > 0) {
			s_requestedLaps = (unsigned)request - 1;
			Start();
		}
		if (s_phase == Idle) {
			s_hudTime -= Clamp(dt, 0, .1f);
			if (s_hudTime <= 0) {
				s_hudTime = .25f;
				PlayerCharacter* pc = PlayerCharacter::GetSingleton();
				Hud(s_loaded && InWorld() && pc && Distance(Position(pc), s_track.gates[0].p) < 7000);
			}
			return;
		}
		if (!InWorld()) {
			if (Active()) Stop("Race abandoned: left the race world.");
			s_phase = Idle;
			Hud(false);
			return;
		}
		dt = Clamp(dt, 0, .1f);
		s_phaseTime += dt;
		RaceGridRevs::Advance(dt, s_phase == Countdown || (s_phase == Preparing && RacePresentation::FlybyRunning()),
			s_phase == Countdown ? 3 - s_phaseTime : RaceGridRevs::kUnknownTimeToGo);
		parkingGeneration = s_kickGeneration;
		if (Active()) ReadForeignTraffic(dt);
		if (parkingGeneration != s_kickGeneration) return;
		if (Active() && s_raceRoad) {
			RaceRoad::Focus focus[kEntrants];
			for (unsigned i = 0; i < s_entrants; ++i) focus[i] = {s_racers[i].progress.distance, DraftTopSpeed(s_racers[i].car)};
			RaceRoad::Update(s_track, focus, s_entrants, dt);
			if (!RaceRoad::Active()) {
				Stop("Race cancelled: road could not stay loaded.");
				return;
			}
		}
		if (s_phase == Preparing) {
			if (s_racers[0].mounted && !s_playerSession.transition.phase
				&& GetPlayerVehicle() != s_racers[0].vehicle) {
				if (s_racers[0].boarded) {
					Fail(s_racers[0], "Left the vehicle");
					Stop("DNF: you left the vehicle.");
				} else Stop("Race cancelled: could not enter the assigned vehicle.");
				return;
			}
			bool ready = !s_raceRoad || RaceRoad::Ready();
			for (unsigned i = 0; i < s_entrants; ++i) ready = Ready(s_racers[i], i == 0, dt) && ready;
			auto countdown = [&] {
				s_phase = Countdown;
				s_phaseTime = 0;
				RaceAudio::Count(3);
				RacePresentation::Countdown(3);
				for (unsigned i = 0; i < s_entrants; ++i) {
					auto& r = s_racers[i];
					ReadCar(r);
					r.previous = r.car.p;
				}
				Log("race: all %u drivers ready; countdown", s_entrants);
			};
			if (RacePresentation::FlybyRunning()) {
				if (!StepFlyby(dt)) countdown();
			} else if (ready) {
				if (s_racers[0].vehicle && RacePresentation::StartFlyby(s_playerSession.cfg.raceFlyby != 0, s_courseIndex < kCourseCount ? kCourses[s_courseIndex].name : "Race", s_laps, s_entrants)) StepFlyby(0);
				else countdown();
			} else if (s_phaseTime > 25) Stop("Race cancelled: the grid did not become ready.");
		} else if (s_phase == Countdown) {
			if (GetPlayerVehicle() != s_racers[0].vehicle) {
				Fail(s_racers[0], "Left the vehicle");
				Stop("DNF: you left the vehicle.");
			} else if (s_phaseTime >= 3) {
				s_phase = Running;
				s_time = 0;
				s_phaseTime = 0;
				s_hoverReports = 0;
				s_hoverReportWait = 0;
				RaceAudio::Go();
				RacePresentation::Go(s_courseIndex < kCourseCount ? kCourses[s_courseIndex].route : "", VehicleForBase(s_racers[0].base));
				if (s_racers[0].car.cycle && !s_racers[0].car.mount) Dynamite::Start(s_track, s_world, Resolve("New Vegas Drivables.esm", 0xC18), Resolve("New Vegas Drivables.esm", 0xC19), Resolve("New Vegas Drivables.esm", 0xC1A));
				Log("race: GO cycle %u mount %u player base %08X", s_racers[0].car.cycle, s_racers[0].car.mount, s_racers[0].base);
			} else {
				unsigned number = 3 - (unsigned)s_phaseTime;
				RaceAudio::Count(number);
				RacePresentation::Countdown(number);
			}
		} else if (s_phase == Running) {
			s_time += dt;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc) {
				Stop("Race cancelled: player unavailable.");
				return;
			}
			if (pc->GetDead()) {
				Fail(s_racers[0], "Driver died");
				Stop("DNF: driver died.");
				return;
			}
			for (unsigned i = 0; i < s_entrants; ++i) {
				Racer& r = s_racers[i];
				if (r.progress.finished || r.progress.dnf) {
					if (ReadCar(r)) {
						auto sample = Project(s_track, r.car.p, r.progress.distance);
						r.car.distance = r.progress.distance = sample.distance;
						r.car.lateral = sample.lateral;
					} else r.car.present = false;
					continue;
				}
				if (UpdateKickRecovery(i, dt)) continue;
				if (i) r.brain.catchup = s_catchup && s_time > kCatchupDelaySeconds
					? Catchup(s_track, r.progress, s_racers[0].progress, r.brain.catchup, dt, r.car.cycle)
					: (std::max)(0.0f, r.brain.catchup - kCatchupMax / kCatchupReleaseSeconds * dt);
				if (i && r.remote) {
					Remote(r, dt);
					if (r.progress.finished) RaceAudio::Finished(i);
					continue;
				}
				if (i && !r.mounted) {
					if (!RoadReady(r.car, false)) {
						TESObjectREFR* veh = Ref(r.vehicle);
						if (!veh || !veh->GetRefNiNode()) GoRemote(r, "3d unloaded during mount");
						else r.roadSpeed = 0;
						continue;
					}
					if (Ready(r, false, dt)) {
						r.mounted = true;
						ReadCar(r);
						r.previous = r.car.p;
					} else if (r.pending > 15) {
						TESObjectREFR* veh = Ref(r.vehicle);
						if (!veh || !veh->GetRefNiNode()) GoRemote(r, "mount unloaded");
						else {
							r.pending = 0;
							Log("race: %s still mounting; keeping car %08X", r.name, r.vehicle);
						}
					}
					continue;
				}
				bool exists = ReadCar(r);
				VehicleSessionState* session = SessionForVehicle(r.vehicle);
				if (!exists || VehicleHealth(r.vehicle) <= 0) {
					Fail(r, exists ? "Vehicle wrecked" : "Vehicle lost");
					if (!i) continue;
					if (exists) StopRideByVehicle(r.vehicle, true);
					else RetireCar(r);
					Log("race: %s DNF: %s", r.name, exists ? "car wrecked, leaving it on track" : "car reference lost");
					continue;
				}
				if (i && !r.car.present) {
					GoRemote(r, "3d unloaded");
					continue;
				}
				if (i && (!session || !session->driving)) {
					Fail(r, "Driver left car");
					TESObjectREFR* driver = Ref(r.driver);
					bool dead = driver && driver->IsActor() && ((Actor*)driver)->GetDead();
					Log("race: %s DNF: ride ended, leaving car %08X on track; driver %08X present %u dead %u hp %.1f",
						r.name, r.vehicle, r.driver, driver != nullptr, dead, VehicleHealth(r.vehicle));
					continue;
				}
				Sample sample = Project(s_track, r.car.p, r.progress.distance);
				r.progress.distance = sample.distance;
				r.car.distance = sample.distance;
				r.car.lateral = sample.lateral;
				unsigned passed = r.progress.next;
				if ((!session || session->transition.phase != 3)
					&& Advance(s_track, r.progress, r.previous, r.car.p, s_laps, s_time, dt)) {
					Log("race: %s gate %u lap %u at %.2f speed %.1f route pace %.1f lateral %.0f slip %.2f draft %.2f tactic %u rival %08X",
						r.name, passed, r.progress.laps, s_time, r.car.speed,
						Pace(s_track, r.car.distance, r.car, r.brain.personality, r.brain.catchup), r.car.lateral, r.car.slip, r.car.draft,
						(unsigned)r.brain.tactic, r.brain.rival);
					if (!i) {
						CheckpointBeep();
						HideGraphic(s_flash);
						s_flash = GateGraphic(passed, 1);
						s_flashTime = .65f;
					}
					if (!i) RacePresentation::Laps(r.progress.laps, s_laps, s_time, r.progress.finished);
				}
				r.previous = r.car.p;
				CheckFuel(r, session, dt);
				if (r.progress.dnf) continue;
				if (i) {
					UpdateRoad(r, dt);
					r.offTrack = sample.error > 1600 ? r.offTrack + dt : 0;
					if (r.recover || r.offTrack > 4) {
						r.recover = false;
						r.offTrack = 0;
						VehicleSessionState* bank = SessionForVehicle(r.vehicle);
						if (bank && IsAiBank(bank)) {
							BankScope scope(bank);
							BeginRecovery(RecoveryPolicy::Cause::Automatic);
						}
					}
					if (!r.progress.finished && !r.knockedOff && StalledOutOfView(r, dt)) {
						GoRemote(r, "no headway out of view");
						continue;
					}
				}
				if (r.progress.finished) {
					RaceAudio::Finished(i);
					if (!i) {
						HideGraphic(s_gate);
						CornerMessage("Finished! You may exit without penalty.");
						s_hudTime = 0;
					}
				}
			}
			for (unsigned i = 0; i < s_entrants; ++i) {
				Racer& r = s_racers[i];
				if (!r.progress.finished && !r.progress.dnf)
					RaceFinish::Observe(r.pace, (float)Score(s_track, r.progress), s_time);
			}
			EscapeCandidate candidates[kEntrants];
			Car cars[kEntrants];
			for (unsigned i = 1; i < s_entrants; ++i) {
				auto& r = s_racers[i];
				const auto* bank = SessionForVehicle(r.vehicle);
				candidates[i].id = r.vehicle;
				cars[i] = r.car;
				candidates[i].eligible = !r.car.cycle && r.car.present && r.mounted && !r.remote
					&& !r.progress.finished && !r.progress.dnf && r.roadSpeed >= 1 && !s_foreignOverflow
					&& NavigationReady(bank)
					&& (r.navigation.stuck >= 1.2f || r.navigation.mode == CarRaceNavigation::Mode::Reversing
						|| r.navigation.pushID);
			}
			for (unsigned i = 1; i < s_entrants; ++i) {
				auto& r = s_racers[i];
				CarRaceNavigation::LocalLease(r.escapeLease, r.car, cars, candidates, s_entrants, s_time);
				r.escapePermitted = !r.escapeLease.owner || r.escapeLease.owner == r.vehicle;
			}
			s_navigationOwner = s_navigationCasts = 0;
			s_navigationMicros = 0;
			s_navigationCredit = (std::min)(s_navigationCredit + kNavigationMicroBudget, kNavigationMicroCeiling);
			for (unsigned n = 1; n < s_entrants; ++n) {
				unsigned i = 1 + (s_navigationAfter + n - 1) % (s_entrants - 1);
				auto& r = s_racers[i];
				if (r.car.cycle || r.remote || r.progress.dnf || r.progress.finished || !r.mounted
					|| !NavigationReady(SessionForVehicle(r.vehicle))) continue;
				if (r.navigation.valid && s_time < r.navigation.nextPlan) continue;
				s_navigationOwner = r.vehicle;
				s_navigationAfter = i;
				break;
			}
			UpdateSpeech(dt);
			UpdateDraft(dt);
			UpdateKicks(dt);
			UpdateDynamite(dt);
			if (s_phase != Running) return;
			if (s_phase == Running && (s_racers[0].progress.finished || s_racers[0].progress.dnf)) {
				if (s_playerDoneTime < 0) s_playerDoneTime = s_time;
				bool all = true;
				for (unsigned i = 1; i < s_entrants; ++i) {
					Progress& p = s_racers[i].progress;
					if (!p.finished && s_time - s_playerDoneTime > 60) Fail(s_racers[i], "Time limit");
					if (!p.finished && !p.dnf) all = false;
				}
				if (all) Complete();
			}
		}
		Gates(dt);
		s_hudTime -= dt;
		if (s_phase == Results || (s_phase == Running && (s_racers[0].progress.finished || s_racers[0].progress.dnf)))
			ResultsInput();
		if (s_hudTime <= 0) {
			s_hudTime = .1f;
			Hud(true);
			PublishResults();
		}
		ConfigMenu::SetRaceResults(s_results, s_resultsOpen && (s_phase == Running || s_phase == Results));
		DispatchKicks();
		DispatchSpeech();
	}
	void Reset()
	{
		++s_loanEpoch;
		s_retiringCount = 0;
		RaceParkedVehicles::Reset();
		RaceActorCollision::Reset();
		Dynamite::Stop(true);
		s_kickDown = false;
		s_kickRequested = false;
		s_kickSide = 0;
		s_kickPoll = 0;
		++s_kickGeneration;
		s_kickEffectCount = 0;
		s_observedWorld = ~0u;
		s_loaded = false;
		s_attempted = false;
		s_coursePoll = 0;
		RaceAnnouncer::Reset();
		RaceGridRevs::Reset();
		RaceAudio::Reset();
		RaceActorPreload::Release();
		RacePodium::Release();
		s_resultsOpen = s_resultsOffered = false;
		s_results = {};
		s_finishInput = {};
		s_finishRequest = RaceFinish::None;
		ConfigMenu::SetRaceResults(s_results, false);
		s_speechPoll = s_speechAfter = 0;
		s_speechVehicle = s_speechTopic = 0;
		ClearDraft();
		//core drops ride banks for a world reset without StopDriving or new deletion work.
		//the engine owns old refs; the incoming DRRC record queues cleanup after the load.
		if (s_phase != Idle) Log("race: world reset, dropping race state without reference teardown");
		RaceWeapons::Set(0, nullptr, 0);
		s_playerDoneTime = -1;
		s_hoverPoll = 0;
		for (auto& label : s_hoverLabels) label = {};
		s_gate = {};
		s_flash = {};
		s_resetGraphics = true;
		for (auto& r : s_racers) r = Racer();
		s_phase = Idle;
		s_gateIndex = ~0u;
		s_cleanupCount = 0;
		s_navigationOwner = s_navigationAfter = s_navigationCasts = 0;
		s_navigationMicros = s_navigationCredit = 0;
		s_foreignCount = 0;
		s_foreignOverflow = false;
		s_trafficPoll = 0;
		{
			std::lock_guard<std::mutex> lock(s_requestMutex);
			s_queuedStart = {};
			s_start = {};
			InterlockedExchange(&s_request, 0);
		}
		Hud(false);
	}
	static unsigned CollectLoans(Owned* refs)
	{
		unsigned count = 0;
		const auto add = [&](Owned ref) {
			if (!ref.id || !ref.base) return;
			for (unsigned i = 0; i < count; ++i)
				if (refs[i].id == ref.id) return;
			if (count < kOwnedRaceRefs) refs[count++] = ref;
		};
		for (unsigned i = 0; i < s_cleanupCount; ++i) add(s_loadCleanup[i]);
		for (unsigned i = 0; i < s_retiringCount; ++i) {
			TESObjectREFR* ref = Ref(s_retiringLoans[i]);
			if (ref && ref->baseForm) add({ref->refID, ref->baseForm->refID});
		}
		if (s_racers[0].owned) add({s_racers[0].vehicle, s_racers[0].base});
		for (unsigned i = 1; i < s_entrants; ++i) {
			const auto& r = s_racers[i];
			add({r.vehicle, r.base});
			add({r.driver, r.driverBase});
		}
		return count;
	}
	void OnWorldReset(bool loadingSave)
	{
		if (loadingSave) {
			if (!s_loanLoadPending) s_beforeLoanCount = CollectLoans(s_beforeLoans);
			s_loanLoadPending = true;
		} else {
			s_beforeLoanCount = 0;
			s_loanLoadPending = false;
		}
		Reset();
	}
	void OnPostLoad(bool succeeded)
	{
		if (!succeeded && s_loanLoadPending) {
			s_cleanupCount = s_beforeLoanCount;
			for (unsigned i = 0; i < s_cleanupCount; ++i) s_loadCleanup[i] = s_beforeLoans[i];
		}
		s_loanLoadPending = false;
		s_beforeLoanCount = 0;
	}
	void Save(NVSESerializationInterface* ser)
	{
		RaceParkedVehicles::Save(ser);
		Owned refs[kOwnedRaceRefs];
		unsigned count = CollectLoans(refs);
		if (count && ser->OpenRecord('DRRC', 1)) {
			ser->WriteRecord32(count);
			ser->WriteRecordData(refs, count * sizeof(Owned));
		}
	}
	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		s_cleanupCount = 0;
		if (version != 1 || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		if (count > kOwnedRaceRefs || length != 4 + count * sizeof(Owned)) return;
		for (UInt32 i = 0; i < count; ++i) {
			Owned r;
			if (ser->ReadRecordData(&r, sizeof r) != sizeof r) break;
			if (ser->ResolveRefID(r.id, &r.id) && ser->ResolveRefID(r.base, &r.base)) s_loadCleanup[s_cleanupCount++] = r;
		}
		Log("race: save load aborts the race; %u owned references queued for retirement", s_cleanupCount);
	}
}
