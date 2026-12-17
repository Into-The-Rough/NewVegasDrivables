#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameOSDepend.h"
#include "nvse/GameProcess.h"
#include "nvse/GameSettings.h"
#include "FovProbe.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#if DRIVABLES_BUILD_MODE == 0
#include "drivables/ActorAnimationApi.h"
#include "drivables/HorseFalls.h"
#include "drivables/RideApi.h"
#include "drivables/ThermalView.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/VehicleRefApi.h"
#endif
#include <cmath>
#include <cstring>

namespace Drivables::FovProbe {
	constexpr float kWindow = 3.0f, kInterval = 0.25f;
	static const char* s_reason = nullptr;
	static float s_left = 0, s_next = 0;
	static int s_lastPov = -1;
	static AnimData* s_lastArms = nullptr;

	void Arm(const char* reason)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		s_reason = reason;
		s_left = kWindow;
		s_next = 0;
	}

#if DRIVABLES_BUILD_MODE == 0
	static unsigned s_exitHorse;
	static std::uint64_t s_exitGeneration;
	static float s_exitAge;
	static unsigned s_exitSample;

	static void DumpHorse(PlayerCharacter* player, unsigned id, float age)
	{
		auto* ref = ResolveVehicleRef(id);
		bool actor = ref && ref->IsActor();
		bool deleted = ref && ref->IsDeleted();
		bool disabled = ref && !deleted && ref->GetDisabled();
		if (!actor || deleted || disabled) {
			Log("horse exit visibility: %08X t %.2f resolved %u actor %u deleted %u disabled %u", id, age, ref != nullptr, actor, deleted, disabled);
			return;
		}
		auto* horse = static_cast<Actor*>(ref);
		auto motion = HorseFalls::Read(horse, reinterpret_cast<bhkCharacterController*>(GetCharCtrl(horse)));
		auto* root = horse->GetRefNiNode();
		static NiFixedString name = NiFixedString::Intern("Horse Body");
		auto* shape = root ? root->GetObjectByName(&name) : nullptr;
		auto* body = shape ? shape->GetNiGeometry() : nullptr;
		auto* shader = body ? body->shaderProp : nullptr;
		auto* fade = root ? root->GetFadeNode() : nullptr;
		auto* bound = body ? body->m_kWorldBound : nullptr;
		const NiVector3 absent(0, 0, 0);
		const auto& pos = horse->position;
		const auto& rootPos = root ? root->m_transformWorld.translate : absent;
		const auto& center = bound ? bound->center : absent;
		float x = -1, y = -1;
		bool ahead = false;
		bool projected = bound && ThermalView::WorldToView(center, &x, &y, &ahead);
		int onScreen = projected ? int(ahead && x >= 0 && x <= 1 && y >= 0 && y <= 1) : -1;
		float dx = player->position.x - pos.x, dy = player->position.y - pos.y;
		float c = std::cos(horse->rotation.z), s = std::sin(horse->rotation.z);
		Log("horse exit visibility: %08X t %.2f cell %08X life %u pos %.1f/%.1f/%.1f ctrl %u vel %.2f/%.2f/%.2f "
			"root %p flags %08X at %.1f/%.1f/%.1f fade %.3f body %p flags %08X bound %.1f/%.1f/%.1f r %.1f alpha %.3f/%.3f "
			"player side/fwd %.1f/%.1f center-on-screen %d uv %.2f/%.2f",
			id, age, horse->parentCell ? horse->parentCell->refID : 0, horse->lifeState, pos.x, pos.y, pos.z,
			motion.valid, motion.velocity.x, motion.velocity.y, motion.velocity.z,
			root, root ? root->m_flags : 0, rootPos.x, rootPos.y, rootPos.z, fade ? fade->currentFade : -1.f,
			body, body ? body->m_flags : 0, center.x, center.y, center.z, bound ? bound->radius : -1.f,
			shader ? shader->alpha : -1.f, shader ? shader->fadeAlpha : -1.f,
			dx * c - dy * s, dx * s + dy * c, onScreen, x, y);
	}

	static void TickHorse(PlayerCharacter* player, float dt)
	{
		if (!s_exitHorse) return;
		if (s_exitGeneration != VehicleProfiles::LifetimeGeneration() || GetPlayerVehicle() || !player) {
			s_exitHorse = 0;
			return;
		}
		if (!std::isfinite(dt) || dt <= 0) return;
		constexpr float window = 2.f;
		float age = s_exitAge;
		s_exitAge += dt;
		if (age < s_exitSample * kInterval) return;
		unsigned id = s_exitHorse;
		if (age >= window) s_exitHorse = 0;
		if (age >= window + kInterval) return;
		s_exitSample = unsigned(age / kInterval) + 1;
		DumpHorse(player, id, age);
	}
