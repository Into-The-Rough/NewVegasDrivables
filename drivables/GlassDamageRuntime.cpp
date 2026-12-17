#include "nvse/GameAPI.h"
#include "ScrapyardCrusher.h"
#include "nvse/GameObjects.h"
#include "GlassDamageRuntime.h"
#include "HungParts.h"
#include "GlassDamageAccess.h"
#include "VehicleGlass.h"
#include "VehicleAddonParts.h"
#include "Config.h"
#include "OneBody.h"
#include "SceneApi.h"
#include "audio/CueApi.h"
#include "Log.h"
#include <map>
#include <cfloat>

namespace Drivables
{
	static std::map<UInt32, UInt8> s_glassStateMap;
	static UInt32 s_glassDbg = 0;
	struct VehicleGlassPanel { NiAVObject* shape; UInt8 bit; const char* name; };

	UInt8 VehicleGlassState(UInt32 refID)
	{
		auto found = s_glassStateMap.find(refID);
		return found != s_glassStateMap.end() ? found->second : 0;
	}

	static UInt32 CollectGlassPanels(TESObjectREFR* vehicle, UInt8* root, VehicleGlassPanel* panels, UInt32 capacity)
	{
		if (!vehicle || !vehicle->baseForm || !root || !panels || !capacity) return 0;
		const UInt32 profile = OneBody::ProfileFormForRef(vehicle);
		unsigned shapeCount = 0;
		const auto* shapes = VehicleAddonParts::GlassShapes(profile ? profile : vehicle->baseForm->refID, shapeCount);
		UInt32 count = 0;
		for (unsigned i = 0; i < shapeCount; ++i) {
			const auto& contract = shapes[i];
			//0x4aae30 checks the root's controller palette before its node tree
			NiAVObject* shape = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, contract.name);
			if (!shape || !shape->GetNiGeometry()) continue;
			if (count == capacity) break;
			panels[count].shape = shape;
			panels[count].bit = contract.bit;
			panels[count].name = contract.name;
			count++;
		}
		return count;
	}

	UInt32 ShatteredGlassPanes(TESObjectREFR* vehicle, NiAVObject** panes, UInt32 capacity)
	{
		const UInt8 state = vehicle ? VehicleGlassState(vehicle->refID) : 0;
		if (!state || !panes) return 0;
		VehicleGlassPanel panels[VehicleGlass::kPanelCapacity];
		const UInt32 found = CollectGlassPanels(vehicle, GetVehicleNode(vehicle), panels, VehicleGlass::kPanelCapacity);
		UInt32 count = 0;
		for (UInt32 i = 0; i < found && count < capacity; i++)
			if (state & panels[i].bit) panes[count++] = panels[i].shape;
		return count;
	}

	UInt32 GlassPanes(TESObjectREFR* vehicle, GlassPane* panes, UInt32 capacity)
	{
		VehicleGlassPanel panels[VehicleGlass::kPanelCapacity];
		const UInt32 found = vehicle && panes ? CollectGlassPanels(vehicle, GetVehicleNode(vehicle), panels, VehicleGlass::kPanelCapacity) : 0;
		UInt32 count = 0;
		for (UInt32 i = 0; i < found && count < capacity; i++) panes[count++] = {panels[i].shape, panels[i].bit, panels[i].name};
		return count;
	}

	static UInt8 GlassMask(const VehicleGlassPanel* panels, UInt32 count)
	{
		UInt8 mask = 0;
		for (UInt32 i = 0; i < count; i++) mask |= panels[i].bit;
		return mask;
	}

	static void ApplyGlassPanels(TESObjectREFR* veh, const VehicleGlassPanel* panels,
		UInt32 count, UInt8 state)
	{
		if (ScrapyardCrusher::Pressing(veh)) state = 0xFF;
		if (!veh || !veh->baseForm) return;
		const UInt32 id = veh->refID, base = veh->baseForm->refID;
		const UInt8* originalRoot = GetVehicleNode(veh);
		if (originalRoot) HungParts::RefreshFilms(veh, state);
		for (UInt32 i = 0; i < count; i++) {
			TESForm* form = LookupForm(id);
			if (form != veh || form->typeID != kFormType_TESObjectREFR) return;
			veh = (TESObjectREFR*)form;
			UInt8* root = GetVehicleNode(veh);
			if (!veh->baseForm || veh->baseForm->refID != base || root != originalRoot) return;
			NiAVObject* shape = (NiAVObject*)((UInt8*(__cdecl*)(UInt8*, const char*))
				kAddr_GetObjectByName)(root, panels[i].name);
			if (!shape || !shape->GetNiGeometry()) continue;
			bool shattered = (state & panels[i].bit) != 0;
			bool hidden = (shape->m_flags & 1) != 0;
			if (hidden == shattered) continue;
			shape->SetHidden(shattered);
			UpdateSceneObject((UInt8*)shape);
			Log("glass: %s %08X shape %s", shattered ? "hidden" : "restored",
				id, panels[i].name);
		}
	}

	void ApplyGlassState(TESObjectREFR* veh, UInt8 state)
	{
		UInt8* root = GetVehicleNode(veh);
		VehicleGlassPanel panels[VehicleGlass::kPanelCapacity];
		UInt32 count = CollectGlassPanels(veh, root, panels, VehicleGlass::kPanelCapacity);
		ApplyGlassPanels(veh, panels, count, state);
	}

	static bool ShatterGlassMask(TESObjectREFR* veh, UInt8 requested, const char* why)
	{
		if (!veh || !veh->baseForm) return false;
		const UInt32 id = veh->refID, base = veh->baseForm->refID;
		UInt8* root = GetVehicleNode(veh);
		VehicleGlassPanel panels[VehicleGlass::kPanelCapacity];
		UInt32 count = CollectGlassPanels(veh, root, panels, VehicleGlass::kPanelCapacity);
		UInt8 available = GlassMask(panels, count);
		UInt8 oldState = VehicleGlassState(veh->refID);
		UInt8 added = requested & available & ~oldState;
		if (!added) return false;
		UInt8 state = oldState | added;
		s_glassStateMap[veh->refID] = state;
		NoteSeenVehicle(veh->refID);
		ApplyGlassPanels(veh, panels, count, state);
		TESForm* current = LookupForm(id);
		if (current != veh || current->typeID != kFormType_TESObjectREFR) return true;
		veh = (TESObjectREFR*)current;
		if (!veh->baseForm || veh->baseForm->refID != base) return true;
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		Config* p = veh->baseForm
			? ProfileForForm(profileID ? profileID : veh->baseForm->refID) : nullptr;
		PlayVehicleSound(p ? p->sndGlass : DefaultGlassSound());
		Log("glass: shatter %08X mask %02X (%s)", id, added, why);
		return true;
	}

	bool ShatterGlassPanel(TESObjectREFR* veh, UInt8 panel, const char* why)
	{
		return ShatterGlassMask(veh, panel, why);
	}

	void ShatterGlass(TESObjectREFR* veh, const char* why)
	{
		ShatterGlassMask(veh, 0xFF, why);
	}

	bool GlassHitCheck(TESObjectREFR* veh, const NiVector3& pos)
	{
		if (!veh || !veh->baseForm) return false;
		UInt32 profileID = OneBody::ProfileFormForRef(veh);
		if (VehicleAddonParts::GlassUsesMeshPicking(profileID ? profileID : veh->baseForm->refID)) return false;
		UInt8* root = GetVehicleNode(veh);
		VehicleGlassPanel panels[VehicleGlass::kPanelCapacity];
		UInt32 count = CollectGlassPanels(veh, root, panels, VehicleGlass::kPanelCapacity);
		auto found = s_glassStateMap.find(veh->refID);
		UInt8 state = found != s_glassStateMap.end() ? found->second : 0;
		int best = -1;
		float bestDistSq = FLT_MAX;
		for (UInt32 i = 0; i < count; i++) {
			if (state & panels[i].bit) continue;
			NiBound* bound = panels[i].shape->m_kWorldBound;
			if (!bound) continue;
			float dx = pos.x - bound->center.x;
			float dy = pos.y - bound->center.y;
			float dz = pos.z - bound->center.z;
			float distSq = dx * dx + dy * dy + dz * dz;
			float radius = bound->radius + 28.0f;
			if (distSq <= radius * radius && distSq < bestDistSq) {
				best = i;
				bestDistSq = distSq;
			}
		}
		if (best < 0) {
			if (s_glassDbg < 20) {
				s_glassDbg++;
				Log("glass: miss %08X hit %.0f/%.0f/%.0f panels %u mask %02X",
					veh->refID, pos.x, pos.y, pos.z, count, state);
			}
			return false;
		}
		return ShatterGlassPanel(veh, panels[best].bit, "shot");
	}

	bool GlassHitCheckNearby(const NiVector3& pos)
	{
		TESObjectREFR* best = NearestKnownVehicle(pos, 400.0f);
		return best && GlassHitCheck(best, pos);
	}

	namespace GlassDamage
	{
		void Forget(UInt32 refID) { s_glassStateMap.erase(refID); }

		void Transfer(UInt32 source, UInt32 destination)
		{
			auto found = s_glassStateMap.find(source);
			if (found == s_glassStateMap.end()) return;
			s_glassStateMap[destination] = found->second;
			s_glassStateMap.erase(found);
		}

		UInt32 Clear(UInt32* refs, UInt32 capacity)
		{
			UInt32 count = 0;
			for (auto& entry : s_glassStateMap)
				if (entry.second && count < capacity) refs[count++] = entry.first;
			s_glassStateMap.clear();
			return count;
		}

		void ResetLogs() { s_glassDbg = 0; }
	}
}
