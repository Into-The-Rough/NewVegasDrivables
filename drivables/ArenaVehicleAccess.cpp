#include "nvse/PluginAPI.h"
#include "ArenaVehicleAccess.h"
#include "ArenaLoans.h"
#include "Thunderdome.h"
#include "RaceTravel.h"
#include "VehicleProfiles.h"
#include "HorseOwnershipPolicy.h"
#include "Log.h"

namespace Drivables::ArenaVehicleAccess
{
	//a pending bit per loan under the inside bit
	enum State : UInt8 {
		Outside,
		Inside = 1 << ArenaLoans::kLoanCount,
		Pending = Inside | (Inside - 1),
		Invalid = 0xFF
	};
	//the version 2 record knew two loans under an inside bit of 4
	constexpr UInt8 kInsideV2 = 4, kPendingV2 = 7;
	constexpr unsigned kMonsterTruck = 0xCDA, kBiplane = 0xCCC;
	static bool Monster(unsigned low)
	{
		return low == kMonsterTruck || low == 0x24BA71 || low == 0x24BA72;
	}
	static UInt8 s_state = Outside, s_before = Outside;
	static bool s_loading, s_busy;
	static unsigned s_epoch;
	static HorseOwnershipPolicy::LoadState s_load;

	bool IsLoan(unsigned ref)
	{
		unsigned low = BuiltinVehicleLow(ref);
		return low == 0x030F00 || low == 0x030DA0 || low == 0x030EDD;
	}

	const char* Refusal(unsigned base)
	{
		unsigned low = BuiltinVehicleLow(base);
		if (!Monster(low) && low != kBiplane) return nullptr;
		if (s_loading || RaceTravel::Busy()) return "FINISH TRAVELLING FIRST";
		if (Thunderdome::InArena()) return nullptr;
		if (Monster(low)) return "MONSTER TRUCK - THUNDERDOME ONLY";
		return "STUNT BIPLANE - THUNDERDOME ONLY";
	}

	const char* Status(unsigned base)
	{
		unsigned low = BuiltinVehicleLow(base);
		if (!Monster(low) && low != kBiplane) return nullptr;
		if (const char* refusal = Refusal(base)) return refusal;
		return "ARENA VEHICLE - STAYS IN THE THUNDERDOME";
	}

	bool MayTravel(unsigned base, unsigned destinationWorld)
	{
		unsigned low = BuiltinVehicleLow(base);
		return (!Monster(low) && low != kBiplane) || Thunderdome::IsWorld(destinationWorld);
	}

	bool MayTravel(unsigned ref, unsigned base, unsigned destinationWorld)
	{
		return (!IsLoan(ref) || Thunderdome::IsWorld(destinationWorld)) && MayTravel(base, destinationWorld);
	}

	void Update()
	{
		if (s_loading || s_busy) return;
		if (!Thunderdome::InArena()) {
			s_state = Outside;
			return;
		}
		if (RaceTravel::Busy()) return;
		if (s_state == Invalid) return;
		if (s_state == Outside) s_state = Pending;
		unsigned epoch = s_epoch;
		struct Guard {
			Guard() { s_busy = true; }
			~Guard() { s_busy = false; }
		} guard;
		for (unsigned slot = 0; slot < ArenaLoans::kLoanCount; ++slot) {
			if (!(s_state & (1u << slot))) continue;
			bool ready = ArenaLoans::Prepare(slot);
			if (epoch != s_epoch) return;
			if (ready) s_state &= ~(1u << slot);
		}
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord(kRecordType, 3)) ser->WriteRecord8(s_state);
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		UInt8 candidate = Invalid;
		UInt8 inside = version == 2 ? kInsideV2 : (UInt8)Inside, pending = version == 2 ? kPendingV2 : (UInt8)Pending;
		if (!s_load.ClaimRecord() || version < 1 || version > 3 || length != 1
			|| ser->ReadRecordData(&candidate, 1) != 1
			|| (version == 1 ? candidate > 1 : candidate != Outside && (candidate < inside || candidate > pending))) {
			s_state = Invalid;
			Log("thunderdome: rejected loan record version %u length %u", version, length);
			return;
		}
		//a visit saved before the board loan, the last slot, still has the board to park
		if (version == 2 && candidate != Outside) candidate = (UInt8)(Inside | (candidate & (kInsideV2 - 1)) | (Inside >> 1));
		s_state = version == 1 ? Outside : candidate;
	}

	void PrepareLoad()
	{
		++s_epoch;
		s_load.CallbackStarted();
		s_state = Outside;
	}

	void OnWorldReset(bool loadingSave)
	{
		++s_epoch;
		s_loading = loadingSave;
		if (loadingSave) { s_before = s_state; s_load.BeginAttempt(); }
		else ClearPersistent(false);
	}

	void OnPostLoad(bool succeeded)
	{
		++s_epoch;
		auto action = s_load.Finish(succeeded);
		if (action == HorseOwnershipPolicy::kLoadFinishRestore) s_state = s_before;
		else if (action == HorseOwnershipPolicy::kLoadFinishClear) s_state = Outside;
		s_loading = false;
	}

	void ClearPersistent(bool loadingSave)
	{
		++s_epoch;
		s_state = Outside;
		if (loadingSave && s_load.SyntheticNewGame()) return;
		s_before = Outside;
		s_load.Reset();
	}
}
