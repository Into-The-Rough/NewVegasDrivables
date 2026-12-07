#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameData.h"
#include "nvse/GameProcess.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameUI.h"
#include "nvse/GameSound.h"
#include "nvse/nvse/SafeWrite.h"
#include "drivables/Log.h"
#include "dynamics/ContactFilter.h"
#include "dynamics/DynamicsCore.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/HavokBody.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvAudioBackend.h"
#include "audio/FnvImpactBackend.h"
#include "audio/BicycleAudioState.h"
#include "camera/VehicleCameraState.h"
#include "drivables/ConfigKeys.h"
#include "drivables/RecoveryHeuristic.h"
#include "drivables/VehicleBailout.h"
#include "drivables/VehicleRadio.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#include <map>
#include <new>
#include <set>
#include <algorithm>
#include <intrin.h>
#include <float.h>
#include <cstddef>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include "drivables/CoreState.h"
#include "drivables/PlayerSeat.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/FlightQuery.h"
#include "drivables/Rotorcraft.h"
#include "drivables/RideApi.h"
#include "nvse/PluginAPI.h"
#include "audio/RotorcraftAudioState.h"
#include "audio/PostLoadFade.h"
#include "dynamics/RotorWash.h"
#include "drivables/RotorWashActors.h"
#include "drivables/ParkedVehicles.h"
#include "dynamics/NacelleDynamics.h"
#include "drivables/VertibirdInstruments.h"

namespace Drivables::Rotorcraft
{
	constexpr int kVoiceCount = 5;
	//the bed is lifted so it sits against the one-shots rather than under them
	constexpr float kBedGain = 1.25f;
	//the slap layer rides the bed in flight and rises with load and bank
	constexpr float kSlapBase = 0.4f, kSlapLoad = 0.35f, kSlapBank = 0.35f;
	constexpr float kAudioResponseSeconds = 0.35f;
	constexpr float kVoiceGraceSeconds = 3;
	constexpr float kVoiceRetrySeconds = 5;
	constexpr UInt32 kVoiceMissLimit = 3;
	constexpr float kExteriorNear = 500;
	constexpr float kPlayerNear = 1500;

	struct Voice
	{
		Sound sound;
		float grace = 0;
		float retry = 0;
		UInt32 misses = 0;
	};

	struct WashPatch
	{
		NiVector3 position = { 0, 0, 0 };
		NiVector3 normal = { 0, 0, 1 };
		RotorWash::Surface surface = RotorWash::kNone;
		float clearance = 0;
		float dustiness = 0;
		float strength = 0;
	};

	struct Wash
	{
		WashPatch patches[2];
		UInt32 rootIdentity = 0;
		UInt32 cellID = 0;
		float sampleTimer = 0;
		float logTimer = 0;
		float gain = 0;
		UInt32 loggedMask = 0;
		bool missing = false;
	};

	struct Entry
	{
		RotorDynamics::State rotor;
		NacelleDynamics::State nacelles;
		NacelleDynamics::Input nacelleInput;
		Wash wash;
		VertibirdInstruments::State instruments;
		UInt32 proxyID = 0;
		Voice loops[kVoiceCount];
		float audioTimer = 0;
		float audioAudit = 0;
		float audioLog = 0;
		float nearDistance = kExteriorNear;
		float appliedNear = 0;
		UInt32 playingMask = 0;
		float load = 0;
		float bank = 0;
		float starting = 0;
		float logTimer = 0;
		float nacelleLog = 0;
		bool running = false;
		bool owned = false;
		bool cabin = false;
		bool resume = false;
		bool rotors = true;
		bool missingModel = false;
		bool nacelleSound = false;
		bool missingNacelles = false;
		bool nacelleMeasured = false;
		int loggedPhase = -1;
	};
	//occupied or winding-down birds; stopped entries retire once the nacelles settle
	static std::map<UInt32, Entry> s_rotors;
	constexpr UInt32 kRecordVersion = 2;
	constexpr UInt32 kLegacyRecordBytes = 18;
	constexpr UInt32 kRecordBytes = kLegacyRecordBytes + 2 * sizeof(float);

	static void StopSounds(Entry& e)
	{
		for (Voice& voice : e.loops) {
			if (voice.sound.soundKey != 0xFFFFFFFF) ThisCall(kAddr_SoundStop, &voice.sound);
			voice = Voice();
		}
		e.playingMask = 0;
	}

	static NiAVObject* Find(NiAVObject* root, const char* name)
	{
		if (!root) return nullptr;
		NiFixedString key = NiFixedString::Intern(name);
		return root->GetObjectByName(&key);
	}

	struct NacelleObservation
	{
		float before[2] = {};
		float after[2] = {};
	};

