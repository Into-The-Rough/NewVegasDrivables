#include "nvse/GameObjects.h"
#include "nvse/GameForms.h"
#include "VehicleWaterRuntime.h"
#include "Config.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "OneBody.h"
#include "Log.h"
#include <map>

namespace Drivables::VehicleWaterRuntime
{
	constexpr UInt32 kDestroyBatch = 64;

	struct Track
	{
		VehicleWater::State state;
		float fraction = 0;
		bool wreckPending = false;
	};

	static std::map<UInt32, Track> s_tracks;

	using VehicleWater::ValidWaterHeight;

	bool WaterHeight(TESObjectREFR* veh, float& height)
	{
		if (!veh) return false;
		height = ThisCall<float>(0x57B0A0, veh); //tesobjectrefr::getcurrentwaterheight
		if (ValidWaterHeight(height)) return true;
		TESObjectCELL* cell = veh->parentCell;
		if (!cell || !(cell->cellFlags & TESObjectCELL::kCellFlag_HasWater))
			return false;
		height = ThisCall<float>(0x5471E0, cell); //tesobjectcell::getexteriorwaterheight
		return ValidWaterHeight(height);
	}

	bool Sample(TESObjectREFR* veh, const Config& config, float& fraction,
		float& waterZ, float& minZ, float& maxZ)
	{
		if (!veh || !veh->baseForm) return false;
		NiAVObject* root = (NiAVObject*)GetVehicleNode(veh);
		if (!root) return false;
		//the flight hull bypasses native water listeners; its cached ref height can be absent or stale
		if (config.hoverRigidFlight || config.boat || config.fixedWing) {
			if (!SceneQueries::ProbeWaterHeight(root->m_transformWorld.translate, veh->parentCell, waterZ)) return false;
		}
		else if (!WaterHeight(veh, waterZ)) return false;
		TESBoundObject* base = (TESBoundObject*)veh->baseForm;
		const NiTransform& transform = root->m_transformWorld;
		const float* rotation = transform.rotate;
		if (!VehicleWater::WorldVerticalBounds(base->bounds, rotation,
			transform.translate.z, transform.scale, minZ, maxZ)) return false;
		fraction = VehicleWater::SubmersionFraction(waterZ, minZ, maxZ);
		return fraction >= 0;
	}

	VehicleWater::Result ObserveDriven(TESObjectREFR* veh,
		const Config& config, float dt)
	{
		VehicleWater::Result result;
		if (!veh || !UsesHullWaterDamage(config)) return result;
		float fraction = 0, waterZ = 0, minZ = 0, maxZ = 0;
		auto found = s_tracks.find(veh->refID);
		if (!Sample(veh, config, fraction, waterZ, minZ, maxZ)) {
			if (found != s_tracks.end()) VehicleWater::Update(found->second.state, -1, 0);
			return result;
		}
		if (found == s_tracks.end() && fraction < VehicleWater::kFloodFraction)
			return result;
		Track& track = s_tracks[veh->refID];
		if (track.wreckPending) return result;
		track.fraction = fraction;
		result = VehicleWater::Update(track.state, fraction, dt);
		if (result.floodStarted)
			Log("water: %08X flooded at %.0f%%, plane %.1f hull %.1f..%.1f",
				veh->refID, fraction * 100.0f, waterZ, minZ, maxZ);
		if (result.recovered) {
			Log("water: %08X recovered at %.0f%%", veh->refID,
				fraction * 100.0f);
			s_tracks.erase(veh->refID);
		}
		else if (!track.state.flooded && track.state.floodTime <= 0
			&& fraction < VehicleWater::kFloodFraction)
			s_tracks.erase(veh->refID);
		return result;
	}

