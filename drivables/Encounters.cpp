#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/GameScript.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>
#include <algorithm>
#include <vector>
#include "drivables/CoreState.h"
#include "drivables/OneBody.h"
#include "drivables/AiVehiclePolicy.h"
#include "drivables/RideApi.h"
#include "drivables/Traffic.h"
#include "drivables/WorldProfiles.h"
#include "drivables/HuntSquads.h"
#include "drivables/InsaneMode.h"
#include "RiderJourneys.h"
#include "JourneyContent.h"
#include "drivables/SpawnSafety.h"
#include "drivables/PatrolRoads.h"
#include "drivables/PatrolHalts.h"
#include "drivables/Encounters.h"
#include "drivables/TrafficGates.h"
#include "drivables/RideShares.h"
#include "drivables/VehicleAccess.h"
#include "drivables/VehicleDelivery.h"
#include "drivables/WorldDistribution.h"
#include "drivables/FormName.h"
#include "drivables/HudApi.h"
#include "drivables/PopulationRules.h"
#include "drivables/CensusRiders.h"
#include "drivables/RiderOrders.h"
#include "drivables/EncounterRefusals.h"
#include "drivables/SpawnTiming.h"
#include "drivables/TowedRigs.h"
#include "drivables/NpcPassengers.h"
#include "drivables/RideCrewsPolicy.h"

namespace Drivables
{
	namespace Encounters
	{
		constexpr UInt32 kMaxRiders = 4;
		constexpr UInt32 kMaxAdopted = 16;
		constexpr float kTick = 1.0f;
		constexpr float kAdoptTick = 5.0f;
		constexpr float kDefaultCooldown = 45.0f;
		constexpr double kSecondsPerDay = 86400.0;
		constexpr UInt32 kDefaultMaxAlive = 3;
		constexpr float kSpacing = 260.0f;
		//gap kept between the footprints of neighbours in a column, over the fleet margin the clear ground search keeps
		constexpr float kColumnGap = 60.0f;
		//a follower with no clear footprint at its column spot searches this far around it, then this many spacings further back
		constexpr float kFollowerClearSearch = 1200.0f;
		constexpr UInt32 kFollowerStepBacks = 2;
		//the share of its chase leash a hunter may spawn out at, the rest is the player moving off
		constexpr float kLeashSpawnShare = 0.6f;
		//a spawn held by a gate other than the arrival grace looks again this soon
		constexpr float kRefusalRetry = 10.0f;
		constexpr UInt32 kRoadTries = 8;
		constexpr float kRoadColumn = 700.0f; //road behind a patrol leader kept free for each rider of its column
		constexpr float kRoadClearSearch = PatrolRoads::kClearSearch;
		constexpr float kRoadReachShare = 0.9f; //of the retirement distance, a patrol from town appears on the road outside it
		constexpr float kAdoptBehind = 150.0f;
		constexpr float kAirBehind = 1500.0f;
		constexpr float kAirLift = 300.0f;
		constexpr UInt32 kPlayerRefID = 0x14;

		enum Var
		{
			vDrivers, vVehicles, vMarkers, vCount, vMaxAlive, vCooldown, vWeight,
			vPlacement,
			vPersistent,
			vLastSpawn,
			vAlive,
			vLastLeader,
			vRiders,
			vEscorts,
			vEscortDrivers,
			vBorrow,
			vHostile,
			vLeash,
			vDefeated,
			vMountedChance,
			vSpan,
			vRolledSpan,
			vMounted,
			vAdopted,
			vBailHull,
			vMessage,
			vGate,
			vInit,
			vCategory,
			vDensity,
			vRideShares,
			vDestinations,
			vSizing,
			vLeaders,
			vLeaderChance,
			vHaltSeconds,
			vTrailers,
			vTrailerChance,
			vPassengers,
			vPassengerCount,
			kVarCount
		};
		static const char* kVarNames[kVarCount] = {
			"rDrivers", "rVehicles", "rMarkers", "iCount", "iMaxAlive", "fCooldown",
			"fWeight", "iPlacement", "iPersistent", "fLastSpawn", "iAlive", "rLastLeader",
			"rRiders", "rEscorts", "rEscortDrivers", "rBorrow", "iHostile", "fLeash", "iDefeated",
			"fMountedChance", "iSpan", "iRolledSpan", "iMounted", "iAdopted", "fBailHull", "rMessage", "iGate", "iInit",
			"iCategory", "fDensity", "iRideShares", "rDestinations", "iSizing", "rLeaders", "fLeaderChance", "fHaltSeconds",
			"rTrailers", "fTrailerChance", "rPassengers", "iPassengers"};
		enum Placement {
			kRoadBehind = 0,
			kMarkers = 1,
			kRoadOnly = 2,
			kJourney = 3,
			kAdopt = 4,
			kAir = 5,
			kRoads = 6
		};

		//each shipped quest has its own switch on the WORLD tab, matched by editor id
		static const struct {
			const char* edid;
			bool Config::* member;
		} kToggles[] = {
			{"DrvHitSquadNCR", &Config::encounterHitSquadNCR},
			{"DrvHitSquadLegion", &Config::encounterHitSquadLegion},
			{"DrvHitSquadTalon", &Config::encounterHitSquadTalon},
			{"DrvHitSquadRegulator", &Config::encounterHitSquadRegulator},
			{"DrvHitSquadNCRAir", &Config::encounterHitSquadNCRAir},
			{"DrvDogfightAlien", &Config::encounterDogfightAlien},
			{"DrvBossNCRArmour", &Config::encounterBossNCRArmour},
			{"DrvBossFiendWarlord", &Config::encounterBossFiendWarlord},
			{"DrvBossLegionChariot", &Config::encounterBossLegionChariot},
			{"DrvBossRaiderRam", &Config::encounterBossRaiderRam},
		};

		struct Slot
		{
			UInt32 questID = 0;
			SInt32 var[kVarCount] = {};
			bool varsResolved = false;
			bool listed = false;
			bool wasAlive = false;
			bool held = false;
			bool Config::* toggle = nullptr;
			EncounterRefusals::Hold hold;
		};
		static std::vector<Slot> s_slots;
		static bool s_listResolved = false;
		static bool s_listMissing = false;
		static float s_tick = 0;
		static float s_spawnTimer = 0;
		static float s_adoptTimer = 0;
		static float s_heartbeat = 0;
		static EncounterEvent s_events[16];
		static UInt32 s_eventCount = 0;
		static const char* s_gateLogged = nullptr;
		//vehicle bases placed this session, a base's first placement may load its model
		static std::vector<UInt32> s_timedBases;
		//a group spawned this frame, the next frame's time is logged with it
		static bool s_timedGroup = false;

		//GameDaysPassed keeps partial days (0x867A40 adds timeScale*dt/86400 a frame) and
		//saves with the game, so a stamp in it stays comparable across loads
		static bool GameDays(double* days, double* timeScale)
		{
			GameTimeGlobals* time = GameTimeGlobals::Get();
			if (!time->daysPassed || !time->timeScale) return false;
			*days = time->daysPassed->data;
			*timeScale = time->timeScale->data;
			return std::isfinite(*days) && std::isfinite(*timeScale);
		}

		static void QueueEvent(UInt8 kind, UInt32 questID, UInt32 leaderRefID)
		{
			if (s_eventCount >= 16) return;
			s_events[s_eventCount++] = { questID, leaderRefID, kind };
		}

		static TESQuest* QuestFor(const Slot& slot)
		{
			TESForm* form = slot.questID ? LookupForm(slot.questID) : nullptr;
			return form && form->typeID == kFormType_TESQuest ? (TESQuest*)form : nullptr;
		}

		static const char* QuestName(TESQuest* quest)
		{
			const char* edid = quest ? quest->GetEditorID() : nullptr;
			return edid && edid[0] ? edid : "quest";
		}

		//variable indices come from the script's declarations, the values from the
		//quest's running locals, both by name so declaration order is free
		static void SetNum(TESQuest* quest, const Slot& slot, Var v, double value);

		static bool ResolveVars(Slot& slot, TESQuest* quest)
		{
			Script* script = quest->scriptable.script;
			if (!script) return false;
			for (UInt32 i = 0; i < kVarCount; i++) slot.var[i] = -1;
			UInt32 found = 0;
			for (auto node = script->varList.Head(); node; node = node->next) {
				VariableInfo* info = node->data;
				if (!info || !info->name.m_data) continue;
				for (UInt32 i = 0; i < kVarCount; i++)
					if (slot.var[i] < 0 && !_stricmp(info->name.m_data, kVarNames[i])) {
						slot.var[i] = (SInt32)info->idx;
						found++;
						break;
					}
			}
			slot.varsResolved = true;
			//the script seeds its tunables once behind iInit and the save keeps them, clearing it
			//on every load lets the esp's current values win over the saved ones
			if (slot.var[vInit] >= 0) SetNum(quest, slot, vInit, 0);
			Log("encounter: %s script declares %u of %u variables%s", QuestName(quest), found,
				kVarCount, slot.var[vInit] >= 0 ? ", reseeded" : "");
			return found > 0;
		}

		static ScriptVar* FindVar(TESQuest* quest, SInt32 idx)
		{
			ScriptLocals* locals = quest->scriptEventList;
			if (idx < 0 || !locals || !locals->m_vars) return nullptr;
			for (auto node = locals->m_vars->Head(); node; node = node->next)
				if (node->data && node->data->id == (UInt32)idx) return node->data;
			return nullptr;
		}

		static double Num(TESQuest* quest, const Slot& slot, Var v, double fallback)
		{
			ScriptVar* var = FindVar(quest, slot.var[v]);
			return var ? var->data.num : fallback;
		}

		static UInt32 Ref(TESQuest* quest, const Slot& slot, Var v)
		{
			ScriptVar* var = FindVar(quest, slot.var[v]);
			return var ? var->data.refID : 0;
		}

		static void SetNum(TESQuest* quest, const Slot& slot, Var v, double value)
		{
			if (ScriptVar* var = FindVar(quest, slot.var[v])) var->data.num = value;
		}

		static void SetRef(TESQuest* quest, const Slot& slot, Var v, UInt32 refID)
		{
			if (ScriptVar* var = FindVar(quest, slot.var[v])) {
				var->data.refID = refID;
				var->data.pad = 0;
			}
		}

		static Slot* SlotFor(TESQuest* quest, bool create)
		{
			for (Slot& slot : s_slots)
				if (slot.questID == quest->refID) return &slot;
			if (!create) return nullptr;
			s_slots.emplace_back();
			s_slots.back().questID = quest->refID;
			return &s_slots.back();
		}