	static bool PresentNacelles(NiAVObject* root, const NacelleDynamics::State& state,
		NacelleObservation* observation = nullptr)
	{
		NiAVObject* wings[] = { Find(root, "LeftWing"), Find(root, "RightWing") };
		if (!wings[0] || !wings[1]) return false;
		const float angles[] = { state.left, state.right };
		for (int i = 0; i < 2; ++i) {
			const NiMatrix33& local = wings[i]->m_transformLocal.rotate;
			if (observation) {
				float angle = std::atan2(local.cr[2][1], local.cr[1][1]);
				observation->before[i] = i && angle > 0 ? angle - RotorDynamics::kTau : angle;
			}
			NiMatrix33 rotation;
			//nif angles use the transpose of the native euler matrix; negate this single axis
			ThisCall(kAddr_MatrixFromEuler, &rotation, -angles[i], 0.0f, 0.0f);
			if (!(local == rotation)) {
				wings[i]->m_transformLocal.rotate = rotation;
				NiUpdateData update;
				wings[i]->UpdateDownwardPass(update, 0);
			}
			if (observation) {
				float angle = std::atan2(local.cr[2][1], local.cr[1][1]);
				observation->after[i] = i && angle > 0 ? angle - RotorDynamics::kTau : angle;
			}
		}
		return true;
	}

	void RestoreParkedNacelles(UInt32 hullID, NiAVObject* root)
	{
		//the 4 hz hull audit also catches new roots and parked birds absent from the cosave
		if (!root || s_rotors.find(hullID) != s_rotors.end()) return;
		PresentNacelles(root, NacelleDynamics::State());
	}

	bool ConsumeNacelleSound(UInt32 hullID)
	{
		auto it = s_rotors.find(hullID);
		if (it == s_rotors.end()) return false;
		bool play = it->second.nacelleSound;
		it->second.nacelleSound = false;
		return play;
	}

	//a mesh names its own wash sample points, rotorcraft fall back to their prop hubs
	static NiAVObject* WashHub(NiAVObject* root, int side)
	{
		NiAVObject* hub = Find(root, side ? "WashHubR" : "WashHubL");
		return hub ? hub : Find(root, side ? "RightProp" : "LeftProp");
	}

	struct WashEmitter
	{
		NiGeometry* object = nullptr;
		NiFloatInterpolator* rate = nullptr;

		int Live() const
		{
			return object && object->geometryData ? object->geometryData->GetVertexCount() : -1;
		}
	};

	static WashEmitter BindWashEmitter(NiAVObject* patch, const char* name)
	{
		NiAVObject* object = Find(patch, name);
		if (!object || *(UInt32*)object != kVtbl_NiParticleSystem) return {};
		NiTimeController* controller = object->m_controller;
		//our asset owns the first controller; no traversal of arbitrary controller chains
		if (!controller || *(UInt32*)controller != kVtbl_NiPSysEmitterCtlr
			|| controller->target != object) return {};
		NiInterpolator* interpolator = ((NiInterpController*)controller)->GetInterpolator(0);
		if (!interpolator || *(UInt32*)interpolator != kVtbl_NiFloatInterpolator) return {};
		NiFloatInterpolator* rate = (NiFloatInterpolator*)interpolator;
		if (rate->data) return {};
		return { (NiGeometry*)object, rate };
	}

	static bool Finite(const NiVector3& point)
	{
		return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
	}

	static void SampleWash(TESObjectREFR* hull, TESObjectREFR* proxy,
		const NiVector3& hub, WashPatch& patch)
	{
		float groundZ = 0;
		int material = -1;
		NiVector3 normal;
		bool complete = false;
		bool ground = ProbeRotorSurface(hub, VehicleFilterInfo(hull, LAYER_CAMERAPICK),
			&groundZ, &material, hull, proxy ? proxy : hull, &normal, complete);
		if (!complete) { patch = WashPatch(); return; }
		float waterZ = -FLT_MAX;
		bool water = ProbeWaterHeight(hub, hull->parentCell, waterZ);
		RotorWash::Surface previous = patch.surface;
		float surfaceZ = 0;
		patch.surface = RotorWash::Select(hub.z, ground, groundZ, water, waterZ, surfaceZ);
		patch.position = { hub.x, hub.y, surfaceZ + 8 };
		patch.clearance = hub.z - surfaceZ;
		patch.normal = { 0, 0, 1 };
		patch.dustiness = 0;
		if (patch.surface == RotorWash::kDust) {
			float length = Finite(normal) ? std::sqrt(normal.x * normal.x
				+ normal.y * normal.y + normal.z * normal.z) : 0;
			if (length <= 0.001f || normal.z / length < 0.35f) patch.surface = RotorWash::kNone;
			else patch.normal.SetPS(normal * (1 / length));
			patch.dustiness = LooseGroundMaterial(material) ? 1.0f : 0.18f;
			if (material == kHavokWater) {
				patch.surface = RotorWash::kWater;
				patch.normal = {0, 0, 1};
			}
		}
		if (patch.surface != previous || patch.surface == RotorWash::kNone) patch.strength = 0;
	}

