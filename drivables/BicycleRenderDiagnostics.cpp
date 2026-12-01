#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/SkidMarks.h"
#include "drivables/CoreState.h"
#include "drivables/BicycleRenderDiagnostics.h"
#include "drivables/BicycleRenderLayout.h"
#include "drivables/WheelClearance.h"
#include "drivables/WheelClearanceQueries.h"
#include "drivables/SuspensionRuntime.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "dynamics/BicycleGroundFit.h"
#include "nvse/nvse/SafeWrite.h"

namespace Drivables {
	UInt32 DrivablesFrame();
	extern NiVector3 s_lastCameraWorld;
	extern bool s_lastCameraValid;
}

namespace Drivables::BicycleRenderDiagnostics {
	constexpr uint32_t kBones = 17;

	struct Wheel {
		uintptr_t node = 0, skin = 0, bones[kBones] = {};
		NiTransform world;
		NiVector3 bonePositions[kBones];
		uint32_t boneCount = 0;
	};

	struct Frame {
		uint32_t ref = 0, frame = 0, serial = 0;
		uintptr_t root = 0;
		bool applied = false, sample = false;
		Fit fit;
		Wheel wheels[2];
	};

	static Frame s_frame;

	//the player's pelvis in the bike's own frame at draw time, a seated rider holds it nearly still
	constexpr float kRiderJumpLog = 0.75f;
	constexpr uint32_t kRiderJumpLogs = 600;
	struct Rider {
		uint32_t frame = 0, ref = 0;
		NiVector3 local = {}, bike = {}, actor = {};
		bool valid = false;
	};
	static Rider s_rider;
	static float s_riderMaxJump = 0, s_riderMinZ = 0, s_riderMaxZ = 0;
	static uint32_t s_riderJumps = 0, s_riderJumpLogs = 0, s_riderFrames = 0;
	constexpr uint32_t kDrawLogs = 20000;
	static uint32_t s_drawLogs = 0;
	static uint32_t s_thread = 0, s_serial = 0, s_drawn = 0, s_count = 0, s_changed = 0;
	static float s_maxMove = 0, s_maxSkinMove = 0;
	static bool s_busy = false;

	static NiSkinInstance* Skin(uint8_t* root, int wheel)
	{
		auto* object = (NiAVObject*)FindWheelNode(root, wheel ? "WheelRL_Geometry" : "WheelFL_Geometry");
		auto* geometry = object ? object->GetNiGeometry() : nullptr;
		return geometry ? geometry->skinInstance : nullptr;
	}

	static uint32_t BoneCount(NiSkinInstance* skin)
	{
		if (!skin || !skin->skinData || !skin->pBones) return 0;
		//0xa862d0 bounds the +0x14 bone array by skin data +0x44
		uint32_t count = ((SkinDataView*)skin->skinData)->boneCount;
		return count <= kBones ? count : 0;
	}

	static float Distance(const NiVector3& a, const NiVector3& b)
	{
		float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
		return std::sqrt(x * x + y * y + z * z);
	}

	static NiVector3 InFrame(const NiAVObject* frame, const NiVector3& point)
	{
		const NiMatrix33& r = frame->m_transformWorld.rotate;
		const NiVector3& t = frame->m_transformWorld.translate;
		float x = point.x - t.x, y = point.y - t.y, z = point.z - t.z;
		return {r.cr[0][0] * x + r.cr[1][0] * y + r.cr[2][0] * z, r.cr[0][1] * x + r.cr[1][1] * y + r.cr[2][1] * z,
			r.cr[0][2] * x + r.cr[1][2] * y + r.cr[2][2] * z};
	}

