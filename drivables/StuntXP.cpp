#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "Config.h"
#include "StuntXP.h"
#include "Log.h"
#include <map>

namespace Drivables
{
	extern Config s_cfgGlobal;
}

namespace Drivables::StuntXP
{
	using namespace StuntXPPolicy;

	constexpr UInt32 kVersion = 1;
	constexpr UInt32 kMostKeys = 4096;
	constexpr unsigned kMostParts = 16;
	//awards this close together reach the game as one, so the popup shows the moment's total
	constexpr float kGather = 1.0f;
	//PlayerCharacter::RewardExperience(int), thiscall: perks, the xp sound and popup, the level cap
	constexpr UInt32 kRewardExperienceSlot = 0x488 / 4;

	struct Batch
	{
		unsigned depth = 0;
		float grade = 1, best = 0, records = 0;
		UInt32 keys[kMostParts] = {};
		unsigned keyCount = 0;
		unsigned feats = 0;
	};

	static Batch s_batch;
	static std::map<UInt32, UInt8> s_done;
	static unsigned s_pending = 0;
	static float s_quiet = 0, s_clock = 0;
	//when the pending xp started gathering, and when the last card went up
	static float s_pendingSince = 0, s_cardAt = -1.0e9f;
	//the stunts in the pending xp count as done once it pays
	static UInt32 s_pendingKeys[64] = {};
	static unsigned s_pendingKeyCount = 0;

	static bool Enabled() { return s_cfgGlobal.stuntXP != 0; }

	void Open(float grade)
	{
		if (!s_batch.depth++) {
			s_batch = Batch();
			s_batch.depth = 1;
			s_batch.grade = std::isfinite(grade) && grade > 0 ? grade : 0;
		}
	}

	void Close()
	{
		if (!s_batch.depth || --s_batch.depth) return;
		if (!Enabled()) return;
		unsigned xp = Total(s_batch.best, s_batch.records);
		if (!xp) return;
		if (!s_pending) s_pendingSince = s_clock;
		s_pending += xp;
		for (unsigned i = 0; i < s_batch.keyCount && s_pendingKeyCount < 64; i++) s_pendingKeys[s_pendingKeyCount++] = s_batch.keys[i];
		s_quiet = 0;
		Log("stunt xp: +%u (stunt %.1f grade %.2f records %.0f, %u parts)", xp, s_batch.best, s_batch.grade,
			s_batch.records, s_batch.feats);
	}

	void Feat(UInt32 key, float base)
	{
		Open();
		unsigned done = 0;
		if (key) {
			auto found = s_done.find(key);
			if (found != s_done.end()) done = found->second;
			bool seen = false;
			for (unsigned i = 0; i < s_batch.keyCount; i++) seen |= s_batch.keys[i] == key;
			if (!seen && s_batch.keyCount < kMostParts) s_batch.keys[s_batch.keyCount++] = key;
		}
		float value = FeatValue(base, s_batch.grade, done);
		if (value > 0) s_batch.feats++;
		if (value > s_batch.best) s_batch.best = value;
		Close();
	}

	void StatFeat(RideControls::Ride ride, RecordsPolicy::Stat stat, float value)
	{
		const Bands* bands = StatBands(ride, stat);
		if (!bands) return;
		unsigned band = Band(*bands, value, RecordsPolicy::kStats[(unsigned)stat].lowerBetter);
		if (band) Feat(StatKey(ride, stat, band), kLadder[band - 1]);
	}

	void Record(bool rideType)
	{
		Open();
		s_batch.records += rideType ? kTypeRecord : kVehicleRecord;
		Close();
	}

	void Race(UInt32 course, unsigned place)
	{
		if (place < 1 || place > 3) return;
		Feat(Key(kRaceKey, course, place), kPodium[place - 1]);
	}

	void Carded() { s_cardAt = s_clock; }

	void Update(float dt)
	{
		if (std::isfinite(dt) && dt > 0) s_clock += dt;
		if (!s_pending) return;
		if (!Enabled()) { s_pending = s_pendingKeyCount = 0; return; }
		if (std::isfinite(dt) && dt > 0) s_quiet += dt;
		if (s_quiet < kGather) return;
		if (s_cardAt < s_pendingSince - kGather) {
			Log("stunt xp: %u dropped, no card", s_pending);
			s_pending = s_pendingKeyCount = 0;
			return;
		}
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		if (!pc) return;
		for (unsigned i = 0; i < s_pendingKeyCount; i++) {
			UInt8& done = s_done[s_pendingKeys[i]];
			if (done < 255) done++;
		}
		s_pendingKeyCount = 0;
		UInt32 reward = (*(UInt32**)pc)[kRewardExperienceSlot];
		Log("stunt xp: rewarding %u", s_pending);
		ThisCall<void>(reward, pc, (int)s_pending);
		s_pending = 0;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_done.empty() || !ser->OpenRecord(kRecordType, kVersion)) return;
		ser->WriteRecord32((UInt32)s_done.size());
		for (const auto& entry : s_done) {
			ser->WriteRecord32(entry.first);
			ser->WriteRecord8(entry.second);
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if (version != kVersion || length < 4) return;
		UInt32 count = ser->ReadRecord32();
		if (count > kMostKeys || length != 4 + count * 5) {
			Log("stunt xp: rejected malformed repeat counts, %u entries length %u", count, length);
			return;
		}
		for (UInt32 i = 0; i < count; i++) {
			UInt32 key = ser->ReadRecord32();
			UInt8 done = 0;
			ser->ReadRecordData(&done, 1);
			if (key && done) s_done[key] = done;
		}
	}

	void Clear()
	{
		s_batch = Batch();
		s_done.clear();
		s_pending = s_pendingKeyCount = 0;
		s_quiet = 0;
	}
}