	static void PositionWash(NiAVObject* node, const WashPatch& patch)
	{
		NiTransform inverse;
		node->m_parent->m_transformWorld.GetInverse(inverse);
		NiMatrix33 surface;
		float pitch = std::atan2(patch.normal.y, patch.normal.z);
		float roll = -std::atan2(patch.normal.x, std::hypot(patch.normal.y, patch.normal.z));
		ThisCall(kAddr_MatrixFromEuler, &surface, pitch, roll, 0.0f);
		node->m_transformLocal.rotate = inverse.rotate;
		node->m_transformLocal.rotate.MultiplyMatrices(surface);
		node->m_transformLocal.translate.SetPS((inverse.rotate * patch.position.PS())
			* _mm_set_ps1(inverse.scale) + inverse.translate.PS());
		node->m_transformLocal.scale = inverse.scale;
		NiUpdateData update;
		node->UpdateDownwardPass(update, 0);
	}

	static void UpdateWash(TESObjectREFR* hull, NiNode* root, Entry& entry, float dt, bool allowed)
	{
		Wash& wash = entry.wash;
		UInt32 cellID = hull->parentCell ? hull->parentCell->refID : 0;
		if (wash.rootIdentity != (UInt32)root || wash.cellID != cellID) {
			wash = Wash();
			wash.rootIdentity = (UInt32)root;
			wash.cellID = cellID;
		}
		NiAVObject* nodes[] = { Find(root, "RotorWashL"), Find(root, "RotorWashR") };
		WashEmitter dust[] = { BindWashEmitter(nodes[0], "RotorDustL"), BindWashEmitter(nodes[1], "RotorDustR") };
		WashEmitter spray[] = { BindWashEmitter(nodes[0], "RotorSprayL"), BindWashEmitter(nodes[1], "RotorSprayR") };
		bool missing = !dust[0].rate || !dust[1].rate || !spray[0].rate || !spray[1].rate;
		if (missing != wash.missing) {
			wash.missing = missing;
			Log("vertibird wash %08X: model %s", hull->refID, missing ? "missing wash nodes/controllers" : "rebound");
		}
		for (int i = 0; i < 2; i++) {
			if (dust[i].rate) dust[i].rate->value = 0;
			if (spray[i].rate) spray[i].rate->value = 0;
		}
		wash.gain = 0;
		if (missing || !allowed || entry.rotor.speed <= 0.01f) {
			wash.sampleTimer = 0;
			for (WashPatch& patch : wash.patches) patch = WashPatch();
			return;
		}
		NiAVObject* hubs[] = { WashHub(root, 0), WashHub(root, 1) };
		TESForm* proxyForm = entry.proxyID ? LookupForm(entry.proxyID) : nullptr;
		TESObjectREFR* proxy = proxyForm && proxyForm->GetIsReference() ? (TESObjectREFR*)proxyForm : nullptr;
		wash.sampleTimer -= dt;
		bool sample = wash.sampleTimer <= 0;
		if (sample) wash.sampleTimer = RotorWash::kSampleSeconds;
		UInt32 mask = 0;
		//propeller art axes are tilted/mirrored; flight lift follows the hull's up axis
		float down = root->m_transformWorld.rotate.cr[2][2];
		for (int i = 0; i < 2; i++) {
			WashPatch& patch = wash.patches[i];
			if (!hubs[i] || !nodes[i]->m_parent || !std::isfinite(nodes[i]->m_parent->m_transformWorld.scale)
				|| nodes[i]->m_parent->m_transformWorld.scale <= 0.001f) { patch = WashPatch(); continue; }
			const NiVector3& hub = hubs[i]->m_transformWorld.translate;
			if (!Finite(hub)) { patch = WashPatch(); continue; }
			if (sample) SampleWash(hull, proxy, hub, patch);
			float travel = std::hypot(hub.x - patch.position.x, hub.y - patch.position.y);
			float clearance = hub.z - (patch.position.z - 8);
			if (patch.surface == RotorWash::kNone || travel > RotorWash::kMaxSampleTravel
				|| std::fabs(clearance - patch.clearance) > RotorWash::kMaxSampleTravel) {
				patch.strength = 0;
				continue;
			}
			float target = RotorWash::Strength(entry.rotor.speed, clearance, down);
			patch.strength = RotorWash::Approach(patch.strength, target, dt);
			PositionWash(nodes[i], patch);
			if (patch.surface == RotorWash::kWater) spray[i].rate->value = RotorWash::kSprayBirths * patch.strength;
			else dust[i].rate->value = RotorWash::kDustBirths * patch.strength * patch.dustiness;
			wash.gain += patch.strength * 0.5f;
			mask |= (UInt32)patch.surface << (i * 2);
		}
		wash.logTimer -= dt;
		if (mask != wash.loggedMask || (mask && wash.logTimer <= 0)) {
			wash.logTimer = 5;
			wash.loggedMask = mask;
			Log("vertibird wash %08X: surface %u/%u gap %.0f/%.0f strength %.2f/%.2f down %.2f dustiness %.2f/%.2f audio %.2f",
				hull->refID, mask & 3, (mask >> 2) & 3, wash.patches[0].clearance,
				wash.patches[1].clearance, wash.patches[0].strength, wash.patches[1].strength,
				down, wash.patches[0].dustiness, wash.patches[1].dustiness, wash.gain);
			Log("vertibird wash particles %08X: dust rate %.1f/%.1f live %d/%d clock %.2f/%.2f spray rate %.1f/%.1f live %d/%d clock %.2f/%.2f",
				hull->refID, dust[0].rate->value, dust[1].rate->value, dust[0].Live(), dust[1].Live(),
				dust[0].object->m_controller->scaledTime, dust[1].object->m_controller->scaledTime,
				spray[0].rate->value, spray[1].rate->value, spray[0].Live(), spray[1].Live(),
				spray[0].object->m_controller->scaledTime, spray[1].object->m_controller->scaledTime);
		}
	}