#endif

	void HorseExit(unsigned horseID)
	{
#if DRIVABLES_BUILD_MODE == 0
		s_exitHorse = horseID;
		s_exitGeneration = VehicleProfiles::LifetimeGeneration();
		s_exitAge = 0;
		s_exitSample = 0;
#endif
	}

	static const float* At(const void* base, UInt32 offset) { return (const float*)((const UInt8*)base + offset); }

	static void Dump(PlayerCharacter* pc)
	{
		const UInt8* b = (const UInt8*)pc;
		//world scene graph 0x11deb7c, camera +0xac, built fov +0xbc, frustum +0xdc
		const UInt8* scene = *(const UInt8**)0x11DEB7C;
		const UInt8* cam = scene ? *(const UInt8**)(scene + 0xAC) : nullptr;
		const UInt8* marker = *(const UInt8**)0x11E07D0;
		const UInt8* fp = (const UInt8*)pc->node1stPerson;
		const float* fr = cam ? At(cam, 0xDC) : nullptr;
		const float* cw = cam ? At(cam, 0x8C) : nullptr;
		const float* cl = cam ? At(cam, 0x58) : nullptr;
		const float* mw = marker ? At(marker, 0x8C) : nullptr;
		const float* fw = fp ? At(fp, 0x8C) : nullptr;
		float camToMarker = cw && mw
			? sqrtf((cw[0] - mw[0]) * (cw[0] - mw[0]) + (cw[1] - mw[1]) * (cw[1] - mw[1]) + (cw[2] - mw[2]) * (cw[2] - mw[2]))
			: -1;
		float frFov = fr && fr[1] > 0 ? 2.0f * atanf(fr[1]) * 57.29578f : -1;
		Log("fov probe [%s] t %.2f pc %.1f/%.1f/%.1f pov %u/%u/%u/%u scene fov %.2f flag %u frustum %.4f/%.4f/%.4f/%.4f (%.1f deg) n/f %.1f/%.0f ortho %u"
			" cam scale %.3f/%.3f local %.1f/%.1f/%.1f to-marker %.1f fp scale %.3f fp %.1f/%.1f/%.1f cam %.1f/%.1f/%.1f"
			" zoom %.1f dist %.1f/%.1f flags %u/%u/%u/%u settings %.1f/%.1f/%.1f/%.1f",
			s_reason ? s_reason : "pov", kWindow - s_left, *At(b, 0x670), *At(b, 0x674), *At(b, 0x678),
			b[0x64A], b[0x64B], b[0x64C], b[0x64D], scene ? *At(scene, 0xBC) : -1, scene ? scene[0xB8] : 0,
			fr ? fr[0] : 0, fr ? fr[1] : 0, fr ? fr[2] : 0, fr ? fr[3] : 0, frFov, fr ? fr[4] : 0, fr ? fr[5] : 0,
			cam ? cam[0xDC + 24] : 0, cam ? *At(cam, 0x64) : 0, cam ? *At(cam, 0x98) : 0,
			cl ? cl[0] : 0, cl ? cl[1] : 0, cl ? cl[2] : 0, camToMarker, fp ? *At(fp, 0x98) : 0,
			fw ? fw[0] : 0, fw ? fw[1] : 0, fw ? fw[2] : 0, cw ? cw[0] : 0, cw ? cw[1] : 0, cw ? cw[2] : 0,
			*(float*)0x11E0B5C, *(float*)0x11E0768, *(float*)0x11E07DC,
			*(UInt8*)0x11E07B8, *(UInt8*)0x11E07B9, *(UInt8*)0x11E07C1, *(UInt8*)0x11E07C3,
			((Setting*)0x120315C)->data.f, ((Setting*)0x1203168)->data.f, ((Setting*)0x1203174)->data.f,
			((Setting*)0x11CDA58)->data.f);
	}

	//a first-person node in camera space, columns 0/1/2 of the camera world rotate
	static void Local(const UInt8* cam, const UInt8* fp, const char* name, float out[3])
	{
		out[0] = out[1] = out[2] = 0;
		const UInt8* node = cam && fp
			? ((const UInt8*(__cdecl*)(const UInt8*, const char*))kAddr_GetObjectByName)(fp, name)
			: nullptr;
		if (!node) return;
		const float* r = At(cam, 0x68);
		const float* c = At(cam, 0x8C);
		const float* n = At(node, 0x8C);
		float d[3] = {n[0] - c[0], n[1] - c[1], n[2] - c[2]};
		for (int j = 0; j < 3; ++j) out[j] = d[0] * r[j] + d[1] * r[3 + j] + d[2] * r[6 + j];
	}

	static void DumpRig(PlayerCharacter* pc)
	{
		const UInt8* scene = *(const UInt8**)0x11DEB7C;
		const UInt8* cam = scene ? *(const UInt8**)(scene + 0xAC) : nullptr;
		const UInt8* fp = (const UInt8*)pc->node1stPerson;
		float rh[3], lh[3], wp[3], sp[3];
		Local(cam, fp, "Bip01 R Hand", rh);
		Local(cam, fp, "Bip01 L Hand", lh);
		Local(cam, fp, "Weapon", wp);
		Local(cam, fp, "Bip01 Spine2", sp);
		const float* fr = fp ? At(fp, 0x68) : nullptr;
		const float* cr = cam ? At(cam, 0x68) : nullptr;
		float fwdDot = fr && cr ? fr[1] * cr[0] + fr[4] * cr[3] + fr[7] * cr[6] : 0;
		Log("fov probe rig: rhand %.1f/%.1f/%.1f lhand %.1f/%.1f/%.1f weapon %.1f/%.1f/%.1f spine2 %.1f/%.1f/%.1f fp-y.cam-x %.3f fp local scale %.3f",
			rh[0], rh[1], rh[2], lh[0], lh[1], lh[2], wp[0], wp[1], wp[2], sp[0], sp[1], sp[2], fwdDot,
			fp ? *At(fp, 0x64) : 0);
	}

	static void DumpRenderCamera(PlayerCharacter* pc)
	{
		//0x8752f2 copies the world frustum to main+0xa0 for the first-person draw
		OSGlobals* main = OSGlobals::GetSingleton();
		const UInt8* camera = main ? (const UInt8*)main->cameraA0 : nullptr;
		const UInt8* root = (const UInt8*)pc->node1stPerson;
		const float* fr = camera ? At(camera, 0xDC) : nullptr;
		const float* pos = camera ? At(camera, 0x8C) : nullptr;
		const float* local = root ? At(root, 0x58) : nullptr;
		Log("fov probe render: camera %p frustum %.6f/%.6f/%.6f/%.6f n/f %.3f/%.1f ortho %u pos %.2f/%.2f/%.2f fp %p hidden %u local %.2f/%.2f/%.2f pov-extra %u/%u",
			camera, fr ? fr[0] : 0, fr ? fr[1] : 0, fr ? fr[2] : 0, fr ? fr[3] : 0,
			fr ? fr[4] : 0, fr ? fr[5] : 0, camera ? camera[0xF4] : 0,
			pos ? pos[0] : 0, pos ? pos[1] : 0, pos ? pos[2] : 0, root,
			root ? (*(const UInt32*)(root + 0x30) & 1) : 0,
			local ? local[0] : 0, local ? local[1] : 0, local ? local[2] : 0,
			((const UInt8*)pc)[0x64E], ((const UInt8*)pc)[0x64F]);
	}

	static void DumpOffsets(PlayerCharacter* pc)
	{
		if (!pc->node1stPerson) return;
		static const char* names[] = {"B42GrbB", "B42GrbL", "B42AttachPointL", "Bip01 R Clavicle"};
		for (const char* name : names) {
			const UInt8* node = ((const UInt8*(__cdecl*)(const void*, const char*))kAddr_GetObjectByName)(pc->node1stPerson, name);
			if (!node) continue;
			const float* local = At(node, 0x58);
			Log("fov probe offset: %s node %p local %.4f/%.4f/%.4f", name, node, local[0], local[1], local[2]);
		}
	}

	static void DumpSequence(const char* kind, UInt32 slot, NiControllerSequence* sequence)
	{
		if (!sequence) return;
		Log("fov probe animation: %s %u seq %p state %u weight %.3f sample %.3f name %.180s",
			kind, slot, sequence, sequence->state, sequence->weight, sequence->lastScaledTime,
			sequence->sequenceName ? sequence->sequenceName : "none");
	}

	static void DumpAnimation(AnimData* arms)
	{
		if (!arms) return;
		NiControllerManager* manager = arms->controllerMngr;
		UInt32 count = manager ? manager->seqArray44.numItems : 0;
		Log("fov probe animation: arms %p manager %p active %u groups %04X/%04X/%04X/%04X/%04X/%04X/%04X/%04X",
			arms, manager, count, arms->animGroupIDs[0], arms->animGroupIDs[1],
			arms->animGroupIDs[2], arms->animGroupIDs[3], arms->animGroupIDs[4],
			arms->animGroupIDs[5], arms->animGroupIDs[6], arms->animGroupIDs[7]);
		for (UInt32 i = 0; i < 8; ++i) DumpSequence("slot", i, arms->animSequence[i]);
		//0xa2e240 walks the manager's active array at +0x44, count +0x4c
		if (!manager || !manager->seqArray44.data || count > 64) return;
		for (UInt32 i = 0; i < count; ++i) {
			NiControllerSequence* sequence = manager->seqArray44.data[i];
			bool slotted = false;
			for (UInt32 slot = 0; slot < 8; ++slot)
				if (sequence == arms->animSequence[slot]) slotted = true;
			if (!slotted) DumpSequence("unslotted", i, sequence);
		}
	}

	void Tick(PlayerCharacter* pc, float dt)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#else
		TickHorse(pc, dt);
#endif
		if (!pc) return;
		AnimData* arms = pc->animData1stPerson;
		if (arms != s_lastArms) {
			s_lastArms = arms;
			if (arms) Arm("arms created");
		}
		int pov = pc->is3rdPerson ? 1 : 0;
		if (s_lastPov != -1 && pov != s_lastPov && (!s_reason || strcmp(s_reason, "exit")))
			Arm(pov ? "pov to 3rd" : "pov to 1st");
		s_lastPov = pov;
		s_next -= dt;
		if (s_next <= 0 && s_left > 0) {
			s_next = kInterval;
			Dump(pc);
			DumpRig(pc);
			DumpRenderCamera(pc);
			DumpOffsets(pc);
			DumpAnimation(arms);
		}
		s_left -= dt;
		if (s_left <= 0) {
			s_left = 0;
			s_reason = nullptr;
		}
	}
}