	static NiAVObject* Pelvis()
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		auto* body = pc ? (uint8_t*)pc->GetRefNiNode() : nullptr;
		return body ? (NiAVObject*)FindWheelNode(body, "Bip01 Pelvis") : nullptr;
	}

	//heights are against the vehicle root, the seat frame is the node the rider is posed on
	static void MeasureDraw(const Frame& captured, uint8_t* root, const NiAVObject* pelvis, const NiVector3& actorAt)
	{
		if (s_drawLogs >= kDrawLogs) return;
		auto* lean = (NiAVObject*)FindWheelNode(root, "##DrvLean");
		auto* seat = (NiAVObject*)FindWheelNode(root, "RotControl");
		if (!lean || !seat) return;
		++s_drawLogs;
		float rootZ = ((NiAVObject*)root)->m_transformWorld.translate.z;
		NiVector3 seated = InFrame(seat, pelvis->m_transformWorld.translate);
		NiVector3 view = {0, 0, 0};
		if (s_lastCameraValid) view = InFrame(seat, s_lastCameraWorld);
		Log("bicycle draw: frame %u fit %u used %u pitch %.5f lift %.3f root z %.2f lean %.2f seat %.2f actor %.2f camera %u %.2f pelvis in seat %.2f/%.2f/%.2f camera in seat %.2f/%.2f/%.2f",
			captured.frame, captured.fit.solved ? captured.fit.status : 99u, captured.fit.applied ? 1u : 0u,
			captured.fit.pitch, captured.fit.lift, rootZ, lean->m_transformWorld.translate.z - rootZ,
			seat->m_transformWorld.translate.z - rootZ, actorAt.z - rootZ, s_lastCameraValid ? 1u : 0u,
			s_lastCameraValid ? s_lastCameraWorld.z - rootZ : 0, seated.x, seated.y, seated.z, view.x, view.y, view.z);
	}

	static void MeasureRider(const Frame& captured, uint8_t* root)
	{
		PlayerCharacter* pc = PlayerCharacter::GetSingleton();
		auto* pelvis = Pelvis();
		auto* bike = (NiAVObject*)root;
		if (!pelvis || !bike) return;
		const NiVector3 local = InFrame(bike, pelvis->m_transformWorld.translate);
		const NiVector3& bikeAt = bike->m_transformWorld.translate;
		const NiVector3& actorAt = pc->position;
		MeasureDraw(captured, root, pelvis, actorAt);
		const bool consecutive = s_rider.valid && s_rider.ref == captured.ref && captured.frame == s_rider.frame + 1;
		if (consecutive) {
			float jump = Distance(local, s_rider.local);
			if (jump > s_riderMaxJump) s_riderMaxJump = jump;
			if (jump > kRiderJumpLog) {
				++s_riderJumps;
				if (s_riderJumpLogs < kRiderJumpLogs) {
					++s_riderJumpLogs;
					Log("bicycle rider jump: frame %u ref %08X pelvis in bike %.2f/%.2f/%.2f moved %.2f (%.2f/%.2f/%.2f), bike dz %.2f, actor dz %.2f, actor to bike z %.2f",
						captured.frame, captured.ref, local.x, local.y, local.z, jump, local.x - s_rider.local.x,
						local.y - s_rider.local.y, local.z - s_rider.local.z, bikeAt.z - s_rider.bike.z,
						actorAt.z - s_rider.actor.z, actorAt.z - bikeAt.z);
				}
			}
		}
		if (!s_riderFrames++ || local.z < s_riderMinZ) s_riderMinZ = local.z;
		if (s_riderFrames == 1 || local.z > s_riderMaxZ) s_riderMaxZ = local.z;
		s_rider = {captured.frame, captured.ref, local, bikeAt, actorAt, true};
		if (captured.sample) {
			Log("bicycle rider render: frame %u ref %08X frames %u pelvis z in bike %.2f..%.2f, largest jump %.2f, jumps over %.2f %u",
				captured.frame, captured.ref, s_riderFrames, s_riderMinZ, s_riderMaxZ, s_riderMaxJump, kRiderJumpLog,
				s_riderJumps);
			s_riderFrames = s_riderJumps = 0;
			s_riderMaxJump = 0;
		}
	}

	static void Measure(const Frame& captured, bool after)
	{
		if (s_frame.serial != captured.serial || DrivablesFrame() != captured.frame
			|| !s_playerSession.driving || s_playerSession.vehRefID != captured.ref) return;
		if (after && !captured.sample) return;
		auto* form = LookupForm(captured.ref);
		if (!form || !form->GetIsReference()) return;
		auto* vehicle = (TESObjectREFR*)form;
		uint8_t* root = GetVehicleNode(vehicle);
		if (!root || (uintptr_t)root != captured.root) return;
		if (!after) MeasureRider(captured, root);
		if (!captured.sample) return;
		for (int i = 0; i < 2; ++i) {
			const auto& before = captured.wheels[i];
			auto* node = (NiAVObject*)FindWheelNode(root, i ? "WheelRL" : "WheelFL");
			if (!node || (uintptr_t)node != before.node) continue;
			BicycleGroundFit::Wheel wheel = {};
			if (!WheelAxis(node, wheel.axis.x, wheel.axis.y, wheel.axis.z, wheel.scale)) continue;
			const auto& at = node->m_transformWorld.translate;
			wheel.centre = {at.x, at.y, at.z};
			float move = Distance(at, before.world.translate), skinMove = 0;
			auto* skin = Skin(root, i);
			uint32_t count = BoneCount(skin), matched = 0;
			if ((uintptr_t)skin == before.skin && count == before.boneCount)
				for (uint32_t b = 0; b < count; ++b) {
					auto* bone = skin->pBones[b];
					if (!bone || (uintptr_t)bone != before.bones[b]) continue;
					++matched;
					float delta = Distance(bone->m_transformWorld.translate, before.bonePositions[b]);
					if (delta > skinMove) skinMove = delta;
				}
			if (move > s_maxMove) s_maxMove = move;
			if (skinMove > s_maxSkinMove) s_maxSkinMove = skinMove;
			if (move > 0.05f || skinMove > 0.05f) ++s_changed;
			if (captured.sample)
				Log("bicycle render: frame %u ref %08X phase %s wheel %d applied %u move %.4f delta %.4f/%.4f/%.4f skinMove %.4f bones %u/%u skinFrame %u matrices %u axis %.4f/%.4f/%.4f scale %.4f",
					captured.frame, captured.ref, after ? "after" : "before", i * 2,
					captured.applied ? 1u : 0u, move,
					at.x - before.world.translate.x, at.y - before.world.translate.y,
					at.z - before.world.translate.z, skinMove, matched, count,
					skin ? skin->frameID : 0, skin ? skin->numMatrices : 0,
					wheel.axis.x, wheel.axis.y, wheel.axis.z, wheel.scale);
		}
		if (after) {
			++s_count;
			if (captured.sample) {
				Log("bicycle render interval: frame %u renders %u changed %u maxMove %.4f maxSkinMove %.4f",
					captured.frame, s_count, s_changed, s_maxMove, s_maxSkinMove);
				s_count = s_changed = 0;
				s_maxMove = s_maxSkinMove = 0;
			}
		}
	}

	template<uint32_t Address>
	class RenderCall {
		static inline CallDetour s_detour;
		using Original = int(__thiscall*)(void*, void*, uint8_t, uint8_t);

		static int __fastcall Hook(void* self, void*, void* target, uint8_t menu, uint8_t pipboy)
		{
			auto original = (Original)s_detour.GetOverwrittenAddr();
			if (GetCurrentThreadId() != s_thread || s_busy || !s_frame.ref || s_drawn == s_frame.serial)
				return original(self, target, menu, pipboy);
			s_busy = true;

			struct Guard {
				~Guard() { s_busy = false; }
			} guard;

			Frame captured = s_frame;
			s_drawn = captured.serial;
			Measure(captured, false);
			int result = original(self, target, menu, pipboy);
			//resolve again after rendering, no scene pointer crosses the original call
			Measure(captured, true);
			return result;
		}

	public:
		static bool Install() { return s_detour.ReplaceCall(Address, (UInt32)Hook); }

		static void Remove() { WriteRelCall(Address, s_detour.GetOverwrittenAddr()); }
	};

	static bool Install()
	{
		//main world-render callers, three stack arguments and retn 0xc
		using Normal = RenderCall<0x870244>;
		using Menu = RenderCall<0x8702A9>;
		if (!Normal::Install()) return false;
		if (Menu::Install()) return true;
		Normal::Remove();
		return false;
	}

	void Capture(const WheelClearance::Scene& scene, const SuspensionWheelVisualFrame& wheels,
		const float*, const Fit& fit, bool sample)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		static bool attempted = false, installed = false;
		if (!attempted) {
			attempted = true;
			s_thread = GetCurrentThreadId();
			installed = Install();
			Log("bicycle render trace: %s v2 sampled pose before/after world draw, no clearance probes, report=0.1s",
				installed ? "ready" : "hook installation failed");
		}
		if (!installed || GetCurrentThreadId() != s_thread) return;
		if (s_frame.ref != scene.refID || DrivablesFrame() - s_frame.frame > 1) {
			s_count = s_changed = 0;
			s_maxMove = s_maxSkinMove = 0;
		}
		s_frame = {};
		s_frame.ref = scene.refID;
		s_frame.frame = DrivablesFrame();
		s_frame.serial = ++s_serial;
		s_frame.root = (uintptr_t)scene.root;
		s_frame.applied = fit.applied;
		s_frame.fit = fit;
		s_frame.sample = sample;
		//every frame arms the rider measure, the wheel skins are only captured on a sample
		for (int i = 0; sample && i < 2; ++i) {
			auto* node = i * 2 < wheels.count ? (NiAVObject*)wheels.node[i * 2] : nullptr;
			if (!node) continue;
			auto& wheel = s_frame.wheels[i];
			wheel.node = (uintptr_t)node;
			wheel.world = node->m_transformWorld;
			auto* skin = Skin(scene.root, i);
			wheel.skin = (uintptr_t)skin;
			wheel.boneCount = BoneCount(skin);
			for (uint32_t b = 0; b < wheel.boneCount; ++b) {
				auto* bone = skin->pBones[b];
				wheel.bones[b] = (uintptr_t)bone;
				if (bone) wheel.bonePositions[b] = bone->m_transformWorld.translate;
			}
		}
	}
}