	static bool HullHasRotors(UInt32 hullID)
	{
		Config* profile = ProfileForForm(OneBody::ProfileFormForHull(hullID));
		return !profile || UsesRotorcraftPresentation(*profile);
	}

	void Begin(UInt32 hullID)
	{
		if (!hullID || s_rotors.find(hullID) != s_rotors.end()) return;
		Entry& entry = s_rotors[hullID];
		entry.rotors = HullHasRotors(hullID);
		TESForm* form = LookupForm(hullID);
		if (form && form->GetIsReference()) {
			NiNode* root = ((TESObjectREFR*)form)->GetRefNiNode();
			NiAVObject* prop = root ? Find(root, "LeftProp") : nullptr;
			if (prop) {
				const NiMatrix33& m = prop->m_transformLocal.rotate;
				float angle = std::atan2(m.cr[1][0], m.cr[0][0]);
				if (std::isfinite(angle)) entry.rotor.angle = angle < 0
					? angle + RotorDynamics::kTau : angle;
			}
		}
	}

	void PrepareResume(UInt32 hullID)
	{
		if (!hullID || s_rotors.find(hullID) != s_rotors.end()) return;
		Entry& e = s_rotors[hullID];
		e.rotors = HullHasRotors(hullID);
		//old cosaves already resumed the engine running; restore flight rotor speed too
		e.rotor.speed = 1;
		e.rotor.flight = true;
		e.rotor.phase = RotorDynamics::kFlight;
		NacelleDynamics::Input pose;
		pose.flight = true;
		e.nacelles = NacelleDynamics::Target(pose);
		e.running = e.resume = true;
	}

	bool ResumeEngine(UInt32 hullID, bool& running, float& starting)
	{
		auto it = s_rotors.find(hullID);
		if (it == s_rotors.end() || !it->second.resume) return false;
		Entry& e = it->second;
		running = e.running;
		starting = e.starting;
		e.resume = false;
		Log("vertibird rotor %08X: resume speed %.2f flight %u engine %u start %.2f",
			hullID, e.rotor.speed, e.rotor.flight, running, starting);
		return true;
	}

	RotorDynamics::Output Get(UInt32 hullID)
	{
		auto it = s_rotors.find(hullID);
		return it == s_rotors.end() ? RotorDynamics::Output()
			: RotorDynamics::Present(it->second.rotor);
	}

	void SetBank(UInt32 hullID, float bank)
	{
		auto it = s_rotors.find(hullID);
		if (it != s_rotors.end()) it->second.bank = bank < 0 ? 0 : bank > 1 ? 1 : bank;
	}

	float AudioLoad(UInt32 hullID)
	{
		auto it = s_rotors.find(hullID);
		return it == s_rotors.end() ? 0 : it->second.load;
	}

