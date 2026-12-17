#pragma once
#include "RoadInstrumentPolicy.h"
#include "DashboardAccess.h"
#include "DashboardRuntime.h"
#include "Config.h"
#include "SceneApi.h"
#include "VehicleRefApi.h"
#include "VehicleAddonParts.h"
#include "OneBody.h"
#include "Log.h"

namespace Drivables::RoadInstruments
{
	struct State {
		UInt32 vehicleID = 0, rootIdentity = 0;
		float remaining = 0;
		unsigned mask = 0;
		bool sampled = false;
		const RoadInstrumentPolicy::Rig* rig = nullptr;
		RoadInstrumentPolicy::Rig declared{};
		unsigned generation = 0;
	};
	inline State state;

	inline unsigned Apply(NiAVObject* root, const RoadInstrumentPolicy::Rig& rig,
		const RoadInstrumentPolicy::Needles& needles)
	{
		unsigned mask = 0;
		if (!root) return mask;
		for (unsigned i = 0; i < RoadInstrumentPolicy::kMaxDials; ++i) {
			if (!rig.dials[i].node) continue;
			NiFixedString name = NiFixedString::Intern(rig.dials[i].node);
			NiAVObject* node = root->GetObjectByName(&name);
			if (!node) continue;
			mask |= 1u << i;
			const bool showing = (node->m_flags & NiAVObject::kNiFlag_Hidden) && needles.visible[i];
			node->SetHidden(!needles.visible[i]);
			if (!needles.visible[i]) continue;
			if (rig.dials[i].slide) {
				float& x = node->m_transformLocal.translate.x;
				if (showing || x != needles.angle[i]) {
					x = needles.angle[i];
					NiUpdateData update;
					node->UpdateDownwardPass(update, 0);
				}
				continue;
			}
			NiMatrix33 rotation;
			//0xa59540 writes rows, negative x turns clockwise across the face
			ThisCall(kAddr_MatrixFromEuler, &rotation, -needles.angle[i], 0.0f, 0.0f);
			if (showing || !(node->m_transformLocal.rotate == rotation)) {
				node->m_transformLocal.rotate = rotation;
				NiUpdateData update;
				node->UpdateDownwardPass(update, 0);
			}
		}
		return mask;
	}

	//a reload frees the node names a declared rig points into
	inline bool Stale() { return state.rig == &state.declared && state.generation != VehicleAddonParts::Generation(); }

	inline void Reset()
	{
		if (state.mask && !Stale()) {
			TESObjectREFR* vehicle = ResolveVehicleRef(state.vehicleID);
			if (vehicle && state.rig) Apply(vehicle->GetRefNiNode(), *state.rig, {});
		}
		state = {};
	}

	inline void Update(TESObjectREFR* vehicle, float dt, const DashboardRuntime::Frame& frame)
	{
		if (Stale()) state = {};
		if (!vehicle) { Reset(); return; }
		if (state.vehicleID != vehicle->refID) { Reset(); state.vehicleID = vehicle->refID; }
		NiAVObject* root = vehicle->GetRefNiNode();
		if (state.rootIdentity != (UInt32)root) {
			state = {}; state.vehicleID = vehicle->refID; state.rootIdentity = (UInt32)root;
		}
		if (!root) return;
		if (!state.sampled) {
			const UInt32 profile = OneBody::ProfileFormForRef(vehicle);
			unsigned count = 0;
			const auto* gauges = vehicle->baseForm
				? VehicleAddonParts::Gauges(profile ? profile : vehicle->baseForm->refID, count)
				: nullptr;
			if (gauges) {
				state.declared = {"addon", {}};
				for (unsigned i = 0; i < count && i < RoadInstrumentPolicy::kMaxDials; ++i) state.declared.dials[i] = gauges[i];
				state.rig = &state.declared;
				state.generation = VehicleAddonParts::Generation();
			} else
				for (const auto& rig : RoadInstrumentPolicy::kRigs) {
					NiFixedString name = NiFixedString::Intern(rig.dials[0].node);
					if (root->GetObjectByName(&name)) {
						state.rig = &rig;
						break;
					}
				}
			state.sampled = true;
		}
		if (!state.rig) return;
		state.remaining -= std::isfinite(dt) && dt > 0 ? dt : 0;
		if (state.remaining > 0) return;
		state.remaining = .05f;
		const float fuel = frame.config.fuelOn && frame.config.fuelCap > 0
			? DashboardAccess::Fuel(frame.vehicleID, frame.config) / frame.config.fuelCap : 1;
		float condition = 1;
		unsigned expected = 0;
		for (unsigned i = 0; i < RoadInstrumentPolicy::kMaxDials; ++i) {
			const auto& dial = state.rig->dials[i];
			if (!dial.node) continue;
			expected |= 1u << i;
			if (dial.reading == RoadInstrumentPolicy::kCondition) condition = DashboardAccess::HealthPercent(vehicle) * .01f;
		}
		const unsigned mask = Apply(root, *state.rig,
			RoadInstrumentPolicy::Read(*state.rig, frame.speed, frame.rpm, fuel, condition, frame.throttle));
		if (mask != state.mask)
			Log("%s instruments %08X: pivots %X/%X build " __DATE__ " " __TIME__, state.rig->label, frame.vehicleID, mask, expected);
		state.mask = mask;
	}
}