		static Slot* SlotForQuestID(UInt32 questID)
		{
			for (Slot& slot : s_slots)
				if (slot.questID == questID) return &slot;
			return nullptr;
		}

		static void ResolveToggle(Slot& slot, TESQuest* quest)
		{
			const char* edid = quest->GetEditorID();
			slot.toggle = nullptr;
			if (!edid) return;
			for (const auto& toggle : kToggles)
				if (!_stricmp(edid, toggle.edid)) slot.toggle = toggle.member;
		}

		static bool SwitchedOff(const Slot& slot)
		{
			return slot.toggle && !(s_cfgGlobal.*slot.toggle);
		}

		//0x483A00 = console editor-id lookup, the runtime map keeps quests and lists
		static void ResolveList()
		{
			if (s_listResolved) return;
			s_listResolved = true;
			TESForm* form = ((TESForm*(__cdecl*)(const char*))0x483A00)("DrvEncounters");
			if (!form || form->typeID != kFormType_BGSListForm) {
				s_listMissing = true;
				Log("encounter: no DrvEncounters form list, the traffic ini spawner stays");
				return;
			}
			BGSListForm* list = (BGSListForm*)form;
			UInt32 quests = 0;
			for (auto node = list->list.Head(); node; node = node->next) {
				TESForm* entry = node->data;
				if (!entry || entry->typeID != kFormType_TESQuest) continue;
				if (Slot* slot = SlotFor((TESQuest*)entry, true)) {
					slot->listed = true;
					ResolveToggle(*slot, (TESQuest*)entry);
					quests++;
				}
			}
			Log("encounter: DrvEncounters holds %u quests", quests);
			Traffic::SetDirected(quests > 0);
		}

		static TESForm* PickFrom(UInt32 poolID, bool rides);

		constexpr float kUnwelcomeReach = 4000.0f; //the player within this of where its riders were unwelcome is still there
		constexpr DWORD kUnwelcomeMillis = 300000;
		static NiVector3 s_unwelcomeAt;
		static DWORD s_unwelcomeTick = 0;
		static bool s_unwelcomeNoted = false;

		//a rider the Legion and its like leave alone, for where the people would attack an ambient population's own.
		//0x483A00 = console editor-id lookup, the runtime map keeps form lists
		static TESForm* NeutralRider()
		{
			static BGSListForm* list = nullptr;
			static bool resolved = false;
			if (!resolved) {
				resolved = true;
				TESForm* form = ((TESForm * (__cdecl*)(const char*))0x483A00)("DrvNeutralRiders");
				list = form && form->typeID == kFormType_BGSListForm ? (BGSListForm*)form : nullptr;
				Log("encounter: %s", list ? "DrvNeutralRiders rides where the residents turn others away" : "no DrvNeutralRiders form list");
			}
			return list ? PickFrom(list->refID, false) : nullptr;
		}