	static bool Present(UInt32 hullID, NiNode* root, Entry& e)
	{
		bool audit = e.owned && e.nacelleLog <= 0;
		NacelleObservation observation;
		bool missingNacelles = !PresentNacelles(root, e.nacelles, audit ? &observation : nullptr);
		if (missingNacelles != e.missingNacelles) {
			e.missingNacelles = missingNacelles;
			Log("vertibird nacelles %08X: %s", hullID, missingNacelles ? "missing wing nodes" : "rebound");
		}
		if (audit) {
			e.nacelleLog = 2;
			if (!missingNacelles) {
				NacelleDynamics::State target = NacelleDynamics::Target(e.nacelleInput);
				Log("vertibird nacelle pose %08X: forward %.2f measured %u flight %u climb %u mode %u "
					"target %.3f/%.3f state %.3f/%.3f before %.3f/%.3f after %.3f/%.3f root %p",
					hullID, e.nacelleInput.speed, e.nacelleMeasured, e.nacelleInput.flight, e.nacelleInput.climb,
					e.nacelles.mode, target.left, target.right, e.nacelles.left, e.nacelles.right,
					observation.before[0], observation.before[1], observation.after[0], observation.after[1], root);
			}
		}
		NiAVObject* props[2] = { Find(root, "LeftProp"), Find(root, "RightProp") };
		NiAVObject* blurs[2] = { Find(root, "PropBlurLeft"), Find(root, "PropBlurRight") };
		//:0 is the blade set, :1 the hub cap
		NiAVObject* blades[2] = {Find(props[0], "LeftProp:0"), Find(props[1], "RightProp:0")};
		bool missing = !props[0] || !props[1] || !blurs[0] || !blurs[1] || !blades[0] || !blades[1];
		if (missing != e.missingModel) {
			e.missingModel = missing;
			Log("vertibird rotor %08X: model %s, visual update %s", hullID,
				missing ? "incomplete" : "rebound",
				missing ? "skipped" : "restored");
		}
		if (missing) return false;
		RotorDynamics::Output out = RotorDynamics::Present(e.rotor);
		for (int i = 0; i < 2; i++) {
			NiMatrix33& spin = props[i]->m_transformLocal.rotate;
			//the right prop is authored a half turn about x inside its mirrored nacelle, a spin about z keeps cr[2][2]
			bool inverted = spin.cr[2][2] < 0;
			//native z rotation has the opposite sign to the established prop spin
			ThisCall(kAddr_MakeZRotation, &spin, -out.angle);
			if (inverted) {
				for (int c = 0; c < 3; c++) {
					spin.cr[1][c] = -spin.cr[1][c];
					spin.cr[2][c] = -spin.cr[2][c];
				}
			}
			blurs[i]->m_transformLocal.scale = 0.001f + 0.999f * out.blur;
			//blur is a child of the prop pivot
			blades[i]->SetHidden(out.blur >= 0.98f);
			NiUpdateData update;
			props[i]->UpdateDownwardPass(update, 0);
		}
		return true;
	}

	void Reset()
	{
		RotorWashActors::Reset();
		for (auto& item : s_rotors) {
			Entry& e = item.second;
			StopSounds(e);
			TESForm* form = LookupForm(item.first);
			NiNode* root = form && form->GetIsReference()
				? ((TESObjectREFR*)form)->GetRefNiNode() : nullptr;
			if (e.rotors) VertibirdInstruments::Hide(root);
			//same-cell loads can keep this 3d even when the new save has no rotor entry
			float speed = e.rotor.speed;
			e.rotor.speed = 0;
			e.nacelles = NacelleDynamics::State();
			bool applied = root && e.rotors && Present(item.first, root, e);
			if (root && e.rotors) UpdateWash((TESObjectREFR*)form, root, e, 0, false);
			Log("vertibird rotor %08X: reset pose speed %.3f root %p applied %u",
				item.first, speed, root, applied);
		}
		s_rotors.clear();
	}

