#include "nvse/GameAPI.h"
#include "nvse/PluginAPI.h"
#include "HullPersistence.h"
#include "OneBody.h"
#include "Log.h"
#include <cmath>

namespace Drivables::HullPersistence
{
	//first record version saved against each row's newMax
	constexpr UInt32 kCurrentHealthVersion = 4;

	float UpgradeHealth(UInt32 version, UInt32 builtinLow, float hp, float currentMax, float actorMax)
	{
		if (version >= kCurrentHealthVersion || !(hp >= 1.0f)) return hp;
		struct Change {
			UInt32 lowID;
			float oldMax;
			float newMax;
			float version3Max = newMax;
		};
		static constexpr Change changes[] = {
			{0xADB, 1600, 2000}, //apocalyptic buggy
			{0xADF, 1600, 2000}, //hotrod
			{0xAF8, 1600, 2400}, //type 736 buggy
			{0xAFB, 1600, 2400}, //corvega
			{0xAFE, 1600, 4800}, //flatbed truck
			{0xB03, 1600, 2400}, //highwayman
			{0xB10, 1600, 2800}, //patrol car
			{0xB17, 1600, 2000}, //death car
			{0xB2D, 1600, 2000}, //hover bike
			{0xB49, 1600, 8000}, //vertibird
			{0xC14, 1600, 2400}, //old rusty boat
			{0xC1B, 1600, 2400}, //small prop plane
			{0xC39, 1600, 8000}, //b29 bomber
			{0xC66, 1600, 20000}, //m26 pershing
			{0xC6A, 1600, 6000}, //alien recon craft
			{0xC6F, 1600, 24000}, //commonwealth tank
			{0xC72, 1600, 9600}, //lvtp-8a marine apc
			{0xC8A, 1600, 4800, 2400}, //ford falcon interceptor
			{0xC8C, 1600, 2400}, //desoto
			{0xD10, 1600, 2400}, //trailer
			{0xD40, 800, 1600}, //street cleaner
			{0xD42, 3200, 6400}, //bucket loader
			{0xDA0, 2400, 4000}, //fighter jet
			{0xCF7, 1600, 5600}, //army truck
			{0xCFC, 1600, 5600}, //fire engine
			{0x24BA75, 1600, 2400}, //supercharged highwayman
			{0xDD0, 1600, 2800}, //army jeep
			{0xE48, 1600, 3600}, //hovercraft
		};
		for (const auto& change : changes) {
			if (change.lowID != builtinLow || currentMax != change.newMax) continue;
			const float savedMax = version < 3 ? change.oldMax : change.version3Max;
			const float oldMax = std::isfinite(actorMax) && actorMax > 0 ? actorMax : savedMax;
			if (hp > oldMax || currentMax == oldMax) return hp < currentMax ? hp : currentMax;
			const float scaled = hp / oldMax * currentMax;
			return scaled >= 1.0f ? scaled : 1.0f;
		}
		return hp;
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (ser->OpenRecord('DRVH', kRecordVersion)) {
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
		} else if (type == 'DRVH' && version >= 1 && version <= kRecordVersion) {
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
				OneBody::ImportHull(rh, rb, hp, rs, version);
			}
			Log("loaded %u onebody hulls", count);
		}
	}
}
