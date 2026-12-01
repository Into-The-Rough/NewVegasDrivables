#include "drivables/SeatAim.h"
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/netimmerse.h"
#include "drivables/Log.h"
#include "drivables/SceneApi.h"
#include "drivables/SeatOccupancy.h"
#include <cmath>
#include <cstring>

namespace Drivables::SeatAim {
	using namespace SeatAimPolicy;

	static CallDetour s_publish;

	static NiAVObject* FindObject(NiAVObject* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*)) kAddr_GetObjectByName)((UInt8*)root, name) : nullptr;
	}

	struct Nodes {
		NiAVObject* nonAccum = nullptr;
		NiAVObject* bones[kBones] = {};
		NiAVObject* clavicles[kArms] = {};
		float* rotations[kBones] = {};
		float* armRotations[kArms] = {};
		float* armOffsets[kArms] = {};
		bool arms = false;
	};

	//a node found inside actor 3d is trusted for one engine callback, so the trunk is found afresh every time
	static bool Find(Nodes& nodes, NiNode* pivot)
	{
		nodes.nonAccum = FindObject(pivot, "Bip01 NonAccum");
		bool found = nodes.nonAccum != nullptr;
		for (uint32_t i = 0; i < kBones; i++) {
			found = (nodes.bones[i] = FindObject(pivot, kChain[i].name)) && found;
			if (nodes.bones[i]) nodes.rotations[i] = &nodes.bones[i]->m_transformLocal.rotate.cr[0][0];
		}
		//the swing turns the arms about the trunk's last bone, so clavicles hung elsewhere are never swung
		nodes.arms = found;
		for (uint32_t i = 0; i < kArms; i++) {
			NiAVObject* clavicle = FindObject(pivot, kClavicles[i]);
			nodes.arms = clavicle && clavicle->m_parent == nodes.bones[kBones - 1] && nodes.arms;
			nodes.clavicles[i] = clavicle;
			if (!clavicle) continue;
			nodes.armRotations[i] = &clavicle->m_transformLocal.rotate.cr[0][0];
			nodes.armOffsets[i] = &clavicle->m_transformLocal.translate.x;
		}
		return found;
	}

	static bool Restore(Trunk& trunk, Nodes& nodes)
	{
		bool arms = nodes.arms && Unswing(trunk.arms, nodes.armRotations, nodes.armOffsets);
		return SeatAimPolicy::Restore(trunk.written, nodes.rotations) || arms;
	}

	void Line(State& state, const Angles* line)
	{
		state.lined = line != nullptr;
		state.lineAge = 0;
		if (line) state.line = *line;
	}

	void Step(State& state, bool gunUp, int view, uint32_t stance, float dt)
	{
		//the barrel's offset belongs to one stance of one gun, a new one is measured afresh
		if (!gunUp || stance != state.stanceKey) state.correction = {};
		state.stanceKey = gunUp ? stance : 0;
		if (state.lined) {
			state.lineAge += std::isfinite(dt) && dt > 0 ? dt : 0;
			if (state.lineAge > kLineHold) state.lined = false;
		}
		state.wanted = Wanted(gunUp, state.lined ? &state.line : nullptr, view);
		state.held = Slew(state.held, state.wanted, dt);
		bool read = gunUp && state.stance && state.source != Barrel::None;
		state.correction = Correct(state.correction, state.applied, read ? &state.barrel : nullptr, dt);
		Angles laid{state.held.yaw + state.correction.yaw, ArmPitch(state.held.pitch + state.correction.pitch)};
		state.applied = Slew(state.applied, laid, dt);
	}

	Reading Read(const State& state)
	{
		Reading out;
		out.wanted = state.wanted;
		out.held = state.held;
		out.correction = state.correction;
		out.barrel = state.barrel;
		out.source = state.source;
		out.trunkYaw = state.applied.yaw;
		out.armPitch = state.applied.pitch;
		return out;
	}

	//the barrel's line in the seat pivot's frame, read once the trunk's turn is in the world transforms
	static Barrel ReadBarrel(NiNode* pivot, NiAVObject* muzzle, int view, Angles& out)
	{
		NiAVObject* gun = muzzle ? muzzle->m_parent : nullptr;
		if (!gun) return Barrel::None;
		const NiMatrix33& m = muzzle->m_transformWorld.rotate;
		float axis[3] = {m.cr[0][1], m.cr[1][1], m.cr[2][1]}, line[3];
		const NiVector3 &at = muzzle->m_transformWorld.translate, &root = gun->m_transformWorld.translate;
		float tip[3] = {at.x, at.y, at.z}, base[3] = {root.x, root.y, root.z};
		Barrel source = BarrelLine(axis, tip, base, line);
		if (source == Barrel::None) return source;
		const NiMatrix33& p = pivot->m_transformWorld.rotate;
		float local[3];
		for (int c = 0; c < 3; c++) local[c] = p.cr[0][c] * line[0] + p.cr[1][c] * line[1] + p.cr[2][c] * line[2];
		out = AnglesOf(view, local[0], local[1], local[2]);
		return std::isfinite(out.yaw) && std::isfinite(out.pitch) ? source : Barrel::None;
	}

	void Apply(State& state, NiNode* pivot, int view, NiAVObject* muzzle, bool stance, bool armed)
	{
		Trunk& trunk = state.trunk;
		Nodes nodes;
		state.source = Barrel::None;
		state.stance = stance;
		if (!pivot || !Find(nodes, pivot)) return;
		if (trunk.skeleton != pivot) trunk = Trunk();
		trunk.skeleton = pivot;
		float left = LeftTurn(view, state.applied.yaw), pitch = armed ? state.applied.pitch : 0.0f;
		bool moved = false;
		if (std::fabs(left) >= 0.01f) {
			Compose(trunk.written, nodes.rotations, &nodes.nonAccum->m_transformLocal.rotate.cr[0][0], left);
			moved = true;
		} else
			moved = SeatAimPolicy::Restore(trunk.written, nodes.rotations);
		if (std::fabs(pitch) >= 0.01f && nodes.arms) {
			Swing(trunk.arms, nodes.armRotations, nodes.armOffsets,
				NeckWorld(&nodes.nonAccum->m_transformLocal.rotate.cr[0][0], nodes.rotations), left, pitch);
			moved = true;
		} else if (nodes.arms)
			moved = Unswing(trunk.arms, nodes.armRotations, nodes.armOffsets) || moved;
		if (moved) UpdateSceneObject((UInt8*)nodes.bones[0]);
		state.source = ReadBarrel(pivot, muzzle, view, state.barrel);
	}

	void Clear(State& state, NiNode* pivot)
	{
		Nodes nodes;
		if (pivot && pivot == state.trunk.skeleton && Find(nodes, pivot) && Restore(state.trunk, nodes))
			UpdateSceneObject((UInt8*)nodes.bones[0]);
		state = State();
	}

	//the actors' animation and the scene's world pass both run inside 0x86FC60, the trunk is turned once they are done
	static int __fastcall AfterPublication(void* main, void*)
	{
		int result = reinterpret_cast<int(__thiscall*)(void*)>(s_publish.GetOverwrittenAddr())(main);
		SeatOccupancy::AfterAnimation();
		return result;
	}

	void InitHooks()
	{
		bool installed = s_publish.ReplaceCall(0x86EC9B, reinterpret_cast<UInt32>(AfterPublication));
		Log("seat aim: scene publication site 0086EC9B %s", installed ? "chained" : "unavailable, seated bodies hold no aim");
	}
}