	bool MountBlocked(TESObjectREFR* veh, const Config& config)
	{
		if (!veh || !UsesHullWaterDamage(config)) return false;
		float fraction = 0, waterZ = 0, minZ = 0, maxZ = 0;
		auto found = s_tracks.find(veh->refID);
		if (!Sample(veh, config, fraction, waterZ, minZ, maxZ))
			return found != s_tracks.end()
				&& (found->second.state.flooded || found->second.wreckPending);
		if (fraction < VehicleWater::kRecoverFraction) {
			if (found != s_tracks.end()) {
				Log("water: %08X recovered before mount at %.0f%%", veh->refID,
					fraction * 100.0f);
				s_tracks.erase(found);
			}
			return false;
		}
		if (fraction >= VehicleWater::kFloodFraction) {
			Track& track = s_tracks[veh->refID];
			bool newlyFlooded = !track.state.flooded;
			VehicleWater::MarkFlooded(track.state);
			track.fraction = fraction;
			if (newlyFlooded)
				Log("water: %08X mount refused at %.0f%%, plane %.1f hull %.1f..%.1f",
					veh->refID, fraction * 100.0f, waterZ, minZ, maxZ);
			return true;
		}
		return found != s_tracks.end()
			&& (found->second.state.flooded || found->second.wreckPending);
	}

	static void Destroy(UInt32 refID, const Services& services)
	{
		auto found = s_tracks.find(refID);
		if (found == s_tracks.end() || !found->second.wreckPending) return;
		float fraction = found->second.fraction;
		float destroyTime = found->second.state.destroyTime;
		TESForm* form = LookupForm(refID);
		TESObjectREFR* veh = form && (form->IsActor()
			|| form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form : nullptr;
		if (!veh) {
			s_tracks.erase(found);
			return;
		}
		float health = services.health(veh);
		Log("water: %08X submerged at %.0f%% for %.2fs, wrecking without blast",
			refID, fraction * 100.0f, destroyTime);
		bool actor = veh->IsActor();
		bool oneBody = OneBody::IsHull(refID);
		services.damage(veh, health > 0 ? health + 1.0f : 1.0f, false);
		if (!actor && oneBody) return;
		form = LookupForm(refID);
		veh = form && (form->IsActor() || form->typeID == kFormType_TESObjectREFR)
			? (TESObjectREFR*)form : nullptr;
		if (veh) services.swapWreck(veh);
		else s_tracks.erase(refID);
	}

	void UpdateTracked(float dt, const Services& services)
	{
		UInt32 doomed[kDestroyBatch];
		UInt32 doomedCount = 0;
		for (auto it = s_tracks.begin(); it != s_tracks.end();) {
			Track& track = it->second;
			if (track.wreckPending || services.isDriving(it->first)) {
				++it;
				continue;
			}
			TESForm* form = LookupForm(it->first);
			TESObjectREFR* veh = form && (form->IsActor()
				|| form->typeID == kFormType_TESObjectREFR)
				? (TESObjectREFR*)form : nullptr;
			Config* config = veh ? services.profile(veh) : nullptr;
			if (!veh || !veh->parentCell || veh->GetDisabled() || veh->IsDeleted()
				|| services.health(veh) <= 0 || !config || !UsesHullWaterDamage(*config)) {
				it = s_tracks.erase(it);
				continue;
			}
			float fraction = 0, waterZ = 0, minZ = 0, maxZ = 0;
			if (!Sample(veh, *config, fraction, waterZ, minZ, maxZ)) {
				VehicleWater::Update(track.state, -1, 0);
				++it;
				continue;
			}
			track.fraction = fraction;
			VehicleWater::Result result = VehicleWater::Update(track.state,
				fraction, dt);
			if (result.recovered) {
				Log("water: %08X recovered at %.0f%%", veh->refID,
					fraction * 100.0f);
				it = s_tracks.erase(it);
				continue;
			}
			if (!track.state.flooded && track.state.floodTime <= 0
				&& fraction < VehicleWater::kFloodFraction) {
				it = s_tracks.erase(it);
				continue;
			}
			if (result.destroy) {
				if (doomedCount < kDestroyBatch) {
					track.wreckPending = true;
					doomed[doomedCount++] = veh->refID;
				}
			}
			++it;
		}
		for (UInt32 i = 0; i < doomedCount; i++) Destroy(doomed[i], services);
	}

	bool TakeWreckCause(UInt32 refID)
	{
		auto found = s_tracks.find(refID);
		if (found == s_tracks.end() || !found->second.wreckPending) return false;
		s_tracks.erase(found);
		return true;
	}

	void Forget(UInt32 refID)
	{
		s_tracks.erase(refID);
	}

	void Reset()
	{
		s_tracks.clear();
	}
}
