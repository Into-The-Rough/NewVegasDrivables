#pragma once

class TESObjectLIGH;

namespace Drivables
{
	struct Config;
	namespace SceneQueries { struct Context; }
	struct HeadlightState
	{
		NiPointLight* headlightPoints[2] = {};	//plugin-owned for the process lifetime
		UInt32 mountedRefID = 0;
		float headlightAutoTimer = 0;
		bool headlightManualOverride = false;
		bool lightsOn = false;
		bool casting = false; //an npc ride past the nearest few shows its lamps without light
	};
	bool HasMountedHeadlights(const HeadlightState& state);
	//a light the plugin owns for the process lifetime, coloured and faded from its record
	NiPointLight* CreateStandaloneHeadlight(TESObjectLIGH* form, float radius, float fadeScale);
	//moves the light there and switches it on, null switches it off
	void PlaceStandaloneLight(NiPointLight* point, const NiVector3* world);
	void ClearMountedHeadlights(HeadlightState& state);
	void SetHeadlightSideVisible(UInt32 refID, UInt32 side, bool visible);
	void RefreshHeadlightRenderData(HeadlightState& state, const Config& config, UInt32 refID, float yaw, float steer, const SceneQueries::Context& query, TESObjectREFR* veh);
	bool SetHeadlights(HeadlightState& state, const Config& config, UInt32 refID, TESObjectREFR* veh, bool on, bool cast = true);
	bool AutomaticHeadlightsWanted(TESObjectREFR* veh);
	UInt8 LampMaskFor(UInt32 refID);
	void ApplyLampState(TESObjectREFR* veh, UInt8 mask);
	bool LampHitCheck(TESObjectREFR* veh, const NiVector3& pos, bool announce);
	void CrashLamps(TESObjectREFR* veh, float appliedDamage, bool single, bool announce);
	void ForgetLampDamage(UInt32 refID);
	void TransferLampDamage(UInt32 source, UInt32 destination);
	void ClearLampDamage();
}
