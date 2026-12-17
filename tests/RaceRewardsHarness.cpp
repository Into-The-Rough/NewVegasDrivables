#include "nvse/PluginAPI.h"
#include "drivables/RaceRewards.h"
#include "drivables/VehicleAwards.h"
#include "drivables/GarageAccess.h"
#include "drivables/VehicleDelivery.h"
#include "dynamics/RaceCore.h"
#include <cassert>
#include <cstdio>
#include <functional>
#include <string>

namespace R = Drivables::RaceRewards;
constexpr unsigned kBase = 0x2C000BBB, kRed = 0x2C000BBD;
static unsigned deliveries, retained;
static bool failDelivery, failOwnership, failCleanup;
static unsigned cleanups, notices;
static TESForm prizeBase;
static TESObjectREFR prizeRef;
static bool travelling, raceWorld, arenaWorld;
static std::function<void()> duringDelivery, duringOwnership, duringCleanup;
void Log(const char*, ...) {}

namespace Drivables
{
	TESForm* LookupForm(UInt32 id) { return id == prizeRef.refID ? &prizeRef : nullptr; }
	bool SafeDeleteSpawnedRef(TESObjectREFR* ref, float)
	{
		assert(ref == &prizeRef);
		++cleanups;
		if (duringCleanup) duringCleanup();
		if (failCleanup) return false;
		prizeRef.refID = 0;
		return true;
	}
	namespace VehicleAwards {
		void Notify(Notice notice)
		{
			assert(notice == Formula);
			++notices;
		}
		void RecordFinish(const char*, bool, bool, bool, bool, uint32_t, uint32_t) {}
	}
	namespace GarageAccess {
		bool Debug() { return false; }
		bool Locate(uint32_t) { return false; }
		uint32_t Deliver(uint32_t base, uint32_t ref, const char** failure)
		{
			assert(!ref);
			return R::Claim(base, failure);
		}
	}
	Config* ProfileForForm(UInt32)
	{
		static Config cfg;
		return &cfg;
	}
	UInt32 BuiltinVehicleLow(UInt32 base) { return (base & 0xFF000000) == 0x2C000000 ? base & 0xFFFFFF : 0; }
	namespace VehicleDelivery {
		const char* Refusal(UInt32) { return nullptr; }
		UInt32 DeliverReward(UInt32 base, const char** failure)
		{
			assert(R::IsFormula(base));
			++deliveries;
			prizeBase.refID = base;
			prizeRef.baseForm = &prizeBase;
			prizeRef.typeID = kFormType_TESObjectREFR;
			prizeRef.refID = 0xFF000001;
			if (duringDelivery) duringDelivery();
			if (failDelivery) { *failure = "NO DRY GROUND AHEAD"; return 0; }
			return 0xFF000001;
		}
		UInt32 Deliver(UInt32 base, const char** failure) { return DeliverReward(base, failure); }
	}
	namespace VehicleAccess {
		bool GiveToPlayer(UInt32 ref)
		{
			assert(ref == 0xFF000001);
			if (duringOwnership) duringOwnership();
			if (failOwnership) return false;
			++retained;
			return true;
		}
	}
	namespace AlienRecovery {
		bool IsCraft(UInt32) { return false; }
		const char* Refusal(UInt32) { return nullptr; }
		void Request() {}
	}
	namespace Racing { const RaceCore::Track* LoadedCourse() { static RaceCore::Track track; return raceWorld ? &track : nullptr; } }
	namespace RaceTravel {
		bool Busy() { return travelling; }
		bool InPlainWorld() { return arenaWorld; }
	}
}

namespace FinishFixture
{
	using namespace Drivables;
	using namespace RaceCore;
	struct Racer {
		UInt32 base = kBase, driver = 0;
		Progress progress;
		bool estimated = false, remote = false;
		const char* name = "driver";
		const char* dnfReason = "";
	};
	static Racer s_racers[8];
	static Track s_track;
	static unsigned s_entrants=2;
	static float s_time=120;
	static std::string message;
	namespace Dynamite { void Stop() {} }
	struct Course { const char* name; };
	static const Course kCourses[] = {{"Mojave Oval"}};
	constexpr unsigned kCourseCount = 1;
	static unsigned s_courseIndex = 0;
	static unsigned cards, raceXP, racePlace;
	namespace StuntXPPolicy {
		UInt32 NameHash(const char* name) { return name[0]; }
	}
	namespace StuntXP {
		void Carded() { ++cards; }
		void Race(UInt32 course, unsigned place)
		{
			assert(course == 'M' && cards == raceXP + 1);
			++raceXP;
			racePlace = place;
		}
	}
	static void Stop(const char* reason) { message=reason; }
	namespace RacePodium {
		void Offer(UInt32, const char*, bool, bool, bool, float) {}
		void Capture() {}
	}
#include "race_reward_finish.h"
}