	static void Audio(UInt32 hullID, Entry& e, const NiVector3& position, bool player)
	{
		RotorDynamics::Output rotor = RotorDynamics::Present(e.rotor);
		if (rotor.speed <= 0.01f) { StopSounds(e); return; }
		//the occupant hears the bed in the cabin, not from a point in the world: the player's
		//voices are flat, a bird heard from outside is placed. a change of seat re-acquires
		if (player != e.cabin) { StopSounds(e); e.cabin = player; }
		if (!BSWin32Audio::Get()) return;
		static const char* paths[] = {
			"Data\\Sound\\fx\\drivables\\vertibird\\rotor_idle_lp.wav",
			"Data\\Sound\\fx\\drivables\\vertibird\\rotor_cruise_lp.wav",
			"Data\\Sound\\fx\\drivables\\vertibird\\rotor_strain_lp.wav",
			"Data\\Sound\\fx\\drivables\\vertibird\\wash\\wash_a.wav",
			"Data\\Sound\\fx\\drivables\\vertibird\\rotor_slap_lp.wav" };
		RotorcraftAudio::Input input;
		input.idleRPM = RotorDynamics::kIdleSpeed;
		input.redlineRPM = 1;
		input.rpm = rotor.speed;
		input.throttle = input.torqueNorm = e.load;
		RotorcraftAudio::Output mix = RotorcraftAudio::MixShaft(input);
		float slap = rotor.flight ? rotor.gain * (kSlapBase + kSlapLoad * e.load + kSlapBank * e.bank) : 0;
		if (slap > 1) slap = 1;
		float gains[] = { mix.idleWeight * rotor.gain * kBedGain, mix.cruiseWeight * rotor.gain * kBedGain,
			mix.strainWeight * rotor.gain * kBedGain, e.wash.gain * 0.7f, slap };
		for (int i = 0; i < 3; i++) if (gains[i] > 1) gains[i] = 1;
		bool audit = e.audioAudit <= 0;
		if (audit) e.audioAudit = 1;
		UInt32 playing = e.playingMask;
		for (int i = 0; i < kVoiceCount; i++) {
			Voice& voice = e.loops[i];
			Sound& sound = voice.sound;
			float gain = gains[i];
			if (player) gain *= PlayerLoadAudioGain();
			if (audit && sound.soundKey != 0xFFFFFFFF) {
				bool live = ThisCall<bool>(0xAD8930, &sound);
				if (live) playing |= 1u << i;
				else playing &= ~(1u << i);
				if (live || gain < 0.01f || voice.grace > 0) voice.misses = 0;
				else if (++voice.misses >= kVoiceMissLimit) {
					Log("vertibird audio %08X: voice %d key %08X stopped, restarting",
						hullID, i, sound.soundKey);
					ThisCall(kAddr_SoundStop, &sound);
					voice = Voice();
				}
			}
			bool fresh = sound.soundKey == 0xFFFFFFFF;
			if (i >= 3 && fresh && gain <= 0.001f) continue;
			if (fresh && voice.retry > 0) continue;
			if (fresh) {
				BSAudioManager::Get()->InitSoundPath(sound, paths[i], e.cabin
					? BSGameSound::kFlag_2D | BSGameSound::kFlag_Loop | BSGameSound::kFlag_UnkBit8
					: BSGameSound::kFlag_3D | BSGameSound::kFlag_Loop | BSGameSound::kFlag_UnkBit7 | BSGameSound::kFlag_UnkBit8);
				voice.grace = kVoiceGraceSeconds;
				if (sound.soundKey == 0xFFFFFFFF) {
					voice.retry = kVoiceRetrySeconds;
					Log("vertibird audio %08X: voice %d unavailable, retry in 5s", hullID, i);
					continue;
				}
				Log("vertibird audio %08X: voice %d acquired key %08X", hullID, i, sound.soundKey);
			}
			if (!e.cabin) {
				if (fresh || std::fabs(e.nearDistance - e.appliedNear) >= 1)
					ThisCall(0xAD8BE0, &sound, e.nearDistance, 4000.0f);
				sound.SetPos(position);
			}
			sound.SetSpeed(rotor.pitch);
			ThisCall(kAddr_SoundSetVolume, &sound, gain);
			if (fresh) sound.Play();
		}
		if (std::fabs(e.nearDistance - e.appliedNear) >= 1) e.appliedNear = e.nearDistance;
		if (audit && (playing != e.playingMask || (player && e.audioLog <= 0))) {
			e.audioLog = 5;
			Log("vertibird audio %08X: shaft %.3f load %.2f gain %.2f/%.2f/%.2f wash %.2f slap %.2f pitch %.2f playing %u%u%u%u%u near %.0f player %u cabin %u",
				hullID, rotor.speed, mix.load, gains[0], gains[1], gains[2], gains[3], gains[4], rotor.pitch,
				(playing & 1) != 0, (playing & 2) != 0, (playing & 4) != 0,
				(playing & 8) != 0, (playing & 16) != 0, e.nearDistance, player, e.cabin ? 1u : 0u);
		}
		e.playingMask = playing;
	}