		static void NoteUnwelcome()
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc) return;
			s_unwelcomeAt = pc->position;
			s_unwelcomeTick = GetTickCount();
			s_unwelcomeNoted = true;
		}

		//the last refusal is recent and the player has not left the place, the neutral rider is drawn first
		static bool UnwelcomeHere()
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || !s_unwelcomeNoted || GetTickCount() - s_unwelcomeTick > kUnwelcomeMillis) return false;
			float dx = pc->position.x - s_unwelcomeAt.x, dy = pc->position.y - s_unwelcomeAt.y;
			return dx * dx + dy * dy < kUnwelcomeReach * kUnwelcomeReach;
		}

		//a form list is weighted by repetition, or by traffic group share for a quest with iRideShares, a
		//leveled list or a plain base is handed to PlaceAtMe as it is, the engine resolves the level itself
		static TESForm* PickFrom(UInt32 poolID, bool rides)
		{
			TESForm* pool = poolID ? LookupForm(poolID) : nullptr;
			if (!pool) return nullptr;
			if (pool->typeID != kFormType_BGSListForm) return RideShares::RideAllowed(pool->refID) ? pool : nullptr;
			BGSListForm* list = (BGSListForm*)pool;
			if (rides) {
				std::vector<UInt32> members;
				for (auto node = list->list.Head(); node; node = node->next)
					if (node->data) members.push_back(node->data->refID);
				UInt32 pick = RideShares::PickRide(members, "encounter");
				return pick ? LookupForm(pick) : nullptr;
			}
			UInt32 count = 0;
			for (auto node = list->list.Head(); node; node = node->next)
				if (node->data && RideShares::RideAllowed(node->data->refID)) count++;
			if (!count) return nullptr;
			UInt32 pick = (UInt32)rand() % count;
			for (auto node = list->list.Head(); node; node = node->next) {
				if (!node->data || !RideShares::RideAllowed(node->data->refID)) continue;
				if (!pick--) return node->data;
			}
			return nullptr;
		}

		//behind the player away from the camera's view, above the ground by the ai flight height,
		//clear of fights and radiation, facing the player
		static bool AirPlacement(NiVector3* at, float* heading, bool avoidCombat, bool avoidTowns, const char** why)
		{
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell) return false;
			float facing = SpawnSafety::ViewHeading();
			NiVector3 point = pc->position;
			point.x -= sinf(facing) * kAirBehind;
			point.y -= cosf(facing) * kAirBehind;
			NiVector3 ground = point;
			if (!Traffic::GroundSnap(ground, pc->position.z)) {
				*why = "no ground under the air point";
				return false;
			}
			float lift = s_cfgGlobal.aiFlightHeight + kAirLift;
			point.z = pc->position.z + lift;
			float floor = ground.z + s_cfgGlobal.aiFlightMinGap + kAirLift;
			if (point.z < floor) point.z = floor;
			SpawnSafety::Begin(avoidCombat, avoidTowns);
			if (!SpawnSafety::Clear(point, why)) return false;
			*at = point;
			*heading = facing;
			return true;
		}

		static UInt32 AiAircraftCount()
		{
			UInt32 count = 0;
			for (UInt32 i = 0; i < kMaxAiSessions; i++) {
				const VehicleSessionState& bank = s_aiSessions[i];
				if (!bank.driving || !bank.vehRefID) continue;
				TESForm* form = LookupForm(bank.vehRefID);
				Config* profile = form && form->typeID == kFormType_TESObjectREFR ? ProfileForVehicle((TESObjectREFR*)form) : nullptr;
				if (profile && IsVtolAircraft(*profile)) count++;
			}
			return count;
		}

		static void Announce(TESQuest* quest, const Slot& slot)
		{
			UInt32 messageID = Ref(quest, slot, vMessage);
			TESForm* message = messageID ? LookupForm(messageID) : nullptr;
			const char* text = message ? FormFullName(message) : nullptr;
			if (text && text[0]) CornerMessage(text);
		}

		static void Stamp(TESQuest* quest, Slot& slot, UInt32 leaderDriver, UInt32 leaderVeh)
		{
			double day = 0, timeScale = 0;
			GameDays(&day, &timeScale);
			SetNum(quest, slot, vLastSpawn, day);
			SetNum(quest, slot, vAlive, Traffic::AliveFor(quest->refID));
			SetRef(quest, slot, vLastLeader, leaderDriver);
			QueueEvent(kEnc_Spawn, quest->refID, leaderDriver ? leaderDriver : leaderVeh);
			slot.wasAlive = true;
		}

		static PopulationRules::Category CategoryOf(TESQuest* quest, const Slot& slot)
		{
			return PopulationRules::Resolve((int32_t)Num(quest, slot, vCategory, -1),
				(int32_t)Num(quest, slot, vPlacement, 0), Num(quest, slot, vHostile, 0) != 0);
		}

		//a hunt comes for the player wherever the player stands, town limits hold only passive populations
		static bool Hunts(TESQuest* quest, const Slot& slot)
		{
			return Num(quest, slot, vHostile, 0) != 0 || CategoryOf(quest, slot) == PopulationRules::kHostile;
		}

		using EncounterRefusals::kCapacity;
		using EncounterRefusals::kPlace;
		using EncounterRefusals::kSession;
		using EncounterRefusals::kTransient;

		static UInt32 Refuse(EncounterRefusals::Refusal* out, EncounterRefusals::Kind kind, const char* why)
		{
			if (out) *out = {kind, why};
			return 0;
		}

		//a spawn search refusal as the sentence a command shows, the text lives until the next call
		static const char* Refused(const char* lead, const char* why)
		{
			static char text[128];
			snprintf(text, sizeof(text), "%s: %s.", lead, why);
			return text;
		}

		//hunters, persistent and adopted riders and the hostile, air and water populations keep their own caps,
		//convoys and other groups share the group budget, a lone ambient rider the ordinary one
		static PopulationRules::Budget BudgetOf(TESQuest* quest, const Slot& slot)
		{
			if ((int)Num(quest, slot, vPlacement, 0) == kJourney) return PopulationRules::kBudgetOrdinary;
			PopulationRules::Category category = CategoryOf(quest, slot);
			bool own = Num(quest, slot, vHostile, 0) != 0 || Num(quest, slot, vPersistent, 0) != 0
				|| (int)Num(quest, slot, vPlacement, 0) == kAdopt
				|| (category != PopulationRules::kAmbient && category != PopulationRules::kConvoy);
			if (own) return PopulationRules::kBudgetOwn;
			if (category == PopulationRules::kConvoy || Num(quest, slot, vCount, 1) > 1) return PopulationRules::kBudgetGroup;
			return PopulationRules::kBudgetOrdinary;
		}

		//every rider takes a driver beyond the companion reserve, an ordinary one a slot of the level budget too
		static bool HasBudget(PopulationRules::Budget budget)
		{
			return budget == PopulationRules::kBudgetOrdinary ? Traffic::SpawnBudget() : Traffic::SessionBudget();
		}

		static bool Budget(TESQuest* quest, Slot& slot)
		{
			return HasBudget(BudgetOf(quest, slot));
		}

		//game days until the next convoy may roll, an average of the tier's interval drawn between half and one and a half
		static double s_convoyDue = 0;
		static double ConvoyWaitDays(double timeScale)
		{
			double minutes = PopulationRules::ConvoyMinutes(Traffic::PlayerTier(), Traffic::Density())
				* (0.5 + (double)rand() / ((double)RAND_MAX + 1.0));
			return minutes * 60.0 * (timeScale > 0 ? timeScale : 0) / kSecondsPerDay;
		}

		//groups alive per category over the running listed quests, ai aircraft aloft and ai sessions taken
		static PopulationRules::World Census()
		{
			PopulationRules::World world;
			for (Slot& slot : s_slots) {
				TESQuest* quest = slot.listed ? QuestFor(slot) : nullptr;
				if (!quest || !(quest->questFlags & TESQuest::kFlag_IsRunning) || !quest->scriptEventList) continue;
				if (!slot.varsResolved && !ResolveVars(slot, quest)) continue;
				world.groups[CategoryOf(quest, slot)] += Traffic::GroupsFor(slot.questID);
			}
			world.groupsNear = Traffic::GroupsNear();
			world.groupCap = Traffic::LevelBudgets().groups;
			world.aircraft = AiAircraftCount();
			world.aircraftCap = s_cfgGlobal.aiAircraftMax;
			world.sessionsUsed = AiSessionsInUse();
			world.sessionCap = s_aiSessionCap ? s_aiSessionCap : kMaxAiSessions;
			return world;
		}

		static const char* Refusal(TESQuest* quest, Slot& slot, UInt32 riders, const PopulationRules::World& world)
		{
			PopulationRules::Quest rules;
			rules.category = CategoryOf(quest, slot);
			rules.count = riders;
			rules.budgetClass = BudgetOf(quest, slot);
			rules.budget = Budget(quest, slot);
			return PopulationRules::Refusal(rules, world, s_cfgGlobal.population);
		}

		static double Roll()
		{
			return (double)rand() / ((double)RAND_MAX + 1.0);
		}

		//an actor already riding or waiting beside a ride, hidden, dead or in the camera's view is left alone
		static const char* NotAdoptable(Actor* actor)
		{
			if (!actor || actor->IsDeleted()) return "deleted";
			if (actor->GetDisabled()) return "disabled";
			if (!actor->parentCell) return "no cell";
			if (!actor->GetRefNiNode()) return "no 3d";
			if (actor->GetDead()) return "dead";
			if (RideVehicleForDriver(actor->refID) || Traffic::RideOfRider(actor->refID)) return "already riding";
			if (SpawnSafety::InView(actor)) return "in view";
			return nullptr;
		}

		static bool AdoptActor(TESQuest* quest, Actor* actor, UInt32 vehiclesID, bool shares, UInt32 leaderVeh,
			bool hunts, UInt32* outVehID)
		{
			float heading = actor->rotation.z;
			NiVector3 at = actor->position;
			at.x -= sinf(heading) * kAdoptBehind;
			at.y -= cosf(heading) * kAdoptBehind;
			if (!Traffic::GroundSnap(at, actor->position.z)) return false;
			SpawnSafety::Begin(true, !hunts);
			const char* why = nullptr;
			if (!SpawnSafety::Clear(at, &why)) {
				Log("encounter: %s rider %08X not adopted (%s)", QuestName(quest), actor->refID, why ? why : "unsafe");
				return false;
			}
			TESForm* vehBase = PickFrom(vehiclesID, shares);
			if (!vehBase) return false;
			Traffic::SpawnOptions options;
			options.budget = PopulationRules::kBudgetOwn;
			options.driver = actor;
			UInt32 driverID = 0;
			return Traffic::SpawnRide(at, heading, vehBase, nullptr, quest->refID, leaderVeh, false, outVehID,
				&driverID, &options);
		}

		//placed actors mount vehicles the director puts behind them, the leader first and only once
		//each per squad, followers riding on the leader's tail
		//an owned quest's squad comes from HuntSquads, the rest name a form list of placed actors. positions are kept,
		//an empty entry included, because the adoption bits index them
		static bool Riders(TESQuest* quest, const Slot& slot, std::vector<UInt32>& out)
		{
			out.clear();
			if (HuntSquads::Owns(slot.questID)) {
				for (unsigned id : HuntSquads::Squad(slot.questID)) out.push_back(id);
				return true;
			}
			UInt32 ridersID = Ref(quest, slot, vRiders);
			TESForm* form = ridersID ? LookupForm(ridersID) : nullptr;
			if (!form || form->typeID != kFormType_BGSListForm) return false;
			for (auto node = ((BGSListForm*)form)->list.Head(); node; node = node->next)
				out.push_back(node->data ? node->data->refID : 0);
			return true;
		}

		static void LogRiderTiming(TESQuest* quest, UInt32 index, TESForm* base, const SpawnTiming::Rider& timing, float total)
		{
			bool first = base && timing.vehicle > 0 && std::find(s_timedBases.begin(), s_timedBases.end(), base->refID) == s_timedBases.end();
			if (first) s_timedBases.push_back(base->refID);
			Log("encounter: %s rider %u timing %08X%s, search %.1f clear %.1f vehicle %.1f hull %.1f driver %.1f start %.1f total %.1f ms",
				QuestName(quest), index, base ? base->refID : 0, first ? " first of its model" : "", total - timing.Placed(), timing.clear,
				timing.vehicle, timing.hull, timing.driver, timing.start, total);
		}

		static void LogGroupTiming(TESQuest* quest, UInt32 riders, UInt32 frames, float worst, float sum)
		{
			Log("encounter: %s group timing, %u riders in %u frame%s, worst frame %.1f ms, sum %.1f ms", QuestName(quest), riders,
				frames, frames == 1 ? "" : "s", worst, sum);
			s_timedGroup = true;
		}

		static void LogGroupTiming(TESQuest* quest, UInt32 riders, float ms) { LogGroupTiming(quest, riders, 1, ms, ms); }

		static UInt32 AdoptSquad(TESQuest* quest, Slot& slot, EncounterRefusals::Refusal* refusal)
		{
			SpawnTiming::Clock groupClock;
			UInt32 vehiclesID = Ref(quest, slot, vVehicles);
			std::vector<UInt32> riders;
			if (!Riders(quest, slot, riders) || !vehiclesID) {
				return Refuse(refusal, kSession, "The quest names no rider list or vehicle pool.");
			}
			bool shares = Num(quest, slot, vRideShares, 0) != 0;
			bool hunts = Hunts(quest, slot);
			UInt32 adopted = (UInt32)Num(quest, slot, vAdopted, 0);
			UInt32 index = 0, leaderVeh = 0, leaderDriver = 0, mounted = 0;
			for (; index < riders.size() && index < kMaxAdopted; index++) {
				TESForm* entry = riders[index] ? LookupForm(riders[index]) : nullptr;
				if (!entry || !entry->IsActor()) continue;
				Actor* actor = (Actor*)entry;
				bool done = (adopted >> index) & 1;
				if (index == 0) {
					leaderDriver = actor->refID;
					if (done) {
						leaderVeh = Traffic::RideOfRider(actor->refID);
						if (!leaderVeh) {
							return Refuse(refusal, kSession, "The leader's ride is gone, the squad walks.");
						}
						continue;
					}
					if (!Traffic::SessionBudget()) return Refuse(refusal, kCapacity, "Every driver is already out.");
					if (const char* why = NotAdoptable(actor)) {
						static char message[96];
						snprintf(message, sizeof(message), "The leader is not ready to mount (%s).", why);
						Log("encounter: %s leader %08X not ready (%s)", QuestName(quest), actor->refID, why);
						return Refuse(refusal, kTransient, message);
					}
					if (!AdoptActor(quest, actor, vehiclesID, shares, 0, hunts, &leaderVeh))
						return Refuse(refusal, kTransient, "The leader could not mount.");
					adopted |= 1;
					SetNum(quest, slot, vAdopted, adopted);
					mounted++;
					Log("encounter: %s adopted leader %08X on %08X", QuestName(quest), actor->refID, leaderVeh);
					continue;
				}
				if (done) continue;
				if (!Traffic::SessionBudget()) break;
				if (const char* why = NotAdoptable(actor)) {
					Log("encounter: %s rider %u %08X not ready (%s)", QuestName(quest), index, actor->refID, why);
					continue;
				}
				UInt32 vehID = 0;
				if (!AdoptActor(quest, actor, vehiclesID, shares, leaderVeh, hunts, &vehID)) continue;
				adopted |= 1u << index;
				SetNum(quest, slot, vAdopted, adopted);
				mounted++;
				Log("encounter: %s adopted rider %u %08X on %08X behind %08X", QuestName(quest), index,
					actor->refID, vehID, leaderVeh);
			}
			if (!mounted) return Refuse(refusal, kTransient, "Nobody in the squad was ready to mount.");
			LogGroupTiming(quest, mounted, groupClock.Peek());
			Stamp(quest, slot, leaderDriver, leaderVeh);
			return leaderDriver;
		}

		static bool Gated(TESQuest* quest, Slot& slot, const char** why)
		{
			if (SwitchedOff(slot)) {
				*why = "switched off";
				return true;
			}
			if (slot.var[vGate] >= 0 && Num(quest, slot, vGate, 1) == 0) {
				*why = "gate closed";
				return true;
			}
			return false;
		}

		//a new squad (the quest's own iSpan) rolls once for its machines, the roll and the per rider
		//adoption bits belong to that squad until the next one
		static void AdoptTick()
		{
			for (Slot& slot : s_slots) {
				if (!slot.listed) continue;
				TESQuest* quest = QuestFor(slot);
				if (!quest || !(quest->questFlags & TESQuest::kFlag_IsRunning) || !quest->scriptEventList) continue;
				if (!slot.varsResolved && !ResolveVars(slot, quest)) continue;
				if ((int)Num(quest, slot, vPlacement, 0) != kAdopt) continue;
				const char* why = "";
				if (Gated(quest, slot, &why)) continue;
				if (TrafficGates::AdoptionHeld(HuntSquads::Owns(slot.questID))) continue;
				int span = (int)Num(quest, slot, vSpan, 0);
				int rolled = (int)Num(quest, slot, vRolledSpan, 0);
				if (span != rolled) {
					double chance = Num(quest, slot, vMountedChance, 0);
					bool rides = chance > 0 && (double)rand() / (double)RAND_MAX < chance;
					SetNum(quest, slot, vRolledSpan, span);
					SetNum(quest, slot, vMounted, rides ? 2 : 1);
					SetNum(quest, slot, vAdopted, 0);
					Log("encounter: %s squad %d %s (chance %.2f)", QuestName(quest), span,
						rides ? "rides" : "walks", chance);
				}
				if ((int)Num(quest, slot, vMounted, 0) != 2) continue;
				if (!Traffic::WorldAllowed()) continue;
				//a new squad leader counts against its category, riders already mounted keep riding
				if (!((UInt32)Num(quest, slot, vAdopted, 0) & 1)) {
					std::vector<UInt32> riders;
					UInt32 size = 0;
					if (Riders(quest, slot, riders))
						for (UInt32 id : riders) size += id != 0;
					const char* full = Refusal(quest, slot, size, Census());
					if (full && !slot.held) Log("encounter: %s squad %d held (%s)", QuestName(quest), span, full);
					slot.held = full != nullptr;
					if (full) continue;
				}
				AdoptSquad(quest, slot, nullptr);
			}
		}

		//timed spawns keep clear of fights, a command spawns into one when asked to
		//a journey encounter's books once a rider has set out on one of its trips
		static void NoteTrip(TESQuest* quest, Slot& slot, UInt32 rider)
		{
			double day = 0, scale = 0;
			GameDays(&day, &scale);
			SetNum(quest, slot, vLastSpawn, day);
			SetNum(quest, slot, vAlive, 1);
			SetRef(quest, slot, vLastLeader, rider);
			QueueEvent(kEnc_Spawn, quest->refID, rider);
			slot.wasAlive = true;
		}

		//the journey encounter that draws its riders from the same pool takes this rider onto one of its trips, zero where
		//it is switched off, full, or has no trip in reach
		static UInt32 RideTrip(UInt32 driversID, TESForm* vehicleBase, TESForm* riderBase, bool avoidCombat)
		{
			if (!driversID || !vehicleBase || !riderBase) return 0;
			for (Slot& slot : s_slots) {
				TESQuest* quest = slot.listed ? QuestFor(slot) : nullptr;
				if (!quest || !(quest->questFlags & TESQuest::kFlag_IsRunning) || !quest->scriptEventList) continue;
				if (!slot.varsResolved && !ResolveVars(slot, quest)) continue;
				if ((int)Num(quest, slot, vPlacement, 0) != kJourney || Ref(quest, slot, vDrivers) != driversID) continue;
				const char* why = nullptr;
				if (Gated(quest, slot, &why) || !RiderJourneys::Room(&why)) continue;
				unsigned rider = 0;
				if (!RiderJourneys::Spawn(quest->refID, vehicleBase, riderBase, !avoidCombat, rider)) continue;
				NoteTrip(quest, slot, rider);
				return rider;
			}
			return 0;
		}

		//a group placed over successive frames: the leader on the frame it fires, then a frame's budget of followers at a
		//time on the frames after, the quest stamped and announced once the last has its turn
		struct Column {
			UInt32 questID = 0;
			const char* why = "";
			UInt32 count = 0, next = 0, spawned = 0;
			PopulationRules::Budget budgetClass = PopulationRules::kBudgetOrdinary;
			UInt32 vehiclesID = 0, driversID = 0, escortsID = 0, escortDriversID = 0, destinationsID = 0, passengersID = 0;
			SInt32 passengersWanted = 0;
			bool persistent = false, hostile = false, hunts = false, shares = false, airborne = false, fromCensus = false;
			bool avoidCombat = false, avoidTowns = false, borrowed = false, marked = false;
			//its placement took a SpawnSafety snapshot, each later frame takes a fresh one
			bool safety = false;
			float leash = 0, bailHull = 0, haltSeconds = 0;
			UInt32 roadCount = 0;
			RouteAccess::Group roadGroup;
			CensusRiders::Plan census;
			//a census rider's bases by id, a leveled base can go between frames
			UInt32 censusDrivers[CensusRiders::kMaxRiders] = {}, censusVehicles[CensusRiders::kMaxRiders] = {};
			TESForm* leaderBase = nullptr;
			TESForm* leadTrailer = nullptr;
			NiVector3 at;
			float heading = 0;
			PatrolRoads::Placement roadLead;
			RideDestinations::Destination destination;
			UInt32 leaderVeh = 0, leaderDriver = 0;
			float columnBack = 0, aheadRadius = 0;
			SpawnTiming::Clock groupClock, riderClock;
			UInt32 frames = 0;
			float worst = 0, sum = 0;
		};
		static Column s_column;

		//what only the leader's turn searches
		struct LeaderSearch {
			const SpawnPoints::Marker* markers = nullptr;
			UInt32 markerCount = 0;
			const PatrolRoads::Placement* roadPoints = nullptr;
			TESObjectREFR* borrowed = nullptr;
		};

		enum RiderOutcome {
			kRode,
			kSkipped,
			kEnded,
			kRefused
		};
		enum ColumnStep {
			kColumnPlaced,
			kColumnStaged,
			kColumnRefused
		};

		static RiderOutcome RefuseRider(EncounterRefusals::Refusal* out, EncounterRefusals::Kind kind, const char* why)
		{
			Refuse(out, kind, why);
			return kRefused;
		}

		//one rider of the column, the leader with its search
		static RiderOutcome SpawnRider(Column& c, TESQuest* quest, Slot& slot, UInt32 i, const LeaderSearch* lead,
			EncounterRefusals::Refusal* refusal)
		{
			const PopulationRules::Budget budgetClass = c.budgetClass;
			const UInt32 vehiclesID = c.vehiclesID, driversID = c.driversID, escortsID = c.escortsID;
			const UInt32 escortDriversID = c.escortDriversID, destinationsID = c.destinationsID, passengersID = c.passengersID;
			const SInt32 passengersWanted = c.passengersWanted;
			const bool persistent = c.persistent, hostile = c.hostile, hunts = c.hunts, shares = c.shares;
			const bool airborne = c.airborne, fromCensus = c.fromCensus, avoidCombat = c.avoidCombat, avoidTowns = c.avoidTowns;
			const float leash = c.leash, bailHull = c.bailHull, haltSeconds = c.haltSeconds;
			const UInt32 roadCount = c.roadCount;
			const RouteAccess::Group& roadGroup = c.roadGroup;
			CensusRiders::Plan census = c.census;
			for (UInt32 k = 0; k < CensusRiders::kMaxRiders; k++) {
				census.drivers[k] = c.censusDrivers[k] ? LookupForm(c.censusDrivers[k]) : nullptr;
				census.vehicles[k] = c.censusVehicles[k] ? LookupForm(c.censusVehicles[k]) : nullptr;
			}
			TESForm* leaderBase = c.leaderBase;
			TESForm* leadTrailer = c.leadTrailer;
			TESObjectREFR* borrowed = lead ? lead->borrowed : nullptr;
			const SpawnPoints::Marker* markers = lead ? lead->markers : nullptr;
			const UInt32 markerCount = lead ? lead->markerCount : 0;
			const PatrolRoads::Placement* roadPoints = lead ? lead->roadPoints : nullptr;
			NiVector3& at = c.at;
			float& heading = c.heading;
			PatrolRoads::Placement& roadLead = c.roadLead;
			RideDestinations::Destination& destination = c.destination;
			UInt32& leaderVeh = c.leaderVeh;
			UInt32& leaderDriver = c.leaderDriver;
			float& columnBack = c.columnBack;
			float& aheadRadius = c.aheadRadius;
			UInt32& spawned = c.spawned;
			SpawnTiming::Clock& riderClock = c.riderClock;
			if (i) riderClock = SpawnTiming::Clock();
			if (!HasBudget(budgetClass)) {
				if (!i) return RefuseRider(refusal, kCapacity, "Every driver is already out.");
				Log("encounter: %s rider %u refused, every driver is already out", QuestName(quest), i);
				return kEnded;
			}
			UInt32 vehPool = i && escortsID ? escortsID : vehiclesID;
			UInt32 driverPool = i && escortDriversID ? escortDriversID : driversID;
			TESForm* vehBase = roadCount           ? (RideShares::RideAllowed(roadGroup.forms[i]) ? LookupForm(roadGroup.forms[i]) : nullptr)
				: i == 0 && leaderBase             ? leaderBase
				: fromCensus && census.vehicles[i] ? census.vehicles[i]
												   : PickFrom(vehPool, shares);
			//an ambient rider in a worldspace with its own sRiders comes from that pool
			TESForm* worldRider = CategoryOf(quest, slot) == PopulationRules::kAmbient ? WorldProfiles::PickRider() : nullptr;
			TESForm* driverBase = fromCensus && census.drivers[i] ? census.drivers[i]
				: worldRider                                      ? worldRider
																  : PickFrom(driverPool, false);
			Traffic::SpawnOptions options;
			SpawnTiming::Rider timing;
			options.timing = &timing;
			options.budget = budgetClass;
			//a passive rider never appears among people who would attack it, an ambient one sends a neutral trader there
			options.welcomeOnly = !hostile && !hunts;
			TESForm* neutral = options.welcomeOnly && !leaderVeh && CategoryOf(quest, slot) == PopulationRules::kAmbient
				? NeutralRider()
				: nullptr;
			if (neutral && UnwelcomeHere()) driverBase = neutral;
			if (fromCensus && census.drivers[i]) {
				options.orders = RiderOrders::Orders();
				options.fuelShare = WorldProfiles::FactionFuelShare();
			}
			options.airborne = airborne;
			if (hostile) {
				options.huntTargetID = kPlayerRefID;
				options.leash = leash;
				Config* profile = vehBase ? ProfileForForm(vehBase->refID) : nullptr;
				options.bailHull = profile && IsVtolAircraft(*profile) ? 0 : bailHull;
			}
			//a road group's lead carries its crew in the passenger seats a real body can hold
			if (!i && roadCount && passengersID && passengersWanted > 0) {
				Config* profile = vehBase ? ProfileForForm(vehBase->refID) : nullptr;
				UInt32 crew = RideCrewsPolicy::CrewSize(passengersWanted, profile ? NpcPassengers::Seats(*profile) : 0);
				TESForm* crewBase = crew ? PickFrom(passengersID, false) : nullptr;
				if (crewBase) {
					options.passengers = crewBase;
					options.passengerCount = crew;
				}
				if (!crewBase || crew < (UInt32)passengersWanted)
					Log("encounter: %s lead %08X seats %u of its %d passengers", QuestName(quest), vehBase ? vehBase->refID : 0,
						crewBase ? crew : 0, passengersWanted);
			}
			UInt32 vehID = 0, driverID = 0;
			if (i == 0 && borrowed) {
				Config* profile = ProfileForVehicle(borrowed);
				if (hostile) options.bailHull = profile && IsVtolAircraft(*profile) ? 0 : bailHull;
				if (!Traffic::BorrowRide(borrowed, driverBase, quest->refID, persistent, &options, &driverID))
					return RefuseRider(refusal, kTransient, "The borrowed vehicle is taken, wrecked or already ridden.");
				leaderVeh = borrowed->refID;
				leaderDriver = driverID;
				aheadRadius = VehicleDelivery::FootprintRadius(borrowed->baseForm);
				spawned++;
				return kRode;
			}
			if (!vehBase) return kEnded;
			//each follower sits clear of the footprint of the rider ahead of it
			float radius = VehicleDelivery::FootprintRadius(vehBase);
			float spacing = leaderVeh ? (std::max)(kSpacing, aheadRadius + radius + kColumnGap) : 0;
			float placedBack = 0;
			//the point or its footprint was refused, a point elsewhere may still pass
			bool refused = false;
			auto spawnAt = [&](float back, bool tested, float search, bool exact) {
				NiVector3 point = at;
				float facing = heading;
				PatrolRoads::Placement onRoad = roadLead;
				if (roadCount && !PatrolRoads::Access(onRoad).Allows(RouteAccess::VehicleClass(vehBase->refID))) return false;
				if (roadCount && back > 0) {
					if (!PatrolRoads::Behind(roadLead, back, &onRoad)) {
						refused = true;
						return false;
					}
					point = onRoad.at;
					facing = onRoad.heading;
				} else {
					point.x -= sinf(heading) * back;
					point.y -= cosf(heading) * back;
					if (back > 0 && !airborne) Traffic::GroundSnap(point, at.z);
				}
				//a retry, and every follower of a marker group, never starts from a point in view or in danger
				const char* why = nullptr;
				if (tested && (SpawnSafety::PointInView(point) || !SpawnSafety::Clear(point, &why))) {
					Log("encounter: %s rider %u at %.0f back skipped (%s)", QuestName(quest), i, back,
						why ? why : "in view");
					refused = true;
					return false;
				}
				options.clearSearch = search;
				options.exactFootprint = exact;
				//a patrol ride stands on its road at the road's own grade, never searched off it for flat ground
				options.groundTilt = roadCount ? PatrolRoads::kGroundTilt : 0;
				options.trailer = leaderVeh ? nullptr : leadTrailer;
				if (!leaderVeh)
					destination = roadCount ? SpawnSafety::DestinationAt(roadLead.destinationID)
											: SpawnSafety::Destination(destinationsID, point);
				options.destination = destination;
				placedBack = back;
				bool ok = Traffic::SpawnRide(point, facing, vehBase, driverBase, quest->refID, leaderVeh,
					persistent, &vehID, &driverID, &options);
				if (!ok && Traffic::ResidentsRefused() && neutral && driverBase != neutral) {
					NoteUnwelcome();
					Log("encounter: %s rider is unwelcome there, a neutral trader rides instead", QuestName(quest));
					driverBase = neutral;
					ok = Traffic::SpawnRide(point, facing, vehBase, driverBase, quest->refID, leaderVeh,
						persistent, &vehID, &driverID, &options);
				}
				refused = !ok && Traffic::PlacementRefused();
				if (ok && roadCount && !PatrolRoads::Bind(vehID, onRoad)) {
					StopRideByVehicle(vehID, false);
					Log("encounter: %s vehicle %08X stopped, patrol binding refused", QuestName(quest), vehID);
					return false;
				}
				if (ok && roadCount) PatrolHalts::Join(leaderVeh ? leaderVeh : vehID, vehID, haltSeconds);
				return ok;
			};
			//the leader must ride or the group does not spawn, a follower that fails is
			//undone on its own and the rest still ride
			//a follower looks wider and further back before it is dropped level at its column spot
			bool follower = leaderVeh && !airborne;
			bool marked = c.marked;
			bool rode = false;
			if (!leaderVeh && marked) {
				//the leader holds the footprint of the first hidden safe marker, facing the marker's heading
				SpawnPoints::Tally tally;
				auto place = [&](const SpawnPoints::Marker& m) {
					at = NiVector3(m.x, m.y, m.z);
					heading = m.heading;
					if (spawnAt(0, false, 0, true)) return SpawnPoints::kPlaced;
					return refused ? SpawnPoints::kRefused : SpawnPoints::kFailed;
				};
				int32_t won = SpawnPoints::FirstPlaced(markers, markerCount, SpawnSafety::MarkerInView,
					SpawnSafety::MarkerUnsafe, place, tally);
				Log("encounter: %s marker search, %s", QuestName(quest), SpawnPoints::Describe(tally));
				if (won < 0) return RefuseRider(refusal, kTransient, "No marker passed, the log names why.");
				rode = true;
			} else if (!leaderVeh && roadCount) {
				//the leader holds the footprint of the first road point that passes, facing along the road
				UInt32 tried = 0;
				while (tried < roadCount && !rode) {
					roadLead = roadPoints[tried++];
					if (!PatrolRoads::Access(roadLead).AllowsAll(roadGroup.classes)) continue;
					at = roadLead.at;
					heading = roadLead.heading;
					rode = spawnAt(0, false, kRoadClearSearch, true);
					if (!rode && !refused) break;
				}
				Log("encounter: %s road search, %u of %u points tried", QuestName(quest), tried, roadCount);
				if (!rode) return RefuseRider(refusal, kTransient, "No patrol road point passed, the log names why.");
			} else rode = spawnAt(columnBack + spacing, marked || roadCount, roadCount ? kRoadClearSearch : 0, follower);
			if (!rode && follower && refused) {
				SpawnSafety::Begin(avoidCombat, avoidTowns);
				rode = spawnAt(columnBack + spacing, true, roadCount ? kRoadClearSearch : kFollowerClearSearch, true);
				for (UInt32 step = 1; !rode && step <= kFollowerStepBacks && refused; step++)
					rode = spawnAt(columnBack + spacing * (1 + step), true, roadCount ? kRoadClearSearch : 0, true);
				if (rode) Log("encounter: %s rider %u placed off its column spot", QuestName(quest), i);
				else if (refused) rode = spawnAt(columnBack + spacing, marked || roadCount, roadCount ? kRoadClearSearch : 0, roadCount != 0);
			}
			LogRiderTiming(quest, i, vehBase, timing, riderClock.Peek());
			if (!rode) {
				const char* last = Traffic::LastRefusal();
				Log("encounter: %s rider %u could not spawn (%s)", QuestName(quest), i, last ? last : "no reason");
				return leaderVeh ? kSkipped : kEnded;
			}
			if (!leaderVeh) {
				leaderVeh = vehID;
				leaderDriver = driverID;
			}
			columnBack = placedBack;
			aheadRadius = !i && leadTrailer ? (std::max)(radius, TowedRigs::Reach(vehBase->refID, leadTrailer->refID)) : radius;
			spawned++;
			return kRode;
		}

		//the column's riders up to this frame's budget, each frame's time logged
		static ColumnStep Advance(Column& c, TESQuest* quest, Slot& slot, const LeaderSearch* lead,
			EncounterRefusals::Refusal* refusal)
		{
			SpawnTiming::Clock stage;
			const UInt32 first = c.next;
			const UInt32 budget = s_cfgGlobal.groupSpawnsPerFrame ? s_cfgGlobal.groupSpawnsPerFrame : c.count;
			while (c.next < c.count && c.next - first < budget) {
				RiderOutcome outcome = SpawnRider(c, quest, slot, c.next, c.next ? nullptr : lead, refusal);
				c.next++;
				if (outcome == kRefused) return kColumnRefused;
				if (outcome == kEnded) c.next = c.count;
			}
			//the leader's frame counts the group's planning
			float ms = first ? stage.Peek() : c.groupClock.Peek();
			c.frames++;
			c.sum += ms;
			c.worst = (std::max)(c.worst, ms);
			s_timedGroup = true;
			if (c.count > 1)
				Log("encounter: %s stage %u, riders %u to %u of %u, %u placed, %.1f ms", QuestName(quest), c.frames, first + 1,
					c.next, c.count, c.spawned, ms);
			return c.next < c.count ? kColumnStaged : kColumnPlaced;
		}

		static UInt32 FinishColumn(Column& c, TESQuest* quest, Slot& slot)
		{
			CensusRiders::Spawned(c.census);
			Stamp(quest, slot, c.leaderDriver, c.leaderVeh);
			if (CategoryOf(quest, slot) == PopulationRules::kConvoy) {
				double day = 0, scale = 0;
				if (GameDays(&day, &scale)) s_convoyDue = day + ConvoyWaitDays(scale);
			}
			if (c.hostile) Announce(quest, slot);
			Log("encounter: %s fired (%s), %u of %u riders, leader driver %08X%s%s%s", QuestName(quest), c.why,
				c.spawned, c.count, c.leaderDriver, c.hostile ? ", hostile" : "", c.airborne ? ", airborne" : "",
				c.borrowed ? ", borrowed" : "");
			LogGroupTiming(quest, c.spawned, c.frames, c.worst, c.sum);
			if (c.destination.refID)
				Log("encounter: %s rides for %08X, parks within %.0f of %.0f/%.0f", QuestName(quest), c.destination.refID,
					c.destination.radius, c.destination.x, c.destination.y);
			return c.leaderDriver ? c.leaderDriver : c.leaderVeh;
		}

		//why a staged column stops short, null while it may go on
		static const char* ColumnBroken(const Column& c, TESQuest* quest)
		{
			if (!quest) return "its quest is gone";
			if (!(quest->questFlags & TESQuest::kFlag_IsRunning)) return "its quest stopped";
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell || pc->parentCell->IsInterior() || !Traffic::Enabled()) return "the player left the open world";
			TESForm* form = LookupForm(c.leaderVeh);
			TESObjectREFR* leader = form && (form->typeID == kFormType_TESObjectREFR || form->IsActor()) ? (TESObjectREFR*)form : nullptr;
			if (!leader || !leader->parentCell || !Traffic::Tracks(c.leaderVeh)) return "its leader is gone";
			return nullptr;
		}

		static void StepColumn()
		{
			if (!s_column.questID) return;
			Slot* slot = SlotForQuestID(s_column.questID);
			TESQuest* quest = slot ? QuestFor(*slot) : nullptr;
			if (const char* broken = ColumnBroken(s_column, quest)) {
				Log("encounter: %08X group stops at %u of %u riders, %s", s_column.questID, s_column.spawned, s_column.count, broken);
				if (quest) FinishColumn(s_column, quest, *slot);
				s_column = Column();
				return;
			}
			if (s_column.safety) SpawnSafety::Begin(s_column.avoidCombat, s_column.avoidTowns);
			if (Advance(s_column, quest, *slot, nullptr, nullptr) == kColumnStaged) return;
			if (!s_column.questID) return;
			FinishColumn(s_column, quest, *slot);
			s_column = Column();
		}

		static UInt32 Fire(TESQuest* quest, Slot& slot, const char* why, bool avoidCombat, EncounterRefusals::Refusal* refusal)
		{
			int placement = (int)Num(quest, slot, vPlacement, 0);
			SpawnTiming::Clock groupClock, riderClock;
			if (placement == kAdopt) return AdoptSquad(quest, slot, refusal);
			if (s_column.questID) return Refuse(refusal, kTransient, "A group is still arriving.");
			UInt32 driversID = Ref(quest, slot, vDrivers);
			UInt32 vehiclesID = Ref(quest, slot, vVehicles);
			UInt32 escortsID = Ref(quest, slot, vEscorts);
			UInt32 escortDriversID = Ref(quest, slot, vEscortDrivers);
			UInt32 borrowID = Ref(quest, slot, vBorrow);
			if (!vehiclesID && !borrowID) return Refuse(refusal, kSession, "The encounter names no vehicle pool.");
			UInt32 count = (UInt32)Num(quest, slot, vCount, 1);
			if (count < 1) count = 1;
			if (count > kMaxRiders) count = kMaxRiders;
			bool persistent = Num(quest, slot, vPersistent, 0) != 0;
			bool hostile = Num(quest, slot, vHostile, 0) != 0;
			bool hunts = Hunts(quest, slot);
			//a road group brings the riders its quest's sizing draws, never more than it names
			if (placement == kRoads && !hostile && !hunts && BudgetOf(quest, slot) == PopulationRules::kBudgetGroup) {
				UInt32 named = count;
				double roll = Roll();
				int32_t sizing = (int32_t)Num(quest, slot, vSizing, PopulationRules::kSizeConvoy);
				count = PopulationRules::GroupRiders(sizing, Traffic::ConvoySizes(), count, roll);
				const auto& sizes = Traffic::ConvoySizes();
				Log("encounter: %s group brings %u of %u riders, sizing %d, roll %.2f over %.0f/%.0f/%.0f/%.0f", QuestName(quest), count,
					named, sizing, roll, sizes.weights[0], sizes.weights[1], sizes.weights[2], sizes.weights[3]);
			}
			//a hunt goes where its target is and a road patrol starts anywhere along its road, town streets included
			bool avoidTowns = !hunts && placement != kRoads;
			float leash = (float)Num(quest, slot, vLeash, 0);
			float bailHull = (float)Num(quest, slot, vBailHull, 0);
			bool shares = Num(quest, slot, vRideShares, 0) != 0;
			if (placement == kJourney) {
				unsigned rider = 0;
				TESForm* vehicleBase = PickFrom(vehiclesID, shares);
				TESForm* neutral = !hostile && !hunts ? NeutralRider() : nullptr;
				TESForm* driverBase = neutral && UnwelcomeHere() ? neutral : PickFrom(driversID, false);
				UInt32 questID = quest->refID;
				const char* error = nullptr;
				EncounterRefusals::Kind kind = kTransient;
				bool started = RiderJourneys::Spawn(questID, vehicleBase, driverBase, !avoidCombat, rider, &error, &kind);
				if (!started && RiderJourneys::ResidentsRefused() && neutral && driverBase != neutral) {
					NoteUnwelcome();
					Log("encounter: %s rider is unwelcome on that trip, a neutral trader rides instead", QuestName(quest));
					started = RiderJourneys::Spawn(questID, vehicleBase, neutral, !avoidCombat, rider, &error, &kind);
				}
				if (!started) return Refuse(refusal, kind, error);
				NoteTrip(quest, slot, rider);
				LogGroupTiming(quest, 1, groupClock.Peek());
				return rider;
			}
			NiVector3 at;
			float heading = 0;
			bool placed = false;
			bool airborne = false;
			TESObjectREFR* borrowed = nullptr;
			if (borrowID) {
				UInt32 refID = WorldDistribution::PlacedRefForBase(borrowID);
				TESForm* form = refID ? LookupForm(refID) : nullptr;
				borrowed = form && form->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)form : nullptr;
				if (!borrowed || !borrowed->parentCell) return Refuse(refusal, kPlace, "The borrowed vehicle is not placed in the world.");
				at = borrowed->position;
				heading = borrowed->rotation.z;
				SpawnSafety::Begin(avoidCombat, avoidTowns);
				placed = true;
			} else if (placement == kAir) {
				if (AiAircraftCount() >= s_cfgGlobal.aiAircraftMax) return Refuse(refusal, kCapacity, "Enough ai aircraft are aloft already.");
				const char* air = nullptr;
				if (!AirPlacement(&at, &heading, avoidCombat, !hunts, &air))
					return Refuse(refusal, kTransient, air ? Refused("No clear air behind the player", air) : "No clear air behind the player.");
				placed = true;
				airborne = true;
			}
			//a population on authored roads spawns on one, the column behind its leader along the same road
			PatrolRoads::Placement roadPoints[kRoadTries];
			PatrolRoads::Placement roadLead;
			UInt32 roadCount = 0;
			RouteAccess::Group roadGroup;
			UInt32 trailersID = 0;
			bool towing = false;
			TESForm* leadTrailer = nullptr;
			if (!placed && placement == kRoads) {
				static_assert(kMaxRiders == RouteAccess::kMaxGroup, "route roster covers the encounter cap");
				auto leaders = RouteAccess::Capture(vehiclesID, shares);
				//now and then a group is led by a ride from its leader pool, where the road admits one
				if (UInt32 leadersID = Ref(quest, slot, vLeaders); leadersID && Roll() < Num(quest, slot, vLeaderChance, 0)) {
					auto special = RouteAccess::Capture(leadersID, shares);
					if (special.classes) leaders = special;
				}
				//now and then the lead draws a trailer, a vehicle from the pool that can tow one
				trailersID = Ref(quest, slot, vTrailers);
				if (trailersID && !hostile && !hunts && Roll() < Num(quest, slot, vTrailerChance, 0)) {
					auto tugs = TowedRigs::Tugs(leaders, trailersID);
					towing = tugs.classes != 0;
					if (towing) leaders = tugs;
					else Log("encounter: %s rolled a trailer, no vehicle in its pool can tow one", QuestName(quest));
				}
				auto escorts = count > 1 ? RouteAccess::Capture(escortsID ? escortsID : vehiclesID, shares) : RouteAccess::Pool{};
				if (!leaders.classes || (count > 1 && !escorts.classes))
					return Refuse(refusal, kSession, "No eligible vehicle in the patrol's leader or escort pool.");
				SpawnSafety::Begin(avoidCombat, avoidTowns);
				const char* roadWhy = nullptr;
				EncounterRefusals::Kind roadKind = kPlace;
				roadCount = PatrolRoads::Candidates(Ref(quest, slot, vDestinations), Traffic::SpawnDistance(), Traffic::RetireDistance() * kRoadReachShare,
					kRoadColumn * (count - 1 + kFollowerStepBacks + (towing ? 1 : 0)), roadPoints, kRoadTries, leaders.classes, escorts.classes, &roadWhy, &roadKind);
				if (!roadCount) return Refuse(refusal, roadKind, roadWhy);
				if (!RouteAccess::Plan(leaders, escorts, PatrolRoads::Access(roadPoints[0]), count, roadGroup))
					return Refuse(refusal, kTransient, "The patrol's vehicle pools changed while choosing its route.");
				//the lead draws its trailer only where a road point admits the rig, tug and trailer both
				if (towing) {
					TESForm* trailer = LookupForm(TowedRigs::TrailerFor(roadGroup.forms[0], trailersID));
					UInt32 rig = trailer ? roadGroup.classes | TowedRigs::TrailerClass(trailer->refID) : 0;
					bool admitted = false;
					for (UInt32 r = 0; r < roadCount && trailer && !admitted; r++) admitted = PatrolRoads::Access(roadPoints[r]).AllowsAll(rig);
					if (admitted) {
						leadTrailer = trailer;
						roadGroup.classes = rig;
						Log("encounter: %s lead %08X draws %08X", QuestName(quest), roadGroup.forms[0], trailer->refID);
					} else Log("encounter: %s lead %08X rides without a trailer, no road point admits the rig", QuestName(quest), roadGroup.forms[0]);
				}
				placed = true;
			}
			//the leader tries every marker in the band in turn, none passing waits like the road search
			SpawnPoints::Marker markers[SpawnPoints::kMaxMarkers];
			UInt32 markerCount = 0;
			if (!placed && placement == kMarkers) {
				markerCount = SpawnSafety::MarkerBand(Ref(quest, slot, vMarkers), Traffic::SpawnDistance(), Traffic::EncounterReach(), markers);
				if (!markerCount) return Refuse(refusal, kPlace, "No marker within reach.");
				SpawnSafety::Begin(avoidCombat, avoidTowns);
				placed = true;
			}
			//an ordinary road rider is someone placed around the player, the encounter's own pools where nobody is
			PopulationRules::Budget budgetClass = BudgetOf(quest, slot);
			CensusRiders::Plan census;
			bool fromCensus = !placed && placement != kJourney && budgetClass == PopulationRules::kBudgetOrdinary
				&& CategoryOf(quest, slot) == PopulationRules::kAmbient && CensusRiders::Choose(kMaxRiders, &census);
			if (fromCensus) {
				count = census.count;
				budgetClass = census.budget;
				Log("encounter: %s census rider, %s", QuestName(quest), CensusRiders::Describe(census));
			}
			//a convoy called up by command rides on the session cap alone, the natural convoy slot stays the director's
			if (budgetClass == PopulationRules::kBudgetGroup && why && !strcmp(why, "command")) budgetClass = PopulationRules::kBudgetOwn;
			//the leader's base is picked first so the spawn search can hold its footprint
			TESForm* leaderBase = nullptr;
			if (!placed) {
				leaderBase = fromCensus && census.vehicles[0] ? census.vehicles[0] : PickFrom(vehiclesID, shares);
				//a lone road rider on a ride a journey can take rides a mapped trip where one is in reach, it wanders only where none is
				if (count == 1 && !hostile && !hunts && !borrowID && budgetClass == PopulationRules::kBudgetOrdinary
					&& CategoryOf(quest, slot) == PopulationRules::kAmbient && RiderJourneys::Takes(leaderBase)) {
					TESForm* tripRider = fromCensus && census.drivers[0] ? census.drivers[0] : PickFrom(driversID, false);
					if (UInt32 rider = RideTrip(driversID, leaderBase, tripRider, avoidCombat)) {
						if (fromCensus) CensusRiders::Spawned(census);
						Log("encounter: %s rider %08X rides a mapped trip", QuestName(quest), rider);
						return rider;
					}
				}
				//a road rider no trip took rides a patrol road that admits its ride, it roams only where none is in reach
				if (leaderBase && !hostile && !hunts && !borrowID && CategoryOf(quest, slot) == PopulationRules::kAmbient) {
					RouteAccess::Pool lead, escorts;
					lead.forms.push_back(leaderBase->refID);
					lead.classes = RouteAccess::VehicleClass(leaderBase->refID);
					for (UInt32 i = 1; i < count; i++) {
						TESForm* escort = fromCensus && census.vehicles[i] ? census.vehicles[i] : leaderBase;
						escorts.forms.push_back(escort->refID);
						escorts.classes |= RouteAccess::VehicleClass(escort->refID);
					}
					SpawnSafety::Begin(avoidCombat, avoidTowns);
					const char* roadWhy = "its ride is of no class a road admits";
					roadCount = lead.classes ? PatrolRoads::Candidates(Ref(quest, slot, vDestinations), Traffic::SpawnDistance(),
												   Traffic::RetireDistance() * kRoadReachShare, kRoadColumn * (count - 1 + kFollowerStepBacks), roadPoints,
												   kRoadTries, lead.classes, escorts.classes, &roadWhy)
											 : 0;
					if (roadCount && !RouteAccess::Plan(lead, escorts, PatrolRoads::Access(roadPoints[0]), count, roadGroup)) {
						roadCount = 0;
						roadWhy = "no road point admits its ride";
					}
					placed = roadCount != 0;
					if (!placed) Log("encounter: %s rider takes no patrol road and roams: %s", QuestName(quest), roadWhy);
				}
			}
			if (!placed) {
				//a hunter spawns inside the leash it would lose the player at
				float chase = leash > 100.0f ? leash : s_cfgGlobal.chaseLeash;
				float reach = hostile ? chase * kLeashSpawnShare : 0;
				float bearing = 0;
				if (!Traffic::FindEncounterSpawn(&at, &bearing, avoidCombat, leaderBase, reach, !hunts)) {
					const char* last = Traffic::LastRefusal();
					return Refuse(refusal, Traffic::LastRefusalKind(),
						last ? Refused("No spawn point within reach", last) : "No ground to spawn on within reach.");
				}
				heading = Traffic::RoadHeadingAt(at, bearing + 3.14159265f);
			}
			Column c;
			c.questID = quest->refID;
			c.why = why ? why : "";
			c.count = count;
			c.budgetClass = budgetClass;
			c.vehiclesID = vehiclesID;
			c.driversID = driversID;
			c.escortsID = escortsID;
			c.escortDriversID = escortDriversID;
			UInt32 destinationsID = Ref(quest, slot, vDestinations);
			float haltSeconds = (float)Num(quest, slot, vHaltSeconds, 0);
			UInt32 passengersID = Ref(quest, slot, vPassengers);
			SInt32 passengersWanted = (SInt32)Num(quest, slot, vPassengerCount, 0);
			c.destinationsID = destinationsID;
			c.passengersID = passengersID;
			c.passengersWanted = passengersWanted;
			c.haltSeconds = haltSeconds;
			c.persistent = persistent;
			c.hostile = hostile;
			c.hunts = hunts;
			c.shares = shares;
			c.airborne = airborne;
			c.fromCensus = fromCensus;
			c.avoidCombat = avoidCombat;
			c.avoidTowns = avoidTowns;
			c.borrowed = borrowed != nullptr;
			c.marked = markerCount > 0;
			c.safety = borrowed || markerCount || roadCount;
			c.leash = leash;
			c.bailHull = bailHull;
			c.roadCount = roadCount;
			c.roadGroup = roadGroup;
			c.census = census;
			for (UInt32 k = 0; k < CensusRiders::kMaxRiders; k++) {
				c.censusDrivers[k] = census.drivers[k] ? census.drivers[k]->refID : 0;
				c.censusVehicles[k] = census.vehicles[k] ? census.vehicles[k]->refID : 0;
			}
			c.leaderBase = leaderBase;
			c.leadTrailer = leadTrailer;
			c.at = at;
			c.heading = heading;
			c.groupClock = groupClock;
			c.riderClock = riderClock;
			LeaderSearch lead;
			lead.markers = markers;
			lead.markerCount = markerCount;
			lead.roadPoints = roadPoints;
			lead.borrowed = borrowed;
			ColumnStep step = Advance(c, quest, slot, &lead, refusal);
			if (step == kColumnRefused) return 0;
			if (!c.spawned) return Refuse(refusal, kTransient, "The encounter could not spawn.");
			if (step == kColumnPlaced) return FinishColumn(c, quest, slot);
			Log("encounter: %s leader driver %08X rides, %u more riders follow, %u a frame", QuestName(quest), c.leaderDriver,
				c.count - c.next, s_cfgGlobal.groupSpawnsPerFrame);
			c.leaderBase = c.leadTrailer = nullptr;
			s_column = c;
			return c.leaderDriver ? c.leaderDriver : c.leaderVeh;
		}

		//running with locals, switched on, gate open, room in its category, under its own cap, off cooldown
		static bool Eligible(TESQuest* quest, Slot& slot, const char** why, float* cooldownLeft,
			const PopulationRules::World& world, double* sinceSpawn)
		{
			if (!(quest->questFlags & TESQuest::kFlag_IsRunning) || !quest->scriptEventList) {
				*why = "not running";
				return false;
			}
			if (!slot.varsResolved && !ResolveVars(slot, quest)) {
				*why = "no script variables";
				return false;
			}
			if (Gated(quest, slot, why)) return false;
			if (const char* full = Refusal(quest, slot, (UInt32)Num(quest, slot, vCount, 1), world)) {
				*why = full;
				return false;
			}
			if ((int)Num(quest, slot, vPlacement, 0) == kJourney) {
				PlayerCharacter* rider = PlayerCharacter::GetSingleton();
				unsigned world = rider && rider->parentCell && rider->parentCell->worldSpace ? rider->parentCell->worldSpace->refID : 0;
				const auto& trip = JourneyContent::Load(world, quest->refID);
				if (!trip.enabled || !trip.valid || !trip.approved || trip.quest != quest->refID) {
					*why = "journey road not approved";
					return false;
				}
				if (!RiderJourneys::Room(why)) return false;
			}
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			bool result = false;
			//0x680C60 = ConditionList::Evaluate(runOnRef, target, &result, checkAll), the
			//engine passes the player and a null target for quest gates
			if (!quest->conditions.Evaluate(pc, nullptr, &result, false)) {
				*why = "conditions";
				return false;
			}
			double now = 0, timeScale = 0;
			if (!GameDays(&now, &timeScale)) {
				*why = "no game clock";
				return false;
			}
			//a stamp ahead of the game clock belongs to another timeline, it counts as expired
			double last = Num(quest, slot, vLastSpawn, 0);
			if (last > now) {
				SetNum(quest, slot, vLastSpawn, 0);
				last = 0;
			}
			*sinceSpawn = last > 0 && timeScale > 0 ? (now - last) * kSecondsPerDay / timeScale : -1;
			//fCooldown is seconds of play taken as game time at the current timescale, so
			//waiting, sleeping or fast travel run it down like the rest of the world
			double cooldown = Num(quest, slot, vCooldown, kDefaultCooldown);
			double cooldownDays = cooldown * (timeScale > 0 ? timeScale : 0) / kSecondsPerDay;
			if (last > 0 && now - last < cooldownDays) {
				static char buffer[48];
				float left = (float)((cooldownDays - (now - last)) * kSecondsPerDay / timeScale);
				snprintf(buffer, sizeof(buffer), "cooldown, %.0fs left", left);
				*why = buffer;
				if (left < *cooldownLeft) *cooldownLeft = left;
				return false;
			}
			if (CategoryOf(quest, slot) == PopulationRules::kConvoy) {
				//a due date further out than twice the longest wait belongs to another timeline
				double longest = 2 * 1.5 * PopulationRules::ConvoyMinutes(1, PopulationRules::kQuiet) * 60.0 * timeScale / kSecondsPerDay;
				if (s_convoyDue <= 0 || s_convoyDue - now > longest) s_convoyDue = now + ConvoyWaitDays(timeScale);
				if (now < s_convoyDue) {
					static char buffer[48];
					float left = (float)((s_convoyDue - now) * kSecondsPerDay / timeScale);
					snprintf(buffer, sizeof(buffer), "convoy interval, %.0fs left", left);
					*why = buffer;
					if (left < *cooldownLeft) *cooldownLeft = left;
					return false;
				}
			}
			UInt32 maxAlive = (UInt32)Num(quest, slot, vMaxAlive, kDefaultMaxAlive);
			if (!maxAlive) maxAlive = kDefaultMaxAlive;
			//journeys are a population setting
			if ((int)Num(quest, slot, vPlacement, 0) == kJourney) maxAlive = JourneyContent::Population().journeys;
			UInt32 alive = Traffic::AliveFor(quest->refID);
			SetNum(quest, slot, vAlive, alive);
			//road riders and groups answer to the level budgets near the player, not a count over the whole world
			bool budgeted = BudgetOf(quest, slot) != PopulationRules::kBudgetOwn && (int)Num(quest, slot, vPlacement, 0) != kJourney;
			if (!budgeted && alive >= maxAlive) {
				*why = "at cap";
				return false;
			}
			if (!Ref(quest, slot, vVehicles) && !Ref(quest, slot, vBorrow)) {
				*why = "no vehicle pool";
				return false;
			}
			return true;
		}

		static EncounterRefusals::Where PlayerWhere(PlayerCharacter* pc)
		{
			EncounterRefusals::Where where;
			TESObjectCELL* cell = pc ? pc->parentCell : nullptr;
			if (!cell) return where;
			where.x = pc->position.x;
			where.y = pc->position.y;
			where.world = cell->worldSpace ? cell->worldSpace->refID : cell->refID;
			return where;
		}

		//a timed spawn that rode clears its quest's hold, a refusal holds the quest by its kind
		static bool Timed(TESQuest* quest, Slot& slot, const EncounterRefusals::Where& where)
		{
			EncounterRefusals::Refusal refusal;
			if (Fire(quest, slot, "timer", true, &refusal)) {
				EncounterRefusals::Succeeded(slot.hold);
				return true;
			}
			EncounterRefusals::Note(slot.hold, refusal, where);
			const char* why = refusal.why ? refusal.why : "unknown";
			if (refusal.kind == kTransient)
				Log("encounter: %s refused for now, its own retry in %.0fs (%s)", QuestName(quest), slot.hold.wait, why);
			else Log("encounter: %s refused, %s (%s)", QuestName(quest), EncounterRefusals::KindName(refusal.kind), why);
			return false;
		}

		//seconds to the next attempt, a full interval unless a gate, a cooldown or the rolled pick's own retry says sooner
		static float Attempt()
		{
			float next = Traffic::SpawnInterval();
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			if (!pc || !pc->parentCell || pc->parentCell->IsInterior()) return next;
			if (!Traffic::Enabled()) return next;
			const char* held = nullptr;
			float grace = 0;
			if (TrafficGates::SpawnHeld(&held, &grace)) {
				float wait = grace > 0 ? grace : kRefusalRetry;
				if (held != s_gateLogged) Log("encounter: held (%s), next attempt in %.0fs", held, wait);
				s_gateLogged = held;
				return wait;
			}
			s_gateLogged = nullptr;
			if (!Traffic::SessionBudget()) return next;
			if (!Traffic::WorldAllowed()) {
				TESWorldSpace* world = pc->parentCell->worldSpace;
				Log("encounter: worldspace %08X not in sWorldspaces", world ? world->refID : 0);
				return next;
			}
			float cooldownLeft = next;
			const EncounterRefusals::Where where = PlayerWhere(pc);
			const PopulationRules::Tunables& tune = s_cfgGlobal.population;
			const PopulationRules::World world = Census();
			GameTimeGlobals* time = GameTimeGlobals::Get();
			double hour = time && time->hour ? time->hour->data : 12;
			bool night = PopulationRules::Night(hour, tune);
			static std::vector<UInt32> eligible;
			static std::vector<PopulationRules::Candidate> candidates;
			eligible.clear();
			candidates.clear();
			for (UInt32 i = 0; i < s_slots.size(); i++) {
				Slot& slot = s_slots[i];
				if (!slot.listed) continue;
				TESQuest* quest = QuestFor(slot);
				if (!quest) continue;
				//adoption quests run on their own tick, never in the roll
				if (slot.varsResolved && (int)Num(quest, slot, vPlacement, 0) == kAdopt) continue;
				const char* why = "";
				if (EncounterRefusals::Held(slot.hold, where, &why)) {
					Log("encounter: %s skipped (held %s, %s)", QuestName(quest), EncounterRefusals::KindName(slot.hold.kind),
						why ? why : "unknown");
					continue;
				}
				double since = -1;
				if (!Eligible(quest, slot, &why, &cooldownLeft, world, &since)) {
					Log("encounter: %s skipped (%s)", QuestName(quest), why);
					continue;
				}
				if ((int)Num(quest, slot, vPlacement, 0) == kAdopt) continue;
				float density = (float)Num(quest, slot, vDensity, 1.0);
				//a population quest tops itself up on every attempt, it never competes in the roll or moves the clock
				if ((int)Num(quest, slot, vPlacement, 0) == kJourney) {
					if (!PopulationRules::TopUp(density, kJourney, hour, tune, Roll())) {
						Log("encounter: %s skipped (empty road, chance %.2f%s)", QuestName(quest),
							PopulationRules::Absorb(density, kJourney, hour, tune), night ? " at night" : "");
						continue;
					}
					if (Timed(quest, slot, where)) return kTick;
					continue;
				}
				eligible.push_back(i);
				candidates.push_back({QuestName(quest), (float)Num(quest, slot, vWeight, 1.0), density, since});
			}
			UInt32 n = (UInt32)eligible.size();
			if (!n) return EncounterRefusals::NextAttempt(next, false, cooldownLeft + kTick, nullptr);
			float empty = 0, total = 0;
			int32_t pick = PopulationRules::Pick(candidates.data(), n, hour, tune, Roll(), &empty, &total);
			Log("encounter: %s", PopulationRules::Describe(candidates.data(), n, pick, empty, total, night));
			if (pick < 0) return next;
			Slot& chosen = s_slots[eligible[pick]];
			TESQuest* quest = QuestFor(chosen);
			bool refused = quest && !Timed(quest, chosen, where);
			return EncounterRefusals::NextAttempt(next, true, cooldownLeft + kTick, refused ? &chosen.hold : nullptr);
		}

		void Init()
		{
			s_slots.clear();
			s_listResolved = false;
			s_listMissing = false;
			s_tick = kTick;
			s_spawnTimer = 0;
			s_adoptTimer = kAdoptTick;
			s_column = Column();
		}

		void OnWorldReset()
		{
			//quests and lists are forms, they survive a load, the slots only forget
			//their locals which come back from the loaded quest, and the first attempt follows the gates, not a fresh interval
			for (Slot& slot : s_slots) {
				slot.varsResolved = false;
				slot.wasAlive = false;
				slot.hold = EncounterRefusals::Hold();
			}
			s_gateLogged = nullptr;
			s_spawnTimer = 0;
			s_convoyDue = 0;
			s_adoptTimer = kAdoptTick;
			if (s_column.questID)
				Log("encounter: %08X group dropped at %u of %u riders by the world reset", s_column.questID, s_column.spawned, s_column.count);
			s_column = Column();
		}

		void Update(float dt)
		{
			if (!std::isfinite(dt) || dt < 0) dt = 0;
			if (s_timedGroup) Log("encounter: the frame after the group took %.1f ms", dt * 1000.0f);
			s_timedGroup = false;
			ResolveList();
			if (s_listMissing || s_slots.empty()) return;
			StepColumn();
			s_tick -= dt;
			if (s_tick > 0) return;
			s_tick = kTick;
			//a quest whose last rider has gone reports its end once
			for (Slot& slot : s_slots) {
				EncounterRefusals::Tick(slot.hold, kTick);
				bool alive = Traffic::AliveFor(slot.questID) > 0;
				if (slot.wasAlive && !alive) {
					QueueEvent(kEnc_End, slot.questID, 0);
					if (TESQuest* quest = QuestFor(slot))
						Log("encounter: %s ended, no riders left", QuestName(quest));
				}
				slot.wasAlive = alive;
			}
			s_heartbeat -= kTick;
			if (s_heartbeat <= 0) {
				s_heartbeat = 30.0f;
				UInt32 alive = 0;
				for (const Slot& slot : s_slots)
					alive += Traffic::AliveFor(slot.questID);
				Log("encounter: alive %u across %u quests, next attempt in %.0fs", alive,
					(UInt32)s_slots.size(), s_spawnTimer);
			}
			if (InsaneMode::Active()) return;
			PlayerCharacter* pc = PlayerCharacter::GetSingleton();
			bool outside = pc && pc->parentCell && !pc->parentCell->IsInterior() && Traffic::Enabled();
			s_adoptTimer -= kTick;
			if (s_adoptTimer <= 0) {
				s_adoptTimer = kAdoptTick;
				if (outside) AdoptTick();
			}
			s_spawnTimer -= kTick;
			if (s_spawnTimer > 0) return;
			s_spawnTimer = Attempt();
		}

		bool NewSquad(UInt32 questID)
		{
			for (Slot& slot : s_slots) {
				if (slot.questID != questID || !slot.listed) continue;
				TESQuest* quest = QuestFor(slot);
				if (!quest || !(quest->questFlags & TESQuest::kFlag_IsRunning) || !quest->scriptEventList) return false;
				if (!slot.varsResolved && !ResolveVars(slot, quest)) return false;
				SetNum(quest, slot, vSpan, Num(quest, slot, vSpan, 0) + 1);
				return true;
			}
			return false;
		}

		UInt32 Start(TESQuest* quest, const char** outError)
		{
			if (!quest) {
				if (outError) *outError = "No quest.";
				return 0;
			}
			Slot* slot = SlotFor(quest, true);
			if (!(quest->questFlags & TESQuest::kFlag_IsRunning) || !quest->scriptEventList) {
				if (outError) *outError = "The encounter quest is not running.";
				return 0;
			}
			if (!slot->varsResolved && !ResolveVars(*slot, quest)) {
				if (outError) *outError = "The quest script declares no encounter variables.";
				return 0;
			}
			//a command answers only to the driver cap and its companion reserve, the population caps are for the director's own spawns
			if ((int)Num(quest, *slot, vPlacement, 0) != kJourney && !Traffic::SessionBudget()) {
				if (outError) *outError = "Every driver is already out.";
				return 0;
			}
			//a forced adoption rides whatever the squad rolled
			if ((int)Num(quest, *slot, vPlacement, 0) == kAdopt) {
				SetNum(quest, *slot, vRolledSpan, Num(quest, *slot, vSpan, 0));
				SetNum(quest, *slot, vMounted, 2);
			}
			EncounterRefusals::Refusal refusal;
			UInt32 leader = Fire(quest, *slot, "command", false, &refusal);
			if (!leader && outError) *outError = refusal.why ? refusal.why : "The encounter could not spawn.";
			return leader;
		}

		UInt32 Alive(TESQuest* quest)
		{
			return quest ? Traffic::AliveFor(quest->refID) : 0;
		}

		void NoteLeaderDead(UInt32 questID, UInt32 vehID, bool hullAlive)
		{
			Slot* slot = SlotForQuestID(questID);
			TESQuest* quest = slot ? QuestFor(*slot) : nullptr;
			if (!quest || !quest->scriptEventList) return;
			if (!slot->varsResolved && !ResolveVars(*slot, quest)) return;
			if (Num(quest, *slot, vHostile, 0) == 0) return;
			//the prize goes with the first defeat only, a forced rematch fights for nothing
			const bool prize = hullAlive && vehID && Num(quest, *slot, vDefeated, 0) == 0;
			SetNum(quest, *slot, vDefeated, 1);
			if (prize) VehicleAccess::GiveToPlayer(vehID);
			Log("encounter: %s defeated, leader dead, hull %08X %s", QuestName(quest), vehID,
				prize ? "is the player's" : hullAlive ? "stays theirs, the prize was already won"
													  : "is a wreck");
			CornerMessage(prize ? "The machine is yours." : "The crew is dead.");
		}
	}

	UInt32 DrainEncounterEvents(EncounterEvent* out, UInt32 max)
	{
		UInt32 n = Encounters::s_eventCount < max ? Encounters::s_eventCount : max;
		for (UInt32 i = 0; i < n; i++) out[i] = Encounters::s_events[i];
		UInt32 left = Encounters::s_eventCount - n;
		for (UInt32 i = 0; i < left; i++) Encounters::s_events[i] = Encounters::s_events[i + n];
		Encounters::s_eventCount = left;
		return n;
	}
}