namespace MenuFixture
{
	using namespace Drivables;
	struct Row {
		bool global = false;
		UInt32 formID = kBase, refID = 0;
		const char* name = "Formula Racer";
		GarageAccess::View access;
	};
	static std::vector<Row> s_vehicleRows(1);
	static bool s_spawnPending, s_blockMouseRelease, s_blockEscapeRelease, s_blockPadRelease, s_quietClose;
	static UInt32 s_pendingSpawnFormID, s_pendingSpawnRefID, s_pendingDeliveryFee, s_selectedVehicle;
	static char s_status[128], s_pendingSpawnName[64];
	namespace VehicleGarage {
		bool Parked(UInt32)
		{
			assert(false);
			return false;
		}
	}
	namespace GarageManage {
		bool OfferDelivery(UInt32, UInt32, const char*, UInt32) { assert(false); return false; }
		UInt32 Deliver(UInt32 base, UInt32 ref, UInt32 fee, const char** failure)
		{
			assert(!ref && !fee);
			return GarageAccess::Deliver(base, ref, failure);
		}
	}
	static void Refresh()
	{
		const char* refusal = R::Refusal(kBase);
		s_vehicleRows[0].access.visible = true;
		s_vehicleRows[0].access.allowed = !refusal;
		strncpy_s(s_vehicleRows[0].access.status, refusal ? refusal : R::Status(kBase), _TRUNCATE);
	}
	static bool Busy() { return false; }
	static void Close() {}
	static void CornerMessage(const char*) {}
	template<size_t N, class... A> void sprintf_s(char (&out)[N], const char* fmt, A... args) { std::snprintf(out,N,fmt,args...); }
#include "race_reward_menu.h"
}

static NVSESerializationInterface Saved()
{
	NVSESerializationInterface save;
	R::Save(&save);
	assert(save.type == R::kRecordType && save.version == 1 && save.data.size() == 1);
	return save;
}

static void Load(NVSESerializationInterface save, bool succeeded=true)
{
	R::OnWorldReset(true);
	R::PrepareLoad();
	R::Load(&save, save.version, save.data.size());
	R::OnPostLoad(succeeded);
}

