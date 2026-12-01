#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "HullPersistence.h"
#include "OneBody.h"
#include "Log.h"
#include <cmath>

namespace Drivables::HullPersistence
{
	void Save(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord('DRVH', 2)) {
			UInt32 n = OneBody::HullCount();
			ser->WriteRecord32(n);
			for (UInt32 i = 0; i < n; i++) {
				UInt32 h = 0, base = 0;
				float hp = -1.0f;
				OneBody::GetHullRecord(i, h, base, hp);
				ser->WriteRecord32(h);
				ser->WriteRecord32(base);
				ser->WriteRecordData(&hp, 4);
				ser->WriteRecord32(0); //reserved legacy actor field
			}
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 type, UInt32 version, UInt32 length)
	{
		if (type == 'DRVO' && version == 1) {
			if (length < 4) {
				Log("hull: rejected truncated legacy pairing record length %u", length);
				return;
			}
			//legacy pairing record: register the hull, condemn the creature
			UInt32 count = ser->ReadRecord32();
			if (count > (length - 4) / 8) {
				Log("hull: rejected malformed legacy pairing record count %u length %u", count, length);
				return;
			}
			for (UInt32 i = 0; i < count; i++) {
				UInt32 c = ser->ReadRecord32();
				UInt32 h = ser->ReadRecord32();
				UInt32 rc, rh;
				if (ser->ResolveRefID(c, &rc) && ser->ResolveRefID(h, &rh))
					OneBody::ImportPair(rc, rh);
			}
			Log("migrated %u legacy onebody pairings", count);
		}
		else if (type == 'DRVH' && (version == 1 || version == 2)) {
			if (length < 4) {
				Log("hull: rejected truncated record version %u length %u", version, length);
				return;
			}
			UInt32 rowSize = version >= 2 ? 16 : 12;
			UInt32 count = ser->ReadRecord32();
			if (count > (length - 4) / rowSize) {
				Log("hull: rejected malformed record version %u count %u length %u", version, count, length);
				return;
			}
			for (UInt32 i = 0; i < count; i++) {
				UInt32 h = ser->ReadRecord32();
				UInt32 base = ser->ReadRecord32();
				float hp = -1.0f;
				if (ser->ReadRecordData(&hp, 4) != 4) break;
				UInt32 legacyActor = version >= 2 ? ser->ReadRecord32() : 0;
				if (!std::isfinite(hp)) hp = -1.0f;
				UInt32 rh, rb = 0, rs = 0;
				if (legacyActor) ser->ResolveRefID(legacyActor, &rs);
				if (!ser->ResolveRefID(h, &rh)) continue;
				//an unresolved base must not alias another plugin's form, zero lets HealProfileForm rebuild it
				if (!ser->ResolveRefID(base, &rb)) rb = 0;
				OneBody::ImportHull(rh, rb, hp, rs);
			}
			Log("loaded %u onebody hulls", count);
		}
	}
}