	void Update(float dt)
	{
		if (!std::isfinite(dt) || dt <= 0 || dt > 0.5f) return;
		for (auto& item : s_rotors) item.second.owned = false;
		for (UInt32 slot = 0; slot <= kMaxAiSessions; slot++) {
			VehicleSessionState& b = slot ? s_aiSessions[slot - 1] : s_playerSession;
			if (!b.driveActive || !IsVtolAircraft(b.cfg)) continue;
			auto it = s_rotors.find(b.vehRefID);
			if (it == s_rotors.end()) continue;
			Entry& e = it->second;
			e.owned = true;
			e.rotors = UsesRotorcraftPresentation(b.cfg);
			e.proxyID = b.hkProxyID;
			e.resume = false;
			e.running = b.engineDemand.running;
			e.starting = b.engineDemand.startTimer > 0 ? b.engineDemand.startTimer : 0;
			float load = (std::max)(std::fabs(b.hoverVertCmd) / 16.0f,
				std::sqrt(b.planarMotion.fvWX * b.planarMotion.fvWX + b.planarMotion.fvWY * b.planarMotion.fvWY) / 24.0f);
			RotorcraftDamage::Performance damage = RotorcraftDamage::Evaluate(
				b.engineDemand.healthFraction, b.rotorDamageTime, e.rotor.speed, true, b.vehRefID);
			load = (std::max)(load, damage.rattle
				* (0.8f + 0.2f * std::sin(b.rotorDamageTime * 2.1f)));
			load = RotorcraftAudio::Clamp(RotorcraftAudio::Finite(load, 0), 0, 1);
			e.load += (load - e.load) * (1.0f - std::exp(-dt / kAudioResponseSeconds));
			bool gearDown = false;
			float rest = OneBody::GearMinimumGap(b.vehRefID, &gearDown);
			const FlightPlanner::State& flight = b.flight;
			bool support = flight.supportEverSeen && flight.supportAge <= FlightPlanner::kSupportGraceSeconds;
			RotorDynamics::Input input;
			input.motor = e.running || e.starting > 0;
			input.climb = b.hoverClimbRequested;
			input.airborne = support && flight.supportGap > (rest > 0 ? rest : 32.0f) + 60.0f;
			input.settled = support && gearDown && flight.landingSite.status == LandingFootprint::kSafe
				&& flight.landingSite.gap <= rest + 3.0f
				&& std::fabs(flight.snap.velocity.z) < 0.3f
				&& std::hypot(flight.snap.velocity.x, flight.snap.velocity.y) < 1.0f;
			RotorDynamics::Update(e.rotor, input, dt);
			NacelleDynamics::Input pose;
			pose.flight = e.rotor.flight;
			pose.climb = input.climb;
			pose.speed = FlightPlanner::GameToMetres(b.planarMotion.speed);
			e.nacelleMeasured = b.flightAuthority && flight.snap.hasBody
				&& flight.snap.proxyRefID == b.vehRefID && std::isfinite(flight.snap.yaw)
				&& std::isfinite(flight.snap.velocity.x) && std::isfinite(flight.snap.velocity.y);
			if (e.nacelleMeasured) pose.speed = std::sin(flight.snap.yaw) * flight.snap.velocity.x
				+ std::cos(flight.snap.yaw) * flight.snap.velocity.y;
			e.nacelleInput = pose;
			e.nacelleLog -= dt;
			if (e.rotors && NacelleDynamics::Update(e.nacelles, pose, dt)) {
				e.nacelleSound = e.rotor.speed > 0.01f;
				Log("vertibird nacelles %08X: mode %u angle %.3f/%.3f speed %.2f measured %u climb %u",
					b.vehRefID, e.nacelles.mode, e.nacelles.left, e.nacelles.right,
					pose.speed, e.nacelleMeasured, pose.climb);
			}
		}
		unsigned washBirds = 0;
		//the craft the player flies or rides in: its wash is never the one left out, its rotor bed is heard from inside
		UInt32 own = s_playerSession.driveActive ? s_playerSession.vehRefID : PlayerSeat::Vehicle();
		if (own && s_rotors.count(own)) washBirds = 1;
		RotorWashActors::Field fields[RotorWash::kMaxBirds * 2];
		unsigned fieldCount = 0;
		for (auto it = s_rotors.begin(); it != s_rotors.end();) {
			Entry& e = it->second;
			bool player = own && own == it->first;
			//keep the player's own rotor bed close; fade back to exterior distance after exit
			float nearTarget = player ? kPlayerNear : kExteriorNear;
			e.nearDistance += (nearTarget - e.nearDistance) * (1.0f - std::exp(-dt / kAudioResponseSeconds));
			e.audioAudit -= dt;
			e.audioLog -= dt;
			for (Voice& voice : e.loops) {
				voice.grace -= dt;
				voice.retry -= dt;
			}
			if (!e.owned) {
				//scripted rides may wait for cell/driver streaming after the cosave loads
				if (e.resume && RideStateForVehicle(it->first) == kState_Pending) {
					++it;
					continue;
				}
				e.resume = false;
				e.running = false; e.starting = 0;
				e.load *= std::exp(-dt / kAudioResponseSeconds);
				RotorDynamics::Update(e.rotor, RotorDynamics::Input(), dt);
				NacelleDynamics::Input pose;
				VehicleSessionState* coast = UnoccupiedCoastBank(it->first);
				pose.flight = coast && coast->airborne;
				NacelleDynamics::Update(e.nacelles, pose, dt);
				e.nacelleSound = false;
			}
			TESForm* form = LookupForm(it->first);
			TESObjectREFR* hull = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
			NiNode* root = hull ? hull->GetRefNiNode() : nullptr;
			if (e.rotors) VertibirdInstruments::Update(e.instruments, root, it->first, dt, e.owned);
			if (root) {
				NiVector3 position = hull->position;
				if (e.rotors) Present(it->first, root, e);
				PlayerCharacter* listener = PlayerCharacter::GetSingleton();
				bool nearby = listener && listener->parentCell && hull->parentCell
					&& (listener->parentCell == hull->parentCell
						|| (listener->parentCell->worldSpace && listener->parentCell->worldSpace == hull->parentCell->worldSpace));
				if (nearby) {
					NiVector3 delta(hull->position - listener->position.PS());
					nearby = Finite(delta) && delta.x * delta.x + delta.y * delta.y + delta.z * delta.z < 5500.0f * 5500.0f;
				}
				bool wash = nearby && e.rotor.speed > 0.01f && (player || washBirds < RotorWash::kMaxBirds);
				if (wash && !player) ++washBirds;
				UpdateWash(hull, root, e, dt, wash);
				if (wash) for (unsigned side = 0; side < 2 && fieldCount < _countof(fields); ++side) {
					const WashPatch& patch = e.wash.patches[side];
					NiAVObject* hub = WashHub(root, side);
					if (patch.surface != RotorWash::kDust || patch.strength < 0.65f || !hub) continue;
					auto& field = fields[fieldCount++];
					field.hullID = hull->refID;
					field.surface = patch.position;
					field.hub = hub->WorldTranslate();
					field.strength = patch.strength;
				}
				e.audioTimer -= dt;
				if (e.audioTimer <= 0) { e.audioTimer = 0.05f; if (e.rotors) Audio(it->first, e, position, player); }
			}
			else { StopSounds(e); e.wash = Wash(); }
			e.logTimer -= dt;
			if (e.loggedPhase != e.rotor.phase || (e.logTimer <= 0
				&& (e.rotor.phase == RotorDynamics::kStarting || e.rotor.phase == RotorDynamics::kStopping))) {
				e.logTimer = 1;
				e.loggedPhase = e.rotor.phase;
				Log("vertibird rotor %08X: phase %u speed %.3f flight %u owned %u motor %u start %.2f",
					it->first, e.rotor.phase, e.rotor.speed, e.rotor.flight, e.owned, e.running, e.starting);
			}
			if (!e.owned && e.rotor.speed == 0 && (!e.rotors || NacelleDynamics::Parked(e.nacelles))) {
				Log("vertibird rotor %08X: stopped nacelles %.3f/%.3f", it->first,
					e.nacelles.left, e.nacelles.right);
				StopSounds(e);
				it = s_rotors.erase(it);
			}
			else ++it;
		}
		RotorWashActors::Update(fields, fieldCount, dt);
	}

