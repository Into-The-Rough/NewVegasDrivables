#ifndef RACE_PARKED_VEHICLES_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/PluginAPI.h"
#include "SceneApi.h"
#include "RideApi.h"
#include "OneBody.h"
#include "SeatOccupancy.h"
#include "VehicleInteractionAccess.h"
#include "Trailer.h"
#include "Log.h"
#endif
#include "RaceParkedVehicles.h"

namespace Drivables::RaceParkedVehicles
{
	constexpr unsigned kCapacity=64;
	struct Entry { UInt32 id=0, base=0; };
	static_assert(sizeof(Entry)==8);
	static Entry s_parked[kCapacity];
	static unsigned s_count=0, s_epoch=0;
	static bool s_busy=false, s_restore=false;

	static TESObjectREFR* Ref(Entry entry)
	{
		TESForm* form=entry.id ? LookupForm(entry.id) : nullptr;
		if (!form || form->typeID!=kFormType_TESObjectREFR) return nullptr;
		auto* ref=static_cast<TESObjectREFR*>(form);
		return !ref->IsDeleted() && ref->baseForm && (!entry.base || ref->baseForm->refID==entry.base) ? ref : nullptr;
	}

	void Restore()
	{
		s_restore=true;
		if (s_busy) return;
		s_busy=true;
		unsigned epoch=s_epoch;
		while (s_count && epoch==s_epoch) {
			Entry entry=s_parked[--s_count];
			TESObjectREFR* ref=Ref(entry);
			//native enable clears the disabled flag and queues 3d when its cell is loaded
			if (ref && ref->GetDisabled()) ThisCall<UInt8>(0x573F40,ref);
			if (epoch==s_epoch) Log("race parking: restored %08X",entry.id);
		}
		s_busy=false;
		if (epoch==s_epoch) s_restore=false;
	}

	bool Clear(unsigned id)
	{
		if (!id || s_busy || s_restore) return false;
		for (unsigned i=0;i<s_count;++i) if (s_parked[i].id==id) return true;
		if (s_count == kCapacity || !OneBody::IsHull(id) || RideVehicleRidden(id)
			|| RideStateForVehicle(id) != kState_None || SeatOccupancy::Count(id)
			|| IsUnoccupiedCoasting(id) || OneBody::IsBumped(id) || Trailer::IsHitched(id)) return false;
		TESObjectREFR* ref=Ref({id,0});
		if (!ref || ref->GetDisabled()) return false;
		Entry entry{id,ref->baseForm->refID};
		s_parked[s_count++]=entry;
		unsigned epoch=s_epoch;
		s_busy=true;
		//sdk Disable queues work; the grid needs synchronous native Disable (thiscall, no args)
		ThisCall<void>(kAddr_RefrDisable,ref);
		s_busy=false;
		if (epoch!=s_epoch) return false;
		ref=Ref(entry);
		bool cleared=ref && ref->GetDisabled();
		if (!cleared) --s_count;
		else Log("race parking: cleared unoccupied vehicle %08X base %08X",entry.id,entry.base);
		if (s_restore) { Restore(); return false; }
		return cleared;
	}

	void Update() { if (s_restore) Restore(); }
	void Reset() { ++s_epoch; s_count=0; s_restore=false; }

	void Save(NVSESerializationInterface* ser)
	{
		if (!s_count || !ser->OpenRecord('DRPV',1)) return;
		ser->WriteRecord32(s_count);
		ser->WriteRecordData(s_parked,s_count*sizeof(Entry));
	}

	void Load(NVSESerializationInterface* ser, unsigned version, unsigned length)
	{
		if (version!=1 || length<4) return;
		UInt32 count=ser->ReadRecord32();
		if (count>kCapacity || length!=4+count*sizeof(Entry)) return;
		for (UInt32 i=0;i<count;++i) {
			Entry entry;
			if (ser->ReadRecordData(&entry,sizeof entry)!=sizeof entry) break;
			if (s_count<kCapacity && ser->ResolveRefID(entry.id,&entry.id) && ser->ResolveRefID(entry.base,&entry.base)
				&& entry.id && entry.base) s_parked[s_count++]=entry;
		}
		s_restore=s_count!=0;
		Log("race parking: %u vehicles queued for restoration after load",s_count);
	}
}