int main()
{
	const char* failure=nullptr;
	R::OnWorldReset(false);
	assert(R::IsFormula(kBase) && R::IsFormula(kRed) && R::IsFormula(kRed+1) && R::IsFormula(kRed+2));
	assert(!R::IsFormula(0x2D000BBB) && !R::IsFormula(0x2C000ADB));
	assert(!R::Refusal(0x2C000ADB) && !R::Status(0x2C000ADB));
	assert(!R::Claim(kBase, &failure) && failure && deliveries == 0);
	MenuFixture::Refresh();
	MenuFixture::QueueSpawn(0);
	assert(!MenuFixture::s_spawnPending && std::strstr(MenuFixture::s_status,"WIN A RACE"));
	assert(!R::RecordFinish(false, false, 1, 8));
	assert(!R::RecordFinish(true, true, 1, 8));
	assert(!R::RecordFinish(true, false, 2, 8));
	assert(!R::RecordFinish(true, false, 1, 1));
	assert(!R::RecordFinish(true, false, 0, 8));
	assert(R::Refusal(kBase));

	using namespace FinishFixture;
	s_racers[0].progress.finished=s_racers[1].progress.finished=true;
	s_racers[0].progress.finishTime=120;
	s_racers[1].progress.finishTime=119;
	Complete();
	assert(R::Refusal(kBase) && message.find("2 / 2") != std::string::npos && raceXP == 1 && racePlace == 2);
	s_racers[1].progress.finishTime=125;
	s_racers[0].progress.dnf=true;
	Complete();
	assert(R::Refusal(kBase) && raceXP == 1);
	s_racers[0].progress.dnf=false;
	s_entrants = 1;
	Complete();
	assert(R::Refusal(kBase) && raceXP == 2 && racePlace == 1);
	s_entrants=2; s_racers[0].estimated=true;
	Complete();
	assert(R::Refusal(kBase) && raceXP == 2);
	s_racers[0].estimated=false; s_racers[1].estimated=true;
	Complete();
	assert(!R::Refusal(kBase) && message.find("Formula Racer unlocked") != std::string::npos && raceXP == 3);
	Complete(); assert(message.find("Formula Racer unlocked") == std::string::npos);
	s_courseIndex = kCourseCount;
	Complete();
	assert(raceXP == 4 && cards == 4);
	s_courseIndex = 0;
	puts("PASS production completion: first place unlocks; losses, DNF, practice and estimated player finishes do not");
	puts("PASS stunt XP pays a carded race place only for a real player finish on a known course");

	auto available=Saved();
	Load(available);
	assert(!R::Refusal(kBase));
	MenuFixture::Refresh();
	MenuFixture::QueueSpawn(0);
	assert(MenuFixture::s_spawnPending);
	//a queued click is revalidated if the save changes before the game-thread action
	R::OnWorldReset(false); MenuFixture::ProcessClaim();
	assert(deliveries == 0 && !MenuFixture::s_spawnPending);
	Load(available);
	assert(!R::Claim(0x2C000ADB, &failure) && deliveries == 0);
	for (bool* blocked : {&travelling, &raceWorld, &arenaWorld}) {
		*blocked=true;
		assert(!R::Claim(kBase, &failure) && !R::Refusal(kBase) && deliveries == 0);
		*blocked=false;
	}
	puts("PASS travel and race/arena worlds cannot strand a claimed prize; the claim remains available");
	failDelivery=true;
	assert(!R::Claim(kBase, &failure) && !R::Refusal(kBase) && deliveries == 1 && retained == 0);
	failDelivery=false;
	NVSESerializationInterface duringClaim;
	duringDelivery=[&] {
		assert(!R::Claim(kRed, &failure) && deliveries == 2);
		duringClaim=Saved();
	};
	assert(R::Claim(kBase, &failure) == 0xFF000001 && retained == 1 && deliveries == 2);
	duringDelivery={};
	assert(R::Refusal(kRed) && !R::RecordFinish(true, false, 1, 8));
	assert(!R::Claim(kBase, &failure) && deliveries == 2);
	auto claimed=Saved();
	assert(duringClaim.data == claimed.data);
	Load(claimed); assert(!R::Claim(kBase, &failure) && deliveries == 2);
	MenuFixture::Refresh();
	MenuFixture::QueueSpawn(0);
	assert(!MenuFixture::s_spawnPending);
	puts("PASS failed delivery retries; claim reserves before callbacks, persists ownership and never duplicates across wins/liveries/reloads");

	Load(available, false); assert(R::Refusal(kBase));
	Load(available); assert(!R::Refusal(kBase));
	R::OnWorldReset(true);
	assert(!R::Claim(kBase, &failure));
	assert(!R::RecordFinish(true, false, 1, 8));
	R::ClearPersistent(true);
	R::OnPostLoad(false); assert(!R::Refusal(kBase));
	R::OnWorldReset(true); R::PrepareLoad(); R::OnPostLoad(true);
	assert(R::Refusal(kBase));
	Load(available);
	R::OnWorldReset(true); R::OnPostLoad(true); assert(R::Refusal(kBase));
	Load(available);
	R::OnWorldReset(false); assert(R::Refusal(kBase));
	puts("PASS failed-load backup, synthetic new-game callback, missing old record and character reset");

	for (unsigned mode=0; mode<5; ++mode) {
		Load(available);
		R::OnWorldReset(true); R::PrepareLoad();
		auto bad=available;
		unsigned version=1,length=1;
		if (mode==0) version=2;
		if (mode==1) length=2;
		if (mode==2) bad.data.clear();
		if (mode==3) bad.data[0]=3;
		R::Load(&bad, version, length);
		if (mode==4) { bad.cursor=0; R::Load(&bad, version, length); }
		R::OnPostLoad(true);
		assert(R::Refusal(kBase) && !R::RecordFinish(true, false, 1, 8));
		Load(Saved()); assert(R::Refusal(kBase));
	}
	puts("PASS malformed/duplicate/truncated records fail closed, including subsequent save/reload");

	Load(available);
	unsigned prior=retained;
	duringDelivery=[] { R::OnWorldReset(false); };
	assert(!R::Claim(kBase, &failure) && retained == prior && R::Refusal(kBase));
	duringDelivery={};
	puts("PASS world replacement during delivery does not mutate the new character or retain the old ref");
	Load(available);
	MenuFixture::Refresh();
	MenuFixture::QueueSpawn(0);
	MenuFixture::ProcessClaim();
	assert(!MenuFixture::s_spawnPending && retained == prior+1 && R::Refusal(kBase));
	puts("PASS production menu refuses locked/claimed prizes, revalidates queued requests and delivers an available claim");
	assert(notices > 0);
	Load(available);
	failOwnership = true;
	assert(!R::Claim(kBase, &failure) && !R::Refusal(kBase) && cleanups == 1);
	assert(std::strstr(failure, "TRY AGAIN"));
	failCleanup = true;
	assert(!R::Claim(kBase, &failure) && R::Refusal(kBase) && cleanups == 2);
	assert(std::strstr(failure, "CLAIM HELD"));
	unsigned attempts = deliveries;
	assert(!R::Claim(kBase, &failure) && deliveries == attempts);
	failCleanup = false;
	Load(available);
	duringOwnership = [] {
		R::OnWorldReset(false);
	};
	assert(!R::Claim(kBase, &failure) && R::Refusal(kBase) && cleanups == 2);
	duringOwnership = {};
	Load(available);
	duringCleanup = [] {
		R::OnWorldReset(false);
	};
	assert(!R::Claim(kBase, &failure) && R::Refusal(kBase) && cleanups == 3);
	duringCleanup = {};
	failOwnership = false;
	assert(R::RecordFinish(true, false, 1, 2));
	assert(R::Claim(kBase, &failure));
	puts("PASS ownership failure rolls back only after cleanup; cleanup failure and world changes cannot duplicate prizes");
	puts("HARNESS PASS");
}