	void Save(NVSESerializationInterface* ser)
	{
		if (s_rotors.empty() || !ser->OpenRecord('DROT', kRecordVersion)) return;
		ser->WriteRecord32((UInt32)s_rotors.size());
		for (auto& item : s_rotors) {
			Entry& e = item.second;
			bool pending = e.resume && RideStateForVehicle(item.first) == kState_Pending;
			bool running = pending && e.running;
			float starting = pending ? e.starting : 0;
			for (UInt32 slot = 0; slot <= kMaxAiSessions; slot++) {
				const VehicleSessionState& bank = slot ? s_aiSessions[slot - 1] : s_playerSession;
				if (bank.driveActive && bank.vehRefID == item.first) {
					running = bank.engineDemand.running;
					starting = bank.engineDemand.startTimer > 0 ? bank.engineDemand.startTimer : 0;
					break;
				}
			}
			ser->WriteRecord32(item.first);
			ser->WriteRecordData(&e.rotor.speed, sizeof(float));
			ser->WriteRecordData(&e.rotor.angle, sizeof(float));
			ser->WriteRecordData(&starting, sizeof(float));
			ser->WriteRecord8(e.rotor.flight ? 1 : 0);
			ser->WriteRecord8(running ? 1 : 0);
			ser->WriteRecordData(&e.nacelles.left, sizeof(float));
			ser->WriteRecordData(&e.nacelles.right, sizeof(float));
		}
	}

	void Load(NVSESerializationInterface* ser, UInt32 version, UInt32 length)
	{
		if ((version != 1 && version != kRecordVersion) || length < sizeof(UInt32)) return;
		UInt32 recordBytes = version == 1 ? kLegacyRecordBytes : kRecordBytes;
		UInt32 count = 0;
		if (ser->ReadRecordData(&count, sizeof(count)) != sizeof(count)
			|| count > (length - sizeof(count)) / recordBytes) return;
		for (UInt32 i = 0; i < count; i++) {
			UInt32 id = 0, resolved = 0;
			float speed = 0, angle = 0, starting = 0;
			UInt8 flight = 0, running = 0;
			if (ser->ReadRecordData(&id, 4) != 4 || ser->ReadRecordData(&speed, 4) != 4
				|| ser->ReadRecordData(&angle, 4) != 4 || ser->ReadRecordData(&starting, 4) != 4
				|| ser->ReadRecordData(&flight, 1) != 1 || ser->ReadRecordData(&running, 1) != 1) return;
			NacelleDynamics::Input pose;
			pose.flight = flight != 0;
			NacelleDynamics::State nacelles = NacelleDynamics::Target(pose);
			if (version >= 2 && (ser->ReadRecordData(&nacelles.left, sizeof(float)) != sizeof(float)
				|| ser->ReadRecordData(&nacelles.right, sizeof(float)) != sizeof(float))) return;
			if (!NacelleDynamics::Valid(nacelles.left, nacelles.right)) continue;
			if (!std::isfinite(speed) || speed < 0 || speed > 1 || !std::isfinite(angle)
				|| angle < 0 || angle > RotorDynamics::kTau || !std::isfinite(starting)
				|| starting < 0 || starting > 2 || flight > 1 || running > 1
				|| !ser->ResolveRefID(id, &resolved) || !resolved) continue;
			Entry& e = s_rotors[resolved];
			e.rotors = HullHasRotors(resolved);
			e.rotor.speed = speed; e.rotor.angle = angle; e.rotor.flight = flight != 0;
			e.nacelles = nacelles;
			e.running = running != 0; e.starting = starting; e.resume = true;
		}
	}
}
