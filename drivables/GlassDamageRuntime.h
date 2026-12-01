#pragma once

namespace Drivables
{
	struct GlassPane {
		NiAVObject* shape;
		UInt8 bit;
		const char* name;
	};

	UInt8 VehicleGlassState(UInt32 refID);
	//every pane the vehicle's glass contract finds in its model, lost ones included
	UInt32 GlassPanes(TESObjectREFR* vehicle, GlassPane* panes, UInt32 capacity);
	//the pane shapes a vehicle has lost, the openings themselves
	UInt32 ShatteredGlassPanes(TESObjectREFR* vehicle, NiAVObject** panes, UInt32 capacity);
	void ApplyGlassState(TESObjectREFR* vehicle, UInt8 state);
	bool ShatterGlassPanel(TESObjectREFR* vehicle, UInt8 panel, const char* why);
	void ShatterGlass(TESObjectREFR* vehicle, const char* why);
	bool GlassHitCheck(TESObjectREFR* vehicle, const NiVector3& position);
	bool GlassHitCheckNearby(const NiVector3& position);

	namespace GlassDamage
	{
		void Forget(UInt32 refID);
		void Transfer(UInt32 source, UInt32 destination);
		UInt32 Clear(UInt32* refs, UInt32 capacity);
		void ResetLogs();
	}
}
