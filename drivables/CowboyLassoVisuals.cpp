#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/GameTiles.h"
#include "internal/netimmerse.h"
#include "CowboyLassoVisuals.h"
#include "RiderArmIK.h"
#include "SceneApi.h"
#include "audio/SoundPlayback.h"
#include "Log.h"
#include <cmath>
#include <cstdio>

namespace Drivables::CowboyLassoVisuals {
	constexpr UInt32 kAddr_ModelLoaderPtr = 0x11C3B3C;
	constexpr UInt32 kAddr_ModelLoad = 0x447080;
	constexpr UInt32 kAddr_ModelRelease = 0x445300;
	constexpr UInt32 kAddr_NiObjectClone = 0xA5D680;
	constexpr UInt32 kAddr_GetDynamicNode = 0x5497A0;
	constexpr UInt32 kMaxHogtieVisuals = 32;
	constexpr UInt32 kMaxHogtieTrusses = 16;
	constexpr UInt32 kMaxRopeTiles = 80;
	constexpr float kRopeTileLen = 15.0f;
	constexpr float kRopeTileSpacing = 13.0f;

	constexpr const char* kRopeModel = "meshes\\drivables\\clutter\\cowboy_lasso_rope.nif";
	constexpr const char* kLoopModel = "meshes\\drivables\\clutter\\cowboy_lasso_loop.nif";
	constexpr const char* kCuffModel = "meshes\\drivables\\clutter\\cowboy_lasso_cuff.nif";
	constexpr const char* kCoilModel = "meshes\\drivables\\clutter\\cowboy_lasso.nif";

	static NiAVObject* s_ropeTiles[kMaxRopeTiles] = {};
	static NiAVObject* s_loop = nullptr;
	static NiAVObject* s_hogties[kMaxHogtieVisuals] = {};
	static NiAVObject* s_hogtieTrusses[kMaxHogtieTrusses] = {};
	static NiAVObject* s_saddleCoil = nullptr;
	static bool s_ropeMissing = false;
	static bool s_loopMissing = false;
	static bool s_cuffMissing = false;
	static bool s_coilMissing = false;
	static bool s_heldWeaponHidden = false;
	static UInt32 s_tiles, s_cuffs, s_trusses, s_prepared;

	static float s_armBlend = 0.0f;
	static float s_carryBlend = 0.0f;
	static float s_throwTimer = 0.0f;
	static float s_reelCycle = 0.0f;
	static float s_reelWeight = 0.0f;
	static CowboyLassoPolicy::Phase s_prevPhase = CowboyLassoPolicy::Phase::Idle;
	static CowboyLassoPolicy::Phase s_lastActivePhase = CowboyLassoPolicy::Phase::Idle;
	static NiVector3 s_lastPullTarget = {};
	static float s_leftWeight = 0.0f;
	static float s_reelKick = 0.0f;
	static float s_lastWind = -1.0f;
	static CowboyLassoPolicy::Vec3 s_throwFrom = {};
	static CowboyLassoPolicy::Vec3 s_leftGoal = {};
	static CowboyLassoPolicy::FollowVec s_rightHand, s_leftHand;
	static CowboyLassoPolicy::Follow s_twist, s_lean, s_elbow;
	static bool s_handsFirstPerson = false;
	constexpr float kHandFollowRate = 48.0f;
	constexpr float kSpineFollowRate = 30.0f;

	bool Blending() { return s_armBlend > 0 || s_carryBlend > 0; }

	static NiAVObject* LookupChild(NiAVObject* root, const char* name)
	{
		return root ? (NiAVObject*)((UInt8 * (__cdecl*)(UInt8*, const char*))
							  kAddr_GetObjectByName)((UInt8*)root, name)
					: nullptr;
	}

	static NiAVObject* CloneAsset(const char* path, bool& missingFlag)
	{
		if (missingFlag || !path) return nullptr;
		void* loader = *(void**)kAddr_ModelLoaderPtr;
		NiAVObject* source = loader
			? ThisCall<NiAVObject*>(kAddr_ModelLoad, loader, path, 0, 1, 0, 0, 0)
			: nullptr;
		NiAVObject* copy = nullptr;
		if (source) {
			copy = ThisCall<NiAVObject*>(kAddr_NiObjectClone, source);
			if (copy) InterlockedIncrement((volatile LONG*)&copy->m_uiRefCount);
			ThisCall<void>(kAddr_ModelRelease, loader, path, (UInt8)1, 1);
		}
		if (!copy) {
			missingFlag = true;
			Log("cowboy lasso: model %s unavailable", path);
			return nullptr;
		}
		copy->m_flags |= NiAVObject::kNiFlag_IgnoreFade | NiAVObject::kNiFlag_AlwaysDraw;
		copy->SetHidden(true);
		return copy;
	}

	void PrepareRope()
	{
		constexpr UInt32 kBatch = 6;
		if (!s_loop && !s_loopMissing) s_loop = CloneAsset(kLoopModel, s_loopMissing);
		for (UInt32 n = 0; n < kBatch && s_prepared < kMaxRopeTiles && !s_ropeMissing; ++n) {
			auto* tile = CloneAsset(kRopeModel, s_ropeMissing);
			if (!tile) break;
			s_ropeTiles[s_prepared++] = tile;
		}
	}

	static void HideAndDetach(NiAVObject* model)
	{
		if (!model) return;
		model->SetHidden(true);
		if (auto* parent = model->m_parent) parent->RemoveObject(model);
	}

	static void DetachAndRelease(NiAVObject*& model)
	{
		if (!model) return;
		HideAndDetach(model);
		NiReleaseObject(model);
		model = nullptr;
	}

	static void AttachToParent(NiAVObject* model, NiNode* target)
	{
		if (!model || !target || model->m_parent == target) return;
		HideAndDetach(model);
		target->AddObject(model, true);
	}

	static NiNode* CellDynamicNode(TESObjectCELL* cell)
	{
		return cell ? ThisCall<NiNode*>(kAddr_GetDynamicNode, cell) : nullptr;
	}

	static void FillEulerMatrix(NiMatrix33& m, float pitch, float roll, float yaw)
	{
		float cp = std::cos(pitch), sp = std::sin(pitch);
		float cr = std::cos(roll), sr = std::sin(roll);
		float cy = std::cos(yaw), sy = std::sin(yaw);
		//Rz(yaw) * Rx(pitch) * Ry(roll)
		m.cr[0][0] = cy * cr - sy * sp * sr;
		m.cr[0][1] = -sy * cp;
		m.cr[0][2] = cy * sr + sy * sp * cr;
		m.cr[1][0] = sy * cr + cy * sp * sr;
		m.cr[1][1] = cy * cp;
		m.cr[1][2] = sy * sr - cy * sp * cr;
		m.cr[2][0] = -cp * sr;
		m.cr[2][1] = sp;
		m.cr[2][2] = cp * cr;
	}

	static void SetWorldTransform(NiAVObject* node, const NiVector3& worldPos,
		const NiMatrix33& worldRot, float scale)
	{
		if (!node || !node->m_parent) return;
		NiNode* parent = node->m_parent;
		NiVector3 delta = {
			worldPos.x - parent->m_transformWorld.translate.x,
			worldPos.y - parent->m_transformWorld.translate.y,
			worldPos.z - parent->m_transformWorld.translate.z};
		node->m_transformLocal.translate = WorldDeltaToLocal(parent, delta);
		//parent dynamic node is usually identity; transpose multiply converts worldRot to local
		const NiMatrix33& pr = parent->m_transformWorld.rotate;
		NiMatrix33 lr = {};
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				lr.cr[r][c] = pr.cr[0][r] * worldRot.cr[0][c]
					+ pr.cr[1][r] * worldRot.cr[1][c]
					+ pr.cr[2][r] * worldRot.cr[2][c];
		node->m_transformLocal.rotate = lr;
		node->m_transformLocal.scale = scale;
	}

	static void FillAxisMatrix(NiMatrix33& m, const NiVector3& axis)
	{
		float len = std::sqrt(axis.x * axis.x + axis.y * axis.y + axis.z * axis.z);
		float zx = 0, zy = 0, zz = 1.0f;
		if (std::isfinite(len) && len > 0.001f) {
			zx = axis.x / len;
			zy = axis.y / len;
			zz = axis.z / len;
		}
		float rx = 0, ry = 0, rz = 1.0f;
		if (std::fabs(zz) > 0.90f) {
			rx = 1.0f;
			rz = 0;
		}
		//x = normalize(ref x z), y = z x x so local XY ring wraps perpendicular to axis
		float xx = ry * zz - rz * zy;
		float xy = rz * zx - rx * zz;
		float xz = rx * zy - ry * zx;
		float xl = std::sqrt(xx * xx + xy * xy + xz * xz);
		if (xl < 0.001f) {
			xx = 1.0f;
			xy = xz = 0;
		} else {
			xx /= xl;
			xy /= xl;
			xz /= xl;
		}
		float yx = zy * xz - zz * xy;
		float yy = zz * xx - zx * xz;
		float yz = zx * xy - zy * xx;
		m.cr[0][0] = xx;
		m.cr[0][1] = yx;
		m.cr[0][2] = zx;
		m.cr[1][0] = xy;
		m.cr[1][1] = yy;
		m.cr[1][2] = zy;
		m.cr[2][0] = xz;
		m.cr[2][1] = yz;
		m.cr[2][2] = zz;
	}

	static void EvalCatmullRom(const CowboyLassoPolicy::Vec3& p0, const CowboyLassoPolicy::Vec3& p1,
		const CowboyLassoPolicy::Vec3& p2, const CowboyLassoPolicy::Vec3& p3, float t,
		NiVector3& posOut, NiVector3& tanOut)
	{
		float t2 = t * t;
		float t3 = t2 * t;
		auto eval = [&](float a, float b, float c, float d, float& pv, float& tv) {
			float c0 = 2.0f * b;
			float c1 = -a + c;
			float c2 = 2.0f * a - 5.0f * b + 4.0f * c - d;
			float c3 = -a + 3.0f * b - 3.0f * c + d;
			pv = 0.5f * (c0 + c1 * t + c2 * t2 + c3 * t3);
			tv = 0.5f * (c1 + 2.0f * c2 * t + 3.0f * c3 * t2);
		};
		eval(p0.x, p1.x, p2.x, p3.x, posOut.x, tanOut.x);
		eval(p0.y, p1.y, p2.y, p3.y, posOut.y, tanOut.y);
		eval(p0.z, p1.z, p2.z, p3.z, posOut.z, tanOut.z);
	}

	static void SampleCurveTable(const NiVector3* pts, const NiVector3* tans, const float* cum,
		unsigned count, float s, NiVector3& posOut, NiVector3& dirOut)
	{
		unsigned seg = 0;
		while (seg + 2 < count && cum[seg + 1] < s) ++seg;
		float segLen = cum[seg + 1] - cum[seg];
		float t = segLen > 0.001f ? CowboyLassoPolicy::Clamp((s - cum[seg]) / segLen, 0.0f, 1.0f) : 0.0f;
		const auto& a = pts[seg];
		const auto& b = pts[seg + 1];
		posOut = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
		const auto& ta = tans[seg];
		const auto& tb = tans[seg + 1];
		dirOut = {ta.x + (tb.x - ta.x) * t, ta.y + (tb.y - ta.y) * t, ta.z + (tb.z - ta.z) * t};
		float len = std::sqrt(dirOut.x * dirOut.x + dirOut.y * dirOut.y + dirOut.z * dirOut.z);
		if (len < 0.001f) dirOut = {b.x - a.x, b.y - a.y, b.z - a.z};
	}

	void UpdateActive(TESObjectCELL* cell, bool showRope,
		const CowboyLassoPolicy::Vec3 ropeBones[CowboyLassoPolicy::kRopeBoneCount],
		bool showLoop, const NiVector3& loopCenter, float loopYaw, float loopPitch,
		float loopRoll, float loopScale, const NiVector3* loopAxis)
	{
		NiNode* dyn = CellDynamicNode(cell);
		if (!dyn) {
			HideActive();
			return;
		}

		UInt32 usedTiles = 0;
		if (showRope && ropeBones && !s_ropeMissing) {
			constexpr unsigned kSub = 4;
			constexpr unsigned kSegs = CowboyLassoPolicy::kRopeBoneCount - 1;
			constexpr unsigned kSamples = kSegs * kSub + 1;
			NiVector3 subPos[kSamples] = {};
			NiVector3 subTan[kSamples] = {};
			float subCum[kSamples] = {};
			auto boneAt = [&](int idx) -> const CowboyLassoPolicy::Vec3& {
				if (idx < 0) idx = 0;
				if (idx >= (int)CowboyLassoPolicy::kRopeBoneCount) idx = (int)CowboyLassoPolicy::kRopeBoneCount - 1;
				return ropeBones[idx];
			};
			unsigned outIdx = 0;
			for (unsigned seg = 0; seg < kSegs; ++seg) {
				unsigned steps = (seg + 1 == kSegs) ? (kSub + 1) : kSub;
				for (unsigned k = 0; k < steps; ++k) {
					float t = (float)k / (float)kSub;
					EvalCatmullRom(boneAt((int)seg - 1), boneAt((int)seg),
						boneAt((int)seg + 1), boneAt((int)seg + 2), t,
						subPos[outIdx], subTan[outIdx]);
					if (outIdx > 0) {
						float dx = subPos[outIdx].x - subPos[outIdx - 1].x;
						float dy = subPos[outIdx].y - subPos[outIdx - 1].y;
						float dz = subPos[outIdx].z - subPos[outIdx - 1].z;
						subCum[outIdx] = subCum[outIdx - 1] + std::sqrt(dx * dx + dy * dy + dz * dz);
					}
					++outIdx;
				}
			}
			float totalLen = subCum[kSamples - 1];
			if (std::isfinite(totalLen) && totalLen > 1.0f) {
				if (totalLen <= kRopeTileLen) {
					usedTiles = 1;
				} else {
					float usable = totalLen - kRopeTileLen;
					UInt32 want = (UInt32)std::ceil(usable / kRopeTileSpacing) + 1;
					usedTiles = want < 2 ? 2 : (want > kMaxRopeTiles ? kMaxRopeTiles : want);
				}
				if (usedTiles > s_prepared) usedTiles = s_prepared;
				float tileScale = totalLen <= kRopeTileLen
					? CowboyLassoPolicy::Clamp(totalLen / kRopeTileLen, 0.30f, 1.0f)
					: 1.0f;
				float usable = totalLen - kRopeTileLen;
				if (usedTiles > 1 && s_prepared < kMaxRopeTiles && usable > kRopeTileSpacing * (usedTiles - 1))
					tileScale = totalLen / (kRopeTileSpacing * (usedTiles - 1) + kRopeTileLen);
				//parallel-transport frame along the curve prevents sudden twist popping near vertical
				NiVector3 prevN = {};
				bool haveFrame = false;
				for (UInt32 i = 0; i < usedTiles; ++i) {
					if (!s_ropeTiles[i]) {
						usedTiles = i;
						break;
					}
					NiVector3 pos = {}, dir = {};
					if (usedTiles == 1) {
						const auto& a = ropeBones[0];
						const auto& b = ropeBones[CowboyLassoPolicy::kRopeBoneCount - 1];
						pos = {(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, (a.z + b.z) * 0.5f};
						dir = {b.x - a.x, b.y - a.y, b.z - a.z};
					} else {
						float s = (kRopeTileLen * 0.5f) + usable * ((float)i / (float)(usedTiles - 1));
						SampleCurveTable(subPos, subTan, subCum, kSamples, s, pos, dir);
					}
					AttachToParent(s_ropeTiles[i], dyn);
					NiMatrix33 rot = {};
					float dLen = std::sqrt(dir.x * dir.x + dir.y * dir.y + dir.z * dir.z);
					if (std::isfinite(dLen) && dLen > 0.001f) {
						NiVector3 T = {dir.x / dLen, dir.y / dLen, dir.z / dLen};
						NiVector3 N = {};
						if (haveFrame) {
							float dot = prevN.x * T.x + prevN.y * T.y + prevN.z * T.z;
							N = {prevN.x - T.x * dot, prevN.y - T.y * dot, prevN.z - T.z * dot};
							float nLen = std::sqrt(N.x * N.x + N.y * N.y + N.z * N.z);
							if (nLen > 0.001f) N = {N.x / nLen, N.y / nLen, N.z / nLen};
							else haveFrame = false;
						}
						if (!haveFrame) {
							NiVector3 ref = (std::fabs(T.z) < 0.90f) ? NiVector3{0, 0, 1.0f} : NiVector3{1.0f, 0, 0};
							N = {ref.y * T.z - ref.z * T.y, ref.z * T.x - ref.x * T.z, ref.x * T.y - ref.y * T.x};
							float nLen = std::sqrt(N.x * N.x + N.y * N.y + N.z * N.z);
							if (nLen > 0.001f) N = {N.x / nLen, N.y / nLen, N.z / nLen};
							else N = {1.0f, 0, 0};
							haveFrame = true;
						}
						NiVector3 B = {T.y * N.z - T.z * N.y, T.z * N.x - T.x * N.z, T.x * N.y - T.y * N.x};
						prevN = N;
						rot.cr[0][0] = N.x;
						rot.cr[0][1] = B.x;
						rot.cr[0][2] = T.x;
						rot.cr[1][0] = N.y;
						rot.cr[1][1] = B.y;
						rot.cr[1][2] = T.y;
						rot.cr[2][0] = N.z;
						rot.cr[2][1] = B.z;
						rot.cr[2][2] = T.z;
					} else {
						FillAxisMatrix(rot, dir);
					}
					SetWorldTransform(s_ropeTiles[i], pos, rot, tileScale);
					s_ropeTiles[i]->SetHidden(false);
					UpdateSceneObject((UInt8*)s_ropeTiles[i]);
				}
			}
		}
		for (UInt32 i = usedTiles; i < s_tiles; ++i) HideAndDetach(s_ropeTiles[i]);
		s_tiles = usedTiles;

		if (showLoop) {
			if (s_loop) {
				AttachToParent(s_loop, dyn);
				NiMatrix33 rot = {};
				if (loopAxis) FillAxisMatrix(rot, *loopAxis);
				else FillEulerMatrix(rot, loopPitch, loopRoll, loopYaw);
				SetWorldTransform(s_loop, loopCenter, rot, loopScale);
				s_loop->SetHidden(false);
				UpdateSceneObject((UInt8*)s_loop);
			}
		} else if (s_loop) {
			HideAndDetach(s_loop);
		}
	}

	void HideActive()
	{
		while (s_tiles) HideAndDetach(s_ropeTiles[--s_tiles]);
		if (s_loop && s_loop->m_parent) HideAndDetach(s_loop);
	}

	static bool FiniteVec(const NiVector3& v)
	{
		return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
	}

	static bool NormalizeVec(const NiVector3& in, NiVector3& out)
	{
		if (!FiniteVec(in)) return false;
		float len = std::sqrt(in.x * in.x + in.y * in.y + in.z * in.z);
		if (len < 0.001f) return false;
		out = {in.x / len, in.y / len, in.z / len};
		return true;
	}

	static NiVector3 CrossVec(const NiVector3& a, const NiVector3& b)
	{
		return {
			a.y * b.z - a.z * b.y,
			a.z * b.x - a.x * b.z,
			a.x * b.y - a.y * b.x};
	}

	static float DotVec(const NiVector3& a, const NiVector3& b)
	{
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	static void MulMat33(NiMatrix33& out, const NiMatrix33& a, const NiMatrix33& b)
	{
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				out.cr[r][c] = a.cr[r][0] * b.cr[0][c] + a.cr[r][1] * b.cr[1][c] + a.cr[r][2] * b.cr[2][c];
	}

	static void MulTransposeAMat33(NiMatrix33& out, const NiMatrix33& a, const NiMatrix33& b)
	{
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				out.cr[r][c] = a.cr[0][r] * b.cr[0][c] + a.cr[1][r] * b.cr[1][c] + a.cr[2][r] * b.cr[2][c];
	}

	static void MulTransposeBMat33(NiMatrix33& out, const NiMatrix33& a, const NiMatrix33& b)
	{
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				out.cr[r][c] = a.cr[r][0] * b.cr[c][0] + a.cr[r][1] * b.cr[c][1] + a.cr[r][2] * b.cr[c][2];
	}

	static void FillBasisColumns(NiMatrix33& m, const NiVector3& c0, const NiVector3& c1, const NiVector3& c2)
	{
		m.cr[0][0] = c0.x;
		m.cr[0][1] = c1.x;
		m.cr[0][2] = c2.x;
		m.cr[1][0] = c0.y;
		m.cr[1][1] = c1.y;
		m.cr[1][2] = c2.y;
		m.cr[2][0] = c0.z;
		m.cr[2][1] = c1.z;
		m.cr[2][2] = c2.z;
	}

	static void FillAxisAngle(NiMatrix33& m, const NiVector3& axis, float angle)
	{
		NiVector3 u = {};
		if (!NormalizeVec(axis, u) || !std::isfinite(angle) || std::fabs(angle) < 1e-5f) {
			FillBasisColumns(m, {1, 0, 0}, {0, 1, 0}, {0, 0, 1});
			return;
		}
		float c = std::cos(angle), s = std::sin(angle), t = 1.0f - c;
		m.cr[0][0] = t * u.x * u.x + c;
		m.cr[0][1] = t * u.x * u.y - s * u.z;
		m.cr[0][2] = t * u.x * u.z + s * u.y;
		m.cr[1][0] = t * u.x * u.y + s * u.z;
		m.cr[1][1] = t * u.y * u.y + c;
		m.cr[1][2] = t * u.y * u.z - s * u.x;
		m.cr[2][0] = t * u.x * u.z - s * u.y;
		m.cr[2][1] = t * u.y * u.z + s * u.x;
		m.cr[2][2] = t * u.z * u.z + c;
	}

	static void RotateBoneAroundWorldAxis(NiAVObject* bone, const NiVector3& worldAxis, float angle)
	{
		if (!bone || !bone->m_parent || !std::isfinite(angle) || std::fabs(angle) < 1e-4f) return;
		NiMatrix33 delta = {}, newWorld = {}, newLocal = {};
		FillAxisAngle(delta, worldAxis, angle);
		MulMat33(newWorld, delta, bone->m_transformWorld.rotate);
		MulTransposeAMat33(newLocal, bone->m_parent->m_transformWorld.rotate, newWorld);
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				if (!std::isfinite(newLocal.cr[r][c])) return;
		bone->m_transformLocal.rotate = newLocal;
		UpdateSceneObject((UInt8*)bone);
	}

	static void BlendMatrix33(NiMatrix33& out, const NiMatrix33& a, const NiMatrix33& b, float t)
	{
		NiVector3 c0 = {
			a.cr[0][0] + (b.cr[0][0] - a.cr[0][0]) * t,
			a.cr[1][0] + (b.cr[1][0] - a.cr[1][0]) * t,
			a.cr[2][0] + (b.cr[2][0] - a.cr[2][0]) * t};
		NiVector3 c1 = {
			a.cr[0][1] + (b.cr[0][1] - a.cr[0][1]) * t,
			a.cr[1][1] + (b.cr[1][1] - a.cr[1][1]) * t,
			a.cr[2][1] + (b.cr[2][1] - a.cr[2][1]) * t};
		if (!NormalizeVec(c0, c0)) {
			out = b;
			return;
		}
		float d = DotVec(c1, c0);
		c1 = {c1.x - c0.x * d, c1.y - c0.y * d, c1.z - c0.z * d};
		if (!NormalizeVec(c1, c1)) {
			out = b;
			return;
		}
		NiVector3 c2 = CrossVec(c0, c1);
		if (!NormalizeVec(c2, c2)) {
			out = b;
			return;
		}
		FillBasisColumns(out, c0, c1, c2);
	}

	static void SolveBlendedArm(NiAVObject* upper, NiAVObject* fore, NiAVObject* hand,
		const NiVector3& target, const NiVector3& pole, const NiVector3& fallback, float blend)
	{
		if (!upper || !fore || !hand || blend <= 0.001f) return;
		NiMatrix33 origUpper = {};
		origUpper = upper->m_transformLocal.rotate;
		NiMatrix33 origFore = {};
		origFore = fore->m_transformLocal.rotate;
		float miss = 0;
		SolveRiderArm(upper, fore, hand, target, pole, fallback, nullptr, miss, nullptr);
		if (blend < 0.999f) {
			NiMatrix33 blendedUpper = {}, blendedFore = {};
			BlendMatrix33(blendedUpper, origUpper, upper->m_transformLocal.rotate, blend);
			BlendMatrix33(blendedFore, origFore, fore->m_transformLocal.rotate, blend);
			upper->m_transformLocal.rotate = blendedUpper;
			fore->m_transformLocal.rotate = blendedFore;
			UpdateSceneObject((UInt8*)upper);
		}
	}

	static void RefreshSubtreeBounds(NiAVObject* obj, int depth)
	{
		if (!obj || depth > 12) return;
		if (NiNode* node = obj->GetNiNode()) {
			UInt16 count = node->m_children.Size();
			for (UInt16 i = 0; i < count; ++i)
				RefreshSubtreeBounds(node->m_children[i], depth + 1);
		}
		if (!(obj->m_flags & NiAVObject::kNiFlag_FixedBound)) {
			//0xA80710 / 0xA5E2D0 gate UpdateWorldBound on m_flags & 0x80000
			constexpr UInt32 kDynamicBoundFlag = 0x00080000;
			UInt32 hadFlag = obj->m_flags & kDynamicBoundFlag;
			obj->m_flags |= kDynamicBoundFlag;
			obj->UpdateWorldBound();
			if (!hadFlag) obj->m_flags &= ~kDynamicBoundFlag;
		}
	}

	static void RefreshActorBounds(NiNode* root)
	{
		if (!root) return;
		RefreshSubtreeBounds(root, 0);
		root->UpdateUpwardPass();
	}

	//cache child indices, never borrow scene objects across a skeleton rebuild
	static NiAVObject* BoundBone(NiNode* root, NiFixedString& key, BonePath& path)
	{
		NiAVObject* current = root;
		for (UInt8 i = path.depth; i && current; --i) {
			auto* node = current->GetNiNode();
			UInt8 slot = path.slots[i - 1];
			current = node && slot < node->m_children.Size() ? node->m_children[slot] : nullptr;
		}
		if (path.depth && current && current->m_blockName == key) return current;
		auto* found = root->GetObjectByName(&key);
		UInt8 depth = 0;
		current = found;
		while (current && current != root && depth < sizeof(path.slots)) {
			auto* parent = current->m_parent;
			if (!parent) break;
			UInt16 slot = 0;
			while (slot < parent->m_children.Size() && parent->m_children[slot] != current) ++slot;
			if (slot >= parent->m_children.Size() || slot > 255) break;
			path.slots[depth++] = (UInt8)slot;
			current = parent;
		}
		path.depth = current == root ? depth : 0;
		return found;
	}

	bool BindHogtieBones(Actor* npc, HogtieBones& bones)
	{
		NiNode* root = (npc && !npc->IsDeleted()) ? npc->GetRefNiNode() : nullptr;
		if (!root) {
			bones = HogtieBones();
			return false;
		}
		bones.root = (std::uintptr_t)root;
		static struct Names {
			NiFixedString Bip01NonAccum = NiFixedString::Intern("Bip01 NonAccum");
			NiFixedString NonAccum = NiFixedString::Intern("NonAccum");
			NiFixedString Bip01Pelvis = NiFixedString::Intern("Bip01 Pelvis");
			NiFixedString Pelvis = NiFixedString::Intern("Pelvis");
			NiFixedString Bip01Spine = NiFixedString::Intern("Bip01 Spine");
			NiFixedString Bip01Spine1 = NiFixedString::Intern("Bip01 Spine1");
			NiFixedString Bip01Spine2 = NiFixedString::Intern("Bip01 Spine2");
			NiFixedString Spine2 = NiFixedString::Intern("Spine2");
			NiFixedString Spine1 = NiFixedString::Intern("Spine1");
			NiFixedString Bip01Neck = NiFixedString::Intern("Bip01 Neck");
			NiFixedString Bip01Head = NiFixedString::Intern("Bip01 Head");
			NiFixedString Bip01LUpperArm = NiFixedString::Intern("Bip01 L UpperArm");
			NiFixedString Bip01LForearm = NiFixedString::Intern("Bip01 L Forearm");
			NiFixedString Bip01LHand = NiFixedString::Intern("Bip01 L Hand");
			NiFixedString Bip01RUpperArm = NiFixedString::Intern("Bip01 R UpperArm");
			NiFixedString Bip01RForearm = NiFixedString::Intern("Bip01 R Forearm");
			NiFixedString Bip01RHand = NiFixedString::Intern("Bip01 R Hand");
			NiFixedString Bip01LThigh = NiFixedString::Intern("Bip01 L Thigh");
			NiFixedString Bip01LCalf = NiFixedString::Intern("Bip01 L Calf");
			NiFixedString Bip01LFoot = NiFixedString::Intern("Bip01 L Foot");
			NiFixedString Bip01RThigh = NiFixedString::Intern("Bip01 R Thigh");
			NiFixedString Bip01RCalf = NiFixedString::Intern("Bip01 R Calf");
			NiFixedString Bip01RFoot = NiFixedString::Intern("Bip01 R Foot");
		} keys;
		bones.nonAccum = BoundBone(root, keys.Bip01NonAccum, bones.paths[0]);
		if (!bones.nonAccum) bones.nonAccum = BoundBone(root, keys.NonAccum, bones.paths[1]);
		bones.bipPelvis = BoundBone(root, keys.Bip01Pelvis, bones.paths[2]);
		bones.pelvis = bones.bipPelvis ? bones.bipPelvis : BoundBone(root, keys.Pelvis, bones.paths[3]);
		bones.spine = BoundBone(root, keys.Bip01Spine, bones.paths[4]);
		bones.spine1 = BoundBone(root, keys.Bip01Spine1, bones.paths[5]);
		bones.spine2 = BoundBone(root, keys.Bip01Spine2, bones.paths[6]);
		if (!bones.spine2) bones.spine2 = bones.spine1;
		if (!bones.spine2) bones.spine2 = BoundBone(root, keys.Spine2, bones.paths[7]);
		if (!bones.spine2) bones.spine2 = BoundBone(root, keys.Spine1, bones.paths[8]);
		bones.neck = BoundBone(root, keys.Bip01Neck, bones.paths[9]);
		bones.head = BoundBone(root, keys.Bip01Head, bones.paths[10]);
		bones.lUpper = BoundBone(root, keys.Bip01LUpperArm, bones.paths[11]);
		bones.lFore = BoundBone(root, keys.Bip01LForearm, bones.paths[12]);
		bones.lHand = BoundBone(root, keys.Bip01LHand, bones.paths[13]);
		bones.rUpper = BoundBone(root, keys.Bip01RUpperArm, bones.paths[14]);
		bones.rFore = BoundBone(root, keys.Bip01RForearm, bones.paths[15]);
		bones.rHand = BoundBone(root, keys.Bip01RHand, bones.paths[16]);
		bones.lThigh = BoundBone(root, keys.Bip01LThigh, bones.paths[17]);
		bones.lCalf = BoundBone(root, keys.Bip01LCalf, bones.paths[18]);
		bones.lFoot = BoundBone(root, keys.Bip01LFoot, bones.paths[19]);
		bones.rThigh = BoundBone(root, keys.Bip01RThigh, bones.paths[20]);
		bones.rCalf = BoundBone(root, keys.Bip01RCalf, bones.paths[21]);
		bones.rFoot = BoundBone(root, keys.Bip01RFoot, bones.paths[22]);
		return true;
	}

	//how a bound body lies in each place it can be: torso attitude, how far it drapes, how the head and legs sit
	struct HogtieAttitude {
		float spineZ, backRoll, backUp;
		float spine, spine1, spine2, neck, head;
		float swayRate, sway;
		float headLive;
		float legBack, legDown;
		float creatureSpineZ;
	};

	static HogtieAttitude AttitudeOf(HogtiePosture posture)
	{
		switch (posture) {
			case HogtiePosture::OnShoulder:
				return {-0.18f, -0.22f, 0.97f, -0.22f, -0.26f, -0.22f, -0.20f, -0.16f, 0.65f, 0.05f, 0.0f, 14.0f, 20.0f, -0.25f};
			case HogtiePosture::OnHorse:
				return {-0.06f, 0.08f, 0.99f, -0.16f, -0.20f, -0.16f, -0.18f, -0.14f, 0.75f, 0.04f, 0.0f, 14.0f, 20.0f, 0.04f};
			case HogtiePosture::InBoot:
				return {0.06f, 0.34f, 0.94f, -0.18f, -0.20f, 0.0f, -0.18f, 0.0f, 0.0f, 0.0f, 0.0f, 20.0f, 15.0f, 0.04f};
			default:
				return {0.06f, 0.34f, 0.94f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 20.0f, 15.0f, 0.04f};
		}
	}

	//a body part way between two places, the sway of each place keeps its own beat
	static HogtieAttitude BlendAttitude(HogtiePosture from, HogtiePosture to, float mix, float animPhase)
	{
		HogtieAttitude a = AttitudeOf(from), b = AttitudeOf(to), out = {};
		float t = CowboyLassoPolicy::Clamp(mix, 0.0f, 1.0f);
		auto lerp = [t](float x, float y) {
			return x + (y - x) * t;
		};
		out.spineZ = lerp(a.spineZ, b.spineZ);
		out.backRoll = lerp(a.backRoll, b.backRoll);
		out.backUp = lerp(a.backUp, b.backUp);
		out.spine = lerp(a.spine, b.spine);
		out.spine1 = lerp(a.spine1, b.spine1);
		out.spine2 = lerp(a.spine2, b.spine2);
		out.neck = lerp(a.neck, b.neck);
		out.head = lerp(a.head, b.head);
		out.sway = lerp(std::sin(animPhase * a.swayRate) * a.sway, std::sin(animPhase * b.swayRate) * b.sway);
		out.headLive = lerp(a.headLive, b.headLive);
		out.legBack = lerp(a.legBack, b.legBack);
		out.legDown = lerp(a.legDown, b.legDown);
		out.creatureSpineZ = lerp(a.creatureSpineZ, b.creatureSpineZ);
		return out;
	}

	void ApplyHogtiePose(Actor* npc, const HogtieBones& bones, bool isRagdoll, const NiVector3& anchorPos,
		float bodyYaw, float animPhase, HogtiePosture posture, HogtiePoseResult& out,
		float bindFrac, HogtiePosture fromPosture, float postureMix)
	{
		out = HogtiePoseResult();
		if (!npc || npc->IsDeleted() || npc->GetDead()) return;
		bindFrac = CowboyLassoPolicy::Clamp(bindFrac, 0.0f, 1.0f);
		NiNode* root = npc->GetRefNiNode();
		if (!root || bones.root != (std::uintptr_t)root) return;

		NiAVObject* nonAccum = bones.nonAccum;
		NiAVObject* pelvis = bones.pelvis;
		NiAVObject* spine = bones.spine;
		NiAVObject* spine1 = bones.spine1;
		NiAVObject* spine2 = bones.spine2;
		NiAVObject* neck = bones.neck;
		NiAVObject* head = bones.head;
		NiAVObject* lUpper = bones.lUpper;
		NiAVObject* lFore = bones.lFore;
		NiAVObject* lHand = bones.lHand;
		NiAVObject* rUpper = bones.rUpper;
		NiAVObject* rFore = bones.rFore;
		NiAVObject* rHand = bones.rHand;
		NiAVObject* lThigh = bones.lThigh;
		NiAVObject* lCalf = bones.lCalf;
		NiAVObject* lFoot = bones.lFoot;
		NiAVObject* rThigh = bones.rThigh;
		NiAVObject* rCalf = bones.rCalf;
		NiAVObject* rFoot = bones.rFoot;

		bool isCreature = (npc->typeID != kFormType_Character);
		HogtieAttitude lie = BlendAttitude(fromPosture, posture, postureMix, animPhase);
		NiAVObject* sideL = lUpper ? lUpper : lThigh;
		NiAVObject* sideR = rUpper ? rUpper : rThigh;
		if (!pelvis || !spine2 || !sideL || !sideR) return;

		auto computeTorsoFrame = [&](NiVector3& spineUp, NiVector3& bodyRight, NiVector3& bodyBack) -> bool {
			const NiVector3& p = pelvis->m_transformWorld.translate;
			const NiVector3& s = spine2->m_transformWorld.translate;
			const NiVector3& ls = sideL->m_transformWorld.translate;
			const NiVector3& rs = sideR->m_transformWorld.translate;
			if (!NormalizeVec({s.x - p.x, s.y - p.y, s.z - p.z}, spineUp)) return false;
			NiVector3 rawR = {rs.x - ls.x, rs.y - ls.y, rs.z - ls.z};
			float proj = DotVec(rawR, spineUp);
			rawR = {rawR.x - spineUp.x * proj, rawR.y - spineUp.y * proj, rawR.z - spineUp.z * proj};
			if (!NormalizeVec(rawR, bodyRight)) return false;
			//right-handed FNV body frame: bodyRight x spineUp points out the back
			return NormalizeVec(CrossVec(bodyRight, spineUp), bodyBack);
		};

		NiVector3 spineUp = {}, bodyRight = {}, bodyBack = {};
		if (!computeTorsoFrame(spineUp, bodyRight, bodyBack)) return;

		//creatures (dogs, coyotes, geckos, etc.): roll cleanly onto their side at anchorPos with torso & hind wraps
		if (isCreature) {
			if (!isRagdoll && nonAccum && nonAccum->m_parent && FiniteVec(anchorPos)) {
				float yaw = std::isfinite(bodyYaw) ? bodyYaw : 0;
				float sy = std::sin(yaw), cy = std::cos(yaw);
				NiVector3 targetSpine = {}, targetRight = {}, targetBack = {};
				if (NormalizeVec({sy, cy, lie.creatureSpineZ}, targetSpine)
					&& NormalizeVec({cy * 0.14f, -sy * 0.14f, 0.99f}, targetRight)
					&& NormalizeVec(CrossVec(targetRight, targetSpine), targetBack)
					&& NormalizeVec(CrossVec(targetSpine, targetBack), targetRight)) {
					NiMatrix33 mCur = {}, mTgt = {}, delta = {}, newWorld = {}, newLocal = {};
					FillBasisColumns(mCur, bodyRight, spineUp, bodyBack);
					FillBasisColumns(mTgt, targetRight, targetSpine, targetBack);
					MulTransposeBMat33(delta, mTgt, mCur);
					MulMat33(newWorld, delta, nonAccum->m_transformWorld.rotate);
					MulTransposeAMat33(newLocal, nonAccum->m_parent->m_transformWorld.rotate, newWorld);
					bool ok = true;
					for (int r = 0; r < 3 && ok; ++r)
						for (int c = 0; c < 3 && ok; ++c)
							if (!std::isfinite(newLocal.cr[r][c])) ok = false;
					if (ok) {
						nonAccum->m_transformLocal.rotate = newLocal;
						UpdateSceneObject((UInt8*)nonAccum);
						const NiVector3& curPel = pelvis->m_transformWorld.translate;
						if (FiniteVec(curPel)) {
							NiVector3 shift = {
								anchorPos.x - curPel.x,
								anchorPos.y - curPel.y,
								anchorPos.z - curPel.z};
							NiVector3 localShift = WorldDeltaToLocal(nonAccum->m_parent, shift);
							if (FiniteVec(localShift)) {
								nonAccum->m_transformLocal.translate.x += localShift.x;
								nonAccum->m_transformLocal.translate.y += localShift.y;
								nonAccum->m_transformLocal.translate.z += localShift.z;
								UpdateSceneObject((UInt8*)nonAccum);
							}
						}
						computeTorsoFrame(spineUp, bodyRight, bodyBack);
					}
				}
			}
			RefreshActorBounds(root);
			out.posed = true;
			out.isCreature = true;
			out.chestPos = spine2->m_transformWorld.translate;
			out.spineAxis = spineUp;
			out.bodyRight = bodyRight;
			out.wristsPos = spine2->m_transformWorld.translate;
			out.wristsAxis = spineUp;
			out.anklesPos = pelvis->m_transformWorld.translate;
			out.anklesAxis = spineUp;
			return;
		}

		//while in live Havok ragdoll (being dragged or handing off), never fight bhkBlendCollisionObject
		if (isRagdoll) {
			out.posed = true;
			out.chestPos = spine2->m_transformWorld.translate;
			out.spineAxis = spineUp;
			out.bodyRight = bodyRight;
			if (lHand && rHand && FiniteVec(lHand->m_transformWorld.translate) && FiniteVec(rHand->m_transformWorld.translate)) {
				out.wristsPos = {
					(lHand->m_transformWorld.translate.x + rHand->m_transformWorld.translate.x) * 0.5f,
					(lHand->m_transformWorld.translate.y + rHand->m_transformWorld.translate.y) * 0.5f,
					(lHand->m_transformWorld.translate.z + rHand->m_transformWorld.translate.z) * 0.5f};
			} else {
				out.wristsPos = pelvis->m_transformWorld.translate;
			}
			out.wristsAxis = spineUp;
			if (lFoot && rFoot && FiniteVec(lFoot->m_transformWorld.translate) && FiniteVec(rFoot->m_transformWorld.translate)) {
				out.anklesPos = {
					(lFoot->m_transformWorld.translate.x + rFoot->m_transformWorld.translate.x) * 0.5f,
					(lFoot->m_transformWorld.translate.y + rFoot->m_transformWorld.translate.y) * 0.5f,
					(lFoot->m_transformWorld.translate.z + rFoot->m_transformWorld.translate.z) * 0.5f};
			} else {
				out.anklesPos = pelvis->m_transformWorld.translate;
			}
			out.anklesAxis = spineUp;
			return;
		}

		//keyframed restrained skeleton: lay the entire Bip01 NonAccum body cleanly prone/3/4-side at anchorPos
		if (nonAccum && nonAccum->m_parent && FiniteVec(anchorPos)) {
			float yaw = std::isfinite(bodyYaw) ? bodyYaw : 0;
			float sy = std::sin(yaw), cy = std::cos(yaw);
			NiVector3 targetSpine = {}, targetBack = {}, targetRight = {};
			if (NormalizeVec({sy, cy, lie.spineZ}, targetSpine)
				&& NormalizeVec({cy * lie.backRoll, -sy * lie.backRoll, lie.backUp}, targetBack)
				&& NormalizeVec(CrossVec(targetSpine, targetBack), targetRight)
				&& NormalizeVec(CrossVec(targetRight, targetSpine), targetBack)) {
				NiMatrix33 mCur = {}, mTgt = {}, delta = {}, newWorld = {}, newLocal = {};
				FillBasisColumns(mCur, bodyRight, spineUp, bodyBack);
				FillBasisColumns(mTgt, targetRight, targetSpine, targetBack);
				//exact world rotation mapping current torso basis onto target prone basis (idempotent across any anim)
				MulTransposeBMat33(delta, mTgt, mCur);
				MulMat33(newWorld, delta, nonAccum->m_transformWorld.rotate);
				MulTransposeAMat33(newLocal, nonAccum->m_parent->m_transformWorld.rotate, newWorld);
				bool ok = true;
				for (int r = 0; r < 3 && ok; ++r)
					for (int c = 0; c < 3 && ok; ++c)
						if (!std::isfinite(newLocal.cr[r][c])) ok = false;
				if (ok) {
					nonAccum->m_transformLocal.rotate = newLocal;
					UpdateSceneObject((UInt8*)nonAccum);
					//seat pelvis directly onto target floor, shoulder, or horse-rump anchor
					const NiVector3& curPel = pelvis->m_transformWorld.translate;
					if (FiniteVec(curPel)) {
						NiVector3 shift = {
							anchorPos.x - curPel.x,
							anchorPos.y - curPel.y,
							anchorPos.z - curPel.z};
						NiVector3 localShift = WorldDeltaToLocal(nonAccum->m_parent, shift);
						if (FiniteVec(localShift)) {
							nonAccum->m_transformLocal.translate.x += localShift.x;
							nonAccum->m_transformLocal.translate.y += localShift.y;
							nonAccum->m_transformLocal.translate.z += localShift.z;
							UpdateSceneObject((UInt8*)nonAccum);
						}
					}
					if (!computeTorsoFrame(spineUp, bodyRight, bodyBack)) return;
				}
			}
		}

		//save pelvis-level frame for legs before bending upper spine/neck downward
		NiVector3 pelSpineUp = spineUp;
		NiVector3 pelBodyRight = bodyRight;
		NiVector3 pelBodyBack = bodyBack;

		//drape upper spine, neck, and head over shoulder, horse or boot, with a live head squirm on the ground
		float headYaw = std::sin(animPhase * 0.90f) * 0.14f * lie.headLive;
		float headPitch = std::cos(animPhase * 1.15f) * 0.08f * lie.headLive;
		RotateBoneAroundWorldAxis(spine, pelBodyRight, lie.spine);
		RotateBoneAroundWorldAxis(spine1, pelBodyRight, lie.spine1);
		if (spine2 != spine1) RotateBoneAroundWorldAxis(spine2, pelBodyRight, lie.spine2);
		RotateBoneAroundWorldAxis(neck, pelSpineUp, lie.sway + headYaw * 0.6f);
		RotateBoneAroundWorldAxis(neck, pelBodyRight, lie.neck + headPitch * 0.5f);
		RotateBoneAroundWorldAxis(head, pelSpineUp, headYaw * 0.7f);
		RotateBoneAroundWorldAxis(head, pelBodyRight, lie.head + headPitch * 0.6f);
		if (lie.spine != 0.0f || lie.spine1 != 0.0f || lie.spine2 != 0.0f) computeTorsoFrame(spineUp, bodyRight, bodyBack);

		const NiVector3& pelPos = pelvis->m_transformWorld.translate;
		const NiVector3& chestPos = spine2->m_transformWorld.translate;
		if (!FiniteVec(pelPos) || !FiniteVec(chestPos)) return;

		//subtle breathing/squirm motion so live hogtied captives don't look like frozen statues
		float squirm = std::sin(animPhase) * 1.1f;
		float squirm2 = std::cos(animPhase * 1.35f) * 0.9f;

		//1. Lock both arms tightly behind the lower back with wrists touching (progressive during hogtie anim)
		float armBind = CowboyLassoPolicy::Clamp(bindFrac * 1.8f, 0.0f, 1.0f);
		armBind = armBind * armBind * (3.0f - 2.0f * armBind);
		NiVector3 wristsMid = {
			pelPos.x + spineUp.x * (7.5f + squirm2) + bodyBack.x * (12.5f + squirm * 0.5f),
			pelPos.y + spineUp.y * (7.5f + squirm2) + bodyBack.y * (12.5f + squirm * 0.5f),
			pelPos.z + spineUp.z * (7.5f + squirm2) + bodyBack.z * (12.5f + squirm * 0.5f)};
		if (lUpper && lFore && lHand) {
			const NiVector3& sh = lUpper->m_transformWorld.translate;
			NiVector3 tgt = {wristsMid.x - bodyRight.x * 2.2f, wristsMid.y - bodyRight.y * 2.2f, wristsMid.z - bodyRight.z * 2.2f};
			NiVector3 pole = {
				sh.x - bodyRight.x * 16.0f + bodyBack.x * 20.0f - spineUp.x * 8.0f,
				sh.y - bodyRight.y * 16.0f + bodyBack.y * 20.0f - spineUp.y * 8.0f,
				sh.z - bodyRight.z * 16.0f + bodyBack.z * 20.0f - spineUp.z * 8.0f};
			SolveBlendedArm(lUpper, lFore, lHand, tgt, pole, pole, armBind);
		}
		if (rUpper && rFore && rHand) {
			const NiVector3& sh = rUpper->m_transformWorld.translate;
			NiVector3 tgt = {wristsMid.x + bodyRight.x * 2.2f, wristsMid.y + bodyRight.y * 2.2f, wristsMid.z + bodyRight.z * 2.2f};
			NiVector3 pole = {
				sh.x + bodyRight.x * 16.0f + bodyBack.x * 20.0f - spineUp.x * 8.0f,
				sh.y + bodyRight.y * 16.0f + bodyBack.y * 20.0f - spineUp.y * 8.0f,
				sh.z + bodyRight.z * 16.0f + bodyBack.z * 20.0f - spineUp.z * 8.0f};
			SolveBlendedArm(rUpper, rFore, rHand, tgt, pole, pole, armBind);
		}

		//2. Fold both legs backward at the knees with ankles bound tightly together behind the hips
		float legBind = CowboyLassoPolicy::Clamp((bindFrac - 0.35f) / 0.55f, 0.0f, 1.0f);
		legBind = legBind * legBind * (3.0f - 2.0f * legBind);
		float legBack = lie.legBack;
		float legDown = lie.legDown;
		NiVector3 anklesMid = {
			pelPos.x - pelSpineUp.x * (legDown - squirm) + pelBodyBack.x * (legBack + squirm2 * 0.6f),
			pelPos.y - pelSpineUp.y * (legDown - squirm) + pelBodyBack.y * (legBack + squirm2 * 0.6f),
			pelPos.z - pelSpineUp.z * (legDown - squirm) + pelBodyBack.z * (legBack + squirm2 * 0.6f)};
		NiVector3 pelBodyFwd = {-pelBodyBack.x, -pelBodyBack.y, -pelBodyBack.z};
		if (lThigh && lCalf && lFoot && legBind > 0.001f) {
			const NiVector3& hip = lThigh->m_transformWorld.translate;
			NiVector3 tgt = {anklesMid.x - pelBodyRight.x * 2.6f, anklesMid.y - pelBodyRight.y * 2.6f, anklesMid.z - pelBodyRight.z * 2.6f};
			NiVector3 kneePole = {
				hip.x - pelSpineUp.x * 22.0f + pelBodyFwd.x * 28.0f - pelBodyRight.x * 4.0f,
				hip.y - pelSpineUp.y * 22.0f + pelBodyFwd.y * 28.0f - pelBodyRight.y * 4.0f,
				hip.z - pelSpineUp.z * 22.0f + pelBodyFwd.z * 28.0f - pelBodyRight.z * 4.0f};
			SolveBlendedArm(lThigh, lCalf, lFoot, tgt, kneePole, kneePole, legBind);
		}
		if (rThigh && rCalf && rFoot && legBind > 0.001f) {
			const NiVector3& hip = rThigh->m_transformWorld.translate;
			NiVector3 tgt = {anklesMid.x + pelBodyRight.x * 2.6f, anklesMid.y + pelBodyRight.y * 2.6f, anklesMid.z + pelBodyRight.z * 2.6f};
			NiVector3 kneePole = {
				hip.x - pelSpineUp.x * 22.0f + pelBodyFwd.x * 28.0f + pelBodyRight.x * 4.0f,
				hip.y - pelSpineUp.y * 22.0f + pelBodyFwd.y * 28.0f + pelBodyRight.y * 4.0f,
				hip.z - pelSpineUp.z * 22.0f + pelBodyFwd.z * 28.0f + pelBodyRight.z * 4.0f};
			SolveBlendedArm(rThigh, rCalf, rFoot, tgt, kneePole, kneePole, legBind);
		}

		//read actual post-IK wrist & ankle midpoints so the rope cuffs sit right on the bound limbs
		NiVector3 finalWrists = wristsMid;
		if (lHand && rHand && FiniteVec(lHand->m_transformWorld.translate) && FiniteVec(rHand->m_transformWorld.translate)) {
			finalWrists = {
				(lHand->m_transformWorld.translate.x + rHand->m_transformWorld.translate.x) * 0.5f,
				(lHand->m_transformWorld.translate.y + rHand->m_transformWorld.translate.y) * 0.5f,
				(lHand->m_transformWorld.translate.z + rHand->m_transformWorld.translate.z) * 0.5f};
		}
		NiVector3 finalAnkles = anklesMid;
		if (lFoot && rFoot && FiniteVec(lFoot->m_transformWorld.translate) && FiniteVec(rFoot->m_transformWorld.translate)) {
			finalAnkles = {
				(lFoot->m_transformWorld.translate.x + rFoot->m_transformWorld.translate.x) * 0.5f,
				(lFoot->m_transformWorld.translate.y + rFoot->m_transformWorld.translate.y) * 0.5f,
				(lFoot->m_transformWorld.translate.z + rFoot->m_transformWorld.translate.z) * 0.5f};
		}

		NiVector3 anklesAxis = spineUp;
		NormalizeVec({finalAnkles.x - pelPos.x, finalAnkles.y - pelPos.y, finalAnkles.z - pelPos.z}, anklesAxis);
		RefreshActorBounds(root);

		out.posed = true;
		out.chestPos = chestPos;
		out.spineAxis = spineUp;
		out.bodyRight = bodyRight;
		out.wristsPos = finalWrists;
		out.wristsAxis = spineUp;
		out.anklesPos = finalAnkles;
		out.anklesAxis = anklesAxis;
	}

	void ApplyCarryArmIK(PlayerCharacter* pc, bool carrying, float dt)
	{
		float step = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.016f;
		if (carrying) s_carryBlend = CowboyLassoPolicy::Clamp(s_carryBlend + step / 0.20f, 0.0f, 1.0f);
		else s_carryBlend = CowboyLassoPolicy::Clamp(s_carryBlend - step / 0.16f, 0.0f, 1.0f);
		if (s_carryBlend <= 0.001f || !pc || !pc->IsThirdPerson()) return;
		float blend = s_carryBlend * s_carryBlend * (3.0f - 2.0f * s_carryBlend);
		NiNode* root = pc->GetRefNiNode();
		if (!root) return;
		float yaw = std::isfinite(pc->rotation.z) ? pc->rotation.z : 0;
		NiVector3 fwd = {std::sin(yaw), std::cos(yaw), 0};
		NiVector3 right = {std::cos(yaw), -std::sin(yaw), 0};
		//subtle forward lean + slight counter-tilt away from the weighted left shoulder
		NiAVObject* spine = LookupChild(root, "Bip01 Spine");
		NiAVObject* spine1 = LookupChild(root, "Bip01 Spine1");
		RotateBoneAroundWorldAxis(spine, right, -0.07f * blend);
		RotateBoneAroundWorldAxis(spine1, right, -0.05f * blend);
		RotateBoneAroundWorldAxis(spine1, fwd, -0.05f * blend);

		NiAVObject* upper = LookupChild(root, "Bip01 L UpperArm");
		NiAVObject* fore = LookupChild(root, "Bip01 L Forearm");
		NiAVObject* hand = LookupChild(root, "Bip01 L Hand");
		if (!upper || !fore || !hand) return;
		const NiVector3& sh = upper->m_transformWorld.translate;
		if (!FiniteVec(sh)) return;
		//cup left forearm snugly around the captive's legs/hips on the outer left shoulder
		NiVector3 target = {sh.x + fwd.x * 10.5f - right.x * 7.5f, sh.y + fwd.y * 10.5f - right.y * 7.5f, sh.z + 3.0f};
		NiVector3 pole = {sh.x - right.x * 19.0f + fwd.x * 4.0f, sh.y - right.y * 19.0f + fwd.y * 4.0f, sh.z - 16.0f};
		SolveBlendedArm(upper, fore, hand, target, pole, pole, blend);
	}

	struct Trunk {
		CowboyLassoPolicy::Vec3 hips, neck, outward;
		bool known = false;
	};

	static Trunk TrunkOf(NiNode* root, const NiVector3& fwd)
	{
		Trunk trunk;
		NiAVObject* hips = LookupChild(root, "Bip01 Pelvis");
		NiAVObject* neck = LookupChild(root, "Bip01 Neck");
		if (!hips || !neck || !FiniteVec(hips->m_transformWorld.translate) || !FiniteVec(neck->m_transformWorld.translate))
			return trunk;
		const NiVector3& low = hips->m_transformWorld.translate;
		const NiVector3& high = neck->m_transformWorld.translate;
		trunk.hips = {low.x, low.y, low.z};
		trunk.neck = {high.x, high.y, high.z};
		trunk.outward = {fwd.x, fwd.y, fwd.z};
		trunk.known = true;
		return trunk;
	}

	static NiVector3 ClearOfTrunk(const Trunk& trunk, const NiVector3& goal)
	{
		if (!trunk.known) return goal;
		auto at = CowboyLassoPolicy::ClearOfTrunk({goal.x, goal.y, goal.z}, trunk.hips, trunk.neck, trunk.outward);
		return {at.x, at.y, at.z};
	}

	static float Smooth01(float t)
	{
		float c = CowboyLassoPolicy::Clamp(t, 0.0f, 1.0f);
		return c * c * (3.0f - 2.0f * c);
	}

	static bool NearCamera(const NiVector3& pt, const NiVector3& camOrigin, float maxDist)
	{
		if (!std::isfinite(pt.x) || !std::isfinite(pt.y) || !std::isfinite(pt.z)) return false;
		float dx = pt.x - camOrigin.x, dy = pt.y - camOrigin.y, dz = pt.z - camOrigin.z;
		return (dx * dx + dy * dy + dz * dz) <= maxDist * maxDist;
	}

	void ApplyPlayerActionPose(PlayerCharacter* pc, CowboyLassoPolicy::PlayerActionKind kind,
		float progress, const NiVector3& targetPos, bool haveCamera,
		const NiVector3& camOrigin, const NiVector3& camFwd,
		const NiVector3& camRight, const NiVector3& camUp)
	{
		using Kind = CowboyLassoPolicy::PlayerActionKind;
		if (!pc || kind == Kind::None) return;
		float u = CowboyLassoPolicy::Clamp(progress, 0.0f, 1.0f);

		//1st-person choreography: visible two-handed wrap, scoop-lift, lower-down, or stow heave
		if (!pc->IsThirdPerson()) {
			if (!haveCamera) return;
			NiNode* fp = pc->node1stPerson;
			if (!fp) return;
			auto camPt = [&](float f, float r, float up) -> NiVector3 {
				return {
					camOrigin.x + camFwd.x * f + camRight.x * r + camUp.x * up,
					camOrigin.y + camFwd.y * f + camRight.y * r + camUp.y * up,
					camOrigin.z + camFwd.z * f + camRight.z * r + camUp.z * up};
			};
			NiVector3 lTgt = {}, rTgt = {};
			float lBlend = 0.0f, rBlend = 0.0f;
			if (kind == Kind::Hogtie) {
				float env = u < 0.18f ? Smooth01(u / 0.18f) : (u > 0.80f ? Smooth01((1.0f - u) / 0.20f) : 1.0f);
				float wrapPh = (u - 0.16f) * 26.0f;
				float cinch = (u > 0.42f && u < 0.54f) || (u > 0.68f && u < 0.80f) ? 3.8f : 0.0f;
				float cx = std::cos(wrapPh) * 3.8f;
				float sy = std::sin(wrapPh) * 3.2f;
				lTgt = camPt(21.5f + sy * 0.4f, -4.5f - cinch + cx * 0.6f, -10.5f + sy);
				rTgt = camPt(21.5f - sy * 0.4f, 4.5f + cinch - cx * 0.6f, -10.5f - sy);
				lBlend = rBlend = env;
			} else if (kind == Kind::PickUp) {
				float env = u < 0.16f ? Smooth01(u / 0.16f) : (u > 0.84f ? Smooth01((1.0f - u) / 0.16f) : 1.0f);
				float lift = u < 0.38f ? 0.0f : Smooth01((u - 0.38f) / 0.46f);
				float dip = u < 0.38f ? Smooth01(u / 0.38f) : (1.0f - lift);
				float fwdD = 23.0f - lift * 6.0f;
				float upD = -13.5f * dip + (-3.0f) * lift;
				lTgt = camPt(fwdD, -8.0f - lift * 6.0f, upD);
				rTgt = camPt(fwdD, 8.0f - lift * 12.0f, upD - 1.5f);
				lBlend = env;
				rBlend = u > 0.72f ? env * Smooth01((1.0f - u) / 0.28f) : env;
			} else if (kind == Kind::SetDown) {
				float env = u < 0.14f ? Smooth01(u / 0.14f) : (u > 0.54f ? Smooth01((1.0f - u) / 0.46f) : 1.0f);
				float drop = Smooth01(u / 0.46f);
				float fwdD = 18.0f + drop * 6.5f;
				float upD = -4.0f - drop * 10.5f;
				lTgt = camPt(fwdD, -12.0f + drop * 5.0f, upD);
				rTgt = camPt(fwdD, -2.0f + drop * 9.0f, upD);
				lBlend = rBlend = env;
			} else if (kind == Kind::Stow) {
				float heave = std::sin(u * 3.14159265f);
				float push = Smooth01(u / 0.55f);
				lTgt = camPt(19.0f + push * 9.0f, -11.0f + push * 6.0f, -5.0f + heave * 2.5f);
				rTgt = camPt(19.0f + push * 9.0f, 3.0f + push * 4.0f, -6.0f + heave * 2.5f);
				lBlend = rBlend = heave;
			}
			NiAVObject* rUpper = LookupChild(fp, "Bip01 R UpperArm");
			NiAVObject* rFore = LookupChild(fp, "Bip01 R Forearm");
			NiAVObject* rHand = LookupChild(fp, "Bip01 R Hand");
			if (rBlend > 0.01f && rUpper && rFore && rHand && NearCamera(rUpper->m_transformWorld.translate, camOrigin, 75.0f)) {
				const NiVector3& sh = rUpper->m_transformWorld.translate;
				NiVector3 pole = {
					sh.x + camRight.x * 20.0f - camUp.x * 18.0f - camFwd.x * 8.0f,
					sh.y + camRight.y * 20.0f - camUp.y * 18.0f - camFwd.y * 8.0f,
					sh.z + camRight.z * 20.0f - camUp.z * 18.0f - camFwd.z * 8.0f};
				SolveBlendedArm(rUpper, rFore, rHand, rTgt, pole, pole, rBlend);
			}
			NiAVObject* lUpper = LookupChild(fp, "Bip01 L UpperArm");
			NiAVObject* lFore = LookupChild(fp, "Bip01 L Forearm");
			NiAVObject* lHand = LookupChild(fp, "Bip01 L Hand");
			if (lBlend > 0.01f && lUpper && lFore && lHand && NearCamera(lUpper->m_transformWorld.translate, camOrigin, 75.0f)) {
				const NiVector3& sh = lUpper->m_transformWorld.translate;
				NiVector3 pole = {
					sh.x - camRight.x * 20.0f - camUp.x * 18.0f - camFwd.x * 8.0f,
					sh.y - camRight.y * 20.0f - camUp.y * 18.0f - camFwd.y * 8.0f,
					sh.z - camRight.z * 20.0f - camUp.z * 18.0f - camFwd.z * 8.0f};
				SolveBlendedArm(lUpper, lFore, lHand, lTgt, pole, pole, lBlend);
			}
			return;
		}

		//3rd-person full-body choreography: foot-planted leg IK + pelvis drop + spine hinge + dual-arm reach/wrap/heave
		NiNode* root = pc->GetRefNiNode();
		if (!root) return;
		NiAVObject* nonAccum = LookupChild(root, "Bip01 NonAccum");
		NiAVObject* spine = LookupChild(root, "Bip01 Spine");
		NiAVObject* spine1 = LookupChild(root, "Bip01 Spine1");
		NiAVObject* spine2 = LookupChild(root, "Bip01 Spine2");
		NiAVObject* neck = LookupChild(root, "Bip01 Neck");
		NiAVObject* lThigh = LookupChild(root, "Bip01 L Thigh");
		NiAVObject* lCalf = LookupChild(root, "Bip01 L Calf");
		NiAVObject* lFoot = LookupChild(root, "Bip01 L Foot");
		NiAVObject* rThigh = LookupChild(root, "Bip01 R Thigh");
		NiAVObject* rCalf = LookupChild(root, "Bip01 R Calf");
		NiAVObject* rFoot = LookupChild(root, "Bip01 R Foot");
		NiAVObject* lUpper = LookupChild(root, "Bip01 L UpperArm");
		NiAVObject* lFore = LookupChild(root, "Bip01 L Forearm");
		NiAVObject* lHand = LookupChild(root, "Bip01 L Hand");
		NiAVObject* rUpper = LookupChild(root, "Bip01 R UpperArm");
		NiAVObject* rFore = LookupChild(root, "Bip01 R Forearm");
		NiAVObject* rHand = LookupChild(root, "Bip01 R Hand");

		float yaw = std::isfinite(pc->rotation.z) ? pc->rotation.z : 0.0f;
		NiVector3 fwd = {std::sin(yaw), std::cos(yaw), 0.0f};
		NiVector3 right = {std::cos(yaw), -std::sin(yaw), 0.0f};

		float crouch = 0.0f;
		float spinePitch = 0.0f;
		float headLookDown = 0.0f;
		float lArmBlend = 0.0f, rArmBlend = 0.0f;
		bool oneKnee = false;
		if (kind == Kind::Hogtie) {
			crouch = u < 0.24f ? Smooth01(u / 0.24f) : (u > 0.76f ? Smooth01((1.0f - u) / 0.24f) : 1.0f);
			spinePitch = -0.60f * crouch;
			headLookDown = -0.28f * crouch;
			lArmBlend = rArmBlend = crouch;
			oneKnee = true;
		} else if (kind == Kind::PickUp) {
			crouch = u < 0.38f ? Smooth01(u / 0.38f) : Smooth01((0.84f - u) / 0.46f);
			spinePitch = -0.56f * crouch;
			headLookDown = -0.22f * crouch;
			lArmBlend = u < 0.14f ? Smooth01(u / 0.14f) : 1.0f;
			rArmBlend = u < 0.14f ? Smooth01(u / 0.14f) : (u > 0.70f ? Smooth01((1.0f - u) / 0.30f) : 1.0f);
		} else if (kind == Kind::SetDown) {
			crouch = u < 0.46f ? Smooth01(u / 0.46f) : Smooth01((1.0f - u) / 0.54f);
			spinePitch = -0.54f * crouch;
			headLookDown = -0.22f * crouch;
			lArmBlend = rArmBlend = u < 0.12f ? Smooth01(u / 0.12f) : (u < 0.50f ? 1.0f : Smooth01((1.0f - u) / 0.50f));
		} else if (kind == Kind::Stow) {
			float heave = std::sin(u * 3.14159265f);
			crouch = 0.22f * heave;
			spinePitch = -0.28f * heave;
			lArmBlend = rArmBlend = heave;
		}

		//capture original ground foot positions before dropping the pelvis so feet stay planted on the floor
		NiVector3 origLFoot = lFoot ? lFoot->m_transformWorld.translate : NiVector3{};
		NiVector3 origRFoot = rFoot ? rFoot->m_transformWorld.translate : NiVector3{};
		if (crouch > 0.005f && nonAccum && nonAccum->m_parent) {
			float drop = (oneKnee ? 27.0f : 23.0f) * crouch;
			NiVector3 worldShift = {fwd.x * (4.0f * crouch), fwd.y * (4.0f * crouch), -drop};
			NiVector3 localShift = WorldDeltaToLocal(nonAccum->m_parent, worldShift);
			if (FiniteVec(localShift)) {
				nonAccum->m_transformLocal.translate.x += localShift.x;
				nonAccum->m_transformLocal.translate.y += localShift.y;
				nonAccum->m_transformLocal.translate.z += localShift.z;
				UpdateSceneObject((UInt8*)nonAccum);
			}
			if (lThigh && lCalf && lFoot && FiniteVec(origLFoot)) {
				const NiVector3& hip = lThigh->m_transformWorld.translate;
				NiVector3 footTgt = {
					origLFoot.x + (oneKnee ? fwd.x * 7.0f : 0.0f),
					origLFoot.y + (oneKnee ? fwd.y * 7.0f : 0.0f),
					origLFoot.z};
				NiVector3 kneePole = {
					hip.x + fwd.x * 30.0f - right.x * 6.0f,
					hip.y + fwd.y * 30.0f - right.y * 6.0f,
					hip.z - 8.0f};
				SolveBlendedArm(lThigh, lCalf, lFoot, footTgt, kneePole, kneePole, crouch);
			}
			if (rThigh && rCalf && rFoot && FiniteVec(origRFoot)) {
				const NiVector3& hip = rThigh->m_transformWorld.translate;
				NiVector3 footTgt = oneKnee
					? NiVector3{origRFoot.x - fwd.x * 13.0f, origRFoot.y - fwd.y * 13.0f, origRFoot.z + 5.0f}
					: origRFoot;
				NiVector3 kneePole = oneKnee
					? NiVector3{hip.x + fwd.x * 16.0f + right.x * 5.0f, hip.y + fwd.y * 16.0f + right.y * 5.0f, hip.z - 22.0f}
					: NiVector3{hip.x + fwd.x * 30.0f + right.x * 6.0f, hip.y + fwd.y * 30.0f + right.y * 6.0f, hip.z - 8.0f};
				SolveBlendedArm(rThigh, rCalf, rFoot, footTgt, kneePole, kneePole, crouch);
			}
		}

		if (std::fabs(spinePitch) > 0.005f) {
			RotateBoneAroundWorldAxis(spine, right, spinePitch * 0.38f);
			RotateBoneAroundWorldAxis(spine1, right, spinePitch * 0.34f);
			RotateBoneAroundWorldAxis(spine2, right, spinePitch * 0.28f);
		}
		if (std::fabs(headLookDown) > 0.005f)
			RotateBoneAroundWorldAxis(neck, right, headLookDown);

		//drive both hands to the captive's torso/wrists/ankles (clamped to realistic arm reach)
		NiVector3 baseTarget = FiniteVec(targetPos)
			? targetPos
			: NiVector3{pc->position.x + fwd.x * 26.0f, pc->position.y + fwd.y * 26.0f, pc->position.z + 24.0f};
		NiVector3 lTgt = baseTarget, rTgt = baseTarget;
		if (kind == Kind::Hogtie) {
			float wrapPh = (u - 0.18f) * 26.0f;
			float shift = u > 0.50f ? Smooth01((u - 0.50f) / 0.12f) : 0.0f;
			float cinch = (u > 0.42f && u < 0.52f) || (u > 0.68f && u < 0.78f) ? 4.5f : 0.0f;
			float cx = std::cos(wrapPh) * 4.5f;
			float sz = std::sin(wrapPh) * 4.0f;
			NiVector3 center = {
				baseTarget.x + right.x * (shift * 6.0f),
				baseTarget.y + right.y * (shift * 6.0f),
				baseTarget.z + 4.0f};
			lTgt = {center.x - right.x * (4.5f + cinch) + fwd.x * cx, center.y - right.y * (4.5f + cinch) + fwd.y * cx, center.z + sz};
			rTgt = {center.x + right.x * (4.5f + cinch) - fwd.x * cx, center.y + right.y * (4.5f + cinch) - fwd.y * cx, center.z - sz};
		} else {
			lTgt = {baseTarget.x - right.x * 7.5f, baseTarget.y - right.y * 7.5f, baseTarget.z - 2.0f};
			rTgt = {baseTarget.x + right.x * 7.5f, baseTarget.y + right.y * 7.5f, baseTarget.z - 2.0f};
		}

		auto clampReach = [](const NiVector3& sh, const NiVector3& pt, float maxR) -> NiVector3 {
			float dx = pt.x - sh.x, dy = pt.y - sh.y, dz = pt.z - sh.z;
			float d = std::sqrt(dx * dx + dy * dy + dz * dz);
			if (d <= maxR || d < 0.01f) return pt;
			float s = maxR / d;
			return {sh.x + dx * s, sh.y + dy * s, sh.z + dz * s};
		};
		Trunk trunk = TrunkOf(root, fwd);
		if (lArmBlend > 0.01f && lUpper && lFore && lHand && FiniteVec(lUpper->m_transformWorld.translate)) {
			const NiVector3& sh = lUpper->m_transformWorld.translate;
			NiVector3 tgt = ClearOfTrunk(trunk, clampReach(sh, lTgt, 38.0f));
			NiVector3 pole = {sh.x - right.x * 22.0f - fwd.x * 10.0f, sh.y - right.y * 22.0f - fwd.y * 10.0f, sh.z - 14.0f};
			SolveBlendedArm(lUpper, lFore, lHand, tgt, pole, pole, lArmBlend);
		}
		if (rArmBlend > 0.01f && rUpper && rFore && rHand && FiniteVec(rUpper->m_transformWorld.translate)) {
			const NiVector3& sh = rUpper->m_transformWorld.translate;
			NiVector3 tgt = ClearOfTrunk(trunk, clampReach(sh, rTgt, 38.0f));
			NiVector3 pole = {sh.x + right.x * 22.0f - fwd.x * 10.0f, sh.y + right.y * 22.0f - fwd.y * 10.0f, sh.z - 14.0f};
			SolveBlendedArm(rUpper, rFore, rHand, tgt, pole, pole, rArmBlend);
		}
	}

	static void FillCuffBasis(NiMatrix33& m, const NiVector3& axis, const NiVector3& rightHint)
	{
		NiVector3 Z = {};
		if (!NormalizeVec(axis, Z)) {
			FillAxisMatrix(m, axis);
			return;
		}
		NiVector3 X = {};
		if (FiniteVec(rightHint)) {
			//use -rightHint as local +X so right-handed Y = Z x X aligns with +bodyBack (knot sits on the back)
			float d = DotVec(rightHint, Z);
			NiVector3 proj = {-(rightHint.x - Z.x * d), -(rightHint.y - Z.y * d), -(rightHint.z - Z.z * d)};
			if (NormalizeVec(proj, X)) {
				NiVector3 Y = CrossVec(Z, X);
				if (NormalizeVec(Y, Y)) {
					FillBasisColumns(m, X, Y, Z);
					return;
				}
			}
		}
		FillAxisMatrix(m, Z);
	}

	void UpdateHogties(TESObjectCELL* cell, const HogtieVisual* items, UInt32 count)
	{
		if (!count && !s_cuffs && !s_trusses) return;
		NiNode* dyn = count ? CellDynamicNode(cell) : nullptr;
		UInt32 cuffUsed = 0;
		UInt32 trussUsed = 0;
		if (dyn && items) {
			for (UInt32 i = 0; i < count; ++i) {
				const HogtieVisual& it = items[i];
				if (it.kind == HogtieVisualKind::TrussRope) {
					if (trussUsed >= kMaxHogtieTrusses || s_ropeMissing) continue;
					if (!s_hogtieTrusses[trussUsed])
						s_hogtieTrusses[trussUsed] = CloneAsset(kRopeModel, s_ropeMissing);
					NiAVObject* seg = s_hogtieTrusses[trussUsed];
					if (!seg) continue;
					AttachToParent(seg, dyn);
					NiMatrix33 rot = {};
					FillAxisMatrix(rot, it.axis);
					SetWorldTransform(seg, it.pos, rot, it.scale);
					seg->SetHidden(false);
					UpdateSceneObject((UInt8*)seg);
					++trussUsed;
				} else {
					if (cuffUsed >= kMaxHogtieVisuals) continue;
					if (!s_hogties[cuffUsed]) {
						s_hogties[cuffUsed] = CloneAsset(kCuffModel, s_cuffMissing);
						if (!s_hogties[cuffUsed])
							s_hogties[cuffUsed] = CloneAsset(kLoopModel, s_loopMissing);
					}
					NiAVObject* cuff = s_hogties[cuffUsed];
					if (!cuff) continue;
					AttachToParent(cuff, dyn);
					NiMatrix33 rot = {};
					FillCuffBasis(rot, it.axis, it.rightAxis);
					SetWorldTransform(cuff, it.pos, rot, it.scale);
					cuff->SetHidden(false);
					UpdateSceneObject((UInt8*)cuff);
					++cuffUsed;
				}
			}
		}
		for (UInt32 i = cuffUsed; i < s_cuffs; ++i) HideAndDetach(s_hogties[i]);
		s_cuffs = cuffUsed;
		for (UInt32 i = trussUsed; i < s_trusses; ++i) HideAndDetach(s_hogtieTrusses[i]);
		s_trusses = trussUsed;
	}

	void UpdateSaddleCoil(Actor* horse, bool show)
	{
		if (!show || !horse || horse->IsDeleted() || horse->GetDead()) {
			if (s_saddleCoil && s_saddleCoil->m_parent) HideAndDetach(s_saddleCoil);
			return;
		}
		NiNode* root = horse->GetRefNiNode();
		NiNode* bone = nullptr;
		for (const char* name : {"Bip01 Spine2", "Spine2"}) {
			auto* object = LookupChild(root, name);
			if (object && (bone = object->GetNiNode())) break;
		}
		if (!bone) {
			if (s_saddleCoil && s_saddleCoil->m_parent) HideAndDetach(s_saddleCoil);
			return;
		}
		if (!s_saddleCoil) s_saddleCoil = CloneAsset(kCoilModel, s_coilMissing);
		if (!s_saddleCoil) return;
		if (s_saddleCoil->m_parent == bone) return;
		AttachToParent(s_saddleCoil, bone);
		//nestle the coiled lasso cleanly beside the right saddle pommel
		s_saddleCoil->m_transformLocal.translate = {10.5f, 15.5f, 12.0f};
		FillEulerMatrix(s_saddleCoil->m_transformLocal.rotate, 1.25f, 0.2f, 0.4f);
		s_saddleCoil->m_transformLocal.scale = 0.72f;
		s_saddleCoil->SetHidden(false);
		UpdateSceneObject((UInt8*)s_saddleCoil);
	}

	struct HiddenSlot {
		NiAVObject* object = nullptr;
		float scale = 0;
		bool hidden = false;

		void Set(NiAVObject* next, bool firstPerson)
		{
			constexpr float kTiny = 0.0001f;
			if (object != next) {
				if (object) {
					if (firstPerson && object->m_transformLocal.scale == kTiny)
						object->m_transformLocal.scale = scale;
					if (!hidden) object->SetHidden(false);
					if (object->m_parent) UpdateSceneObject((UInt8*)object);
				}
				NiReplaceObject(&object, next);
				if (object) {
					hidden = (object->m_flags & NiAVObject::kNiFlag_Hidden) != 0;
					scale = object->m_transformLocal.scale;
				}
			}
			if (!object) return;
			if (firstPerson) object->m_transformLocal.scale = kTiny;
			object->SetHidden(true);
			if (firstPerson) UpdateSceneObject((UInt8*)object);
		}
	};

	void SetHeldWeaponHidden(PlayerCharacter* pc, bool hidden)
	{
		static HiddenSlot world, arms, weapon;
		if (!hidden && !s_heldWeaponHidden) return;
		auto* third = hidden && pc ? pc->bipedAnims : nullptr;
		auto* first = hidden && pc ? pc->bipedAnims1stPerson : nullptr;
		NiAVObject* slot = first ? first->slotData[BipedAnim::kSlot_Weapon].object : nullptr;
		NiAVObject* bone = hidden && pc ? LookupChild(pc->node1stPerson, "Weapon") : nullptr;
		world.Set(third ? third->slotData[BipedAnim::kSlot_Weapon].object : nullptr, false);
		weapon.Set(bone != slot ? bone : nullptr, true);
		arms.Set(slot, true);
		s_heldWeaponHidden = hidden;
	}

	using LocalVec = CowboyLassoPolicy::Vec3;

	struct ArmFrame {
		NiVector3 origin, right, fwd, up;
	};

	static LocalVec ToLocal(const ArmFrame& f, const NiVector3& p)
	{
		NiVector3 d = {p.x - f.origin.x, p.y - f.origin.y, p.z - f.origin.z};
		return {
			d.x * f.right.x + d.y * f.right.y + d.z * f.right.z,
			d.x * f.fwd.x + d.y * f.fwd.y + d.z * f.fwd.z,
			d.x * f.up.x + d.y * f.up.y + d.z * f.up.z};
	}

	static NiVector3 ToWorld(const ArmFrame& f, const LocalVec& l)
	{
		return {
			f.origin.x + f.right.x * l.x + f.fwd.x * l.y + f.up.x * l.z,
			f.origin.y + f.right.y * l.x + f.fwd.y * l.y + f.up.y * l.z,
			f.origin.z + f.right.z * l.x + f.fwd.z * l.y + f.up.z * l.z};
	}

	static LocalVec ThrowHand(const LocalVec& from, const LocalVec& back, const LocalVec& release,
		const LocalVec& through, const LocalVec& rest, float wind, float flown)
	{
		auto w = CowboyLassoPolicy::ThrowPathAt(wind, flown);
		return {
			from.x * w.from + back.x * w.back + release.x * w.release + through.x * w.through + rest.x * w.rest,
			from.y * w.from + back.y * w.back + release.y * w.release + through.y * w.through + rest.y * w.rest,
			from.z * w.from + back.z * w.back + release.z * w.release + through.z * w.through + rest.z * w.rest};
	}

	static float BraceFrame(ArmFrame& frame, const NiAVObject* left, const Trunk& trunk)
	{
		if (!left) return 0.0f;
		const NiVector3& l = left->m_transformWorld.translate;
		NiVector3 across = {frame.origin.x - l.x, frame.origin.y - l.y, frame.origin.z - l.z};
		NiVector3 right, forward;
		if (!NormalizeVec(across, right)) return 0.0f;
		NiVector3 up = frame.up;
		if (trunk.known)
			up = {trunk.neck.x - trunk.hips.x, trunk.neck.y - trunk.hips.y, trunk.neck.z - trunk.hips.z};
		if (!NormalizeVec(CrossVec(up, right), forward)) return 0.0f;
		frame.right = right;
		frame.fwd = forward;
		frame.up = CrossVec(right, forward);
		return DotVec(across, right) * 0.5f;
	}

	static LocalVec HaulGrip(const LocalVec& pull, float halfWidth, float weight, bool mounted)
	{
		float sideways = pull.x + halfWidth;
		float distance = std::sqrt(sideways * sideways + pull.y * pull.y + pull.z * pull.z);
		float aim = distance > 1.0f ? sideways / distance : 0.0f;
		float lift = distance > 1.0f ? pull.z / distance : 0.0f;
		float reach = std::cos(s_reelCycle) * weight * 6.0f - 3.0f * (1.0f - weight);
		float swing = std::sin(s_reelCycle) * weight;
		float height = -9.0f + lift * 5.0f;
		float centre = mounted ? 6.0f * aim : 4.0f * aim - halfWidth;
		if (!mounted)
			s_leftGoal = {centre - 4.0f, 20.0f - reach, height + swing * (swing > 0.0f ? 4.0f : 1.5f)};
		return {mounted ? centre : centre + 4.0f, 20.0f + reach, height - swing * (swing < 0.0f ? 4.0f : 1.5f)};
	}

	//leave some elbow bend even at the end of a stroke
	static NiVector3 LimitReach(const NiVector3& shoulder, const NiVector3& elbow, const NiVector3& wrist, const NiVector3& target)
	{
		auto distance = [](const NiVector3& a, const NiVector3& b) {
			return CowboyLassoPolicy::Dist3({a.x, a.y, a.z}, {b.x, b.y, b.z});
		};
		float reach = 0.92f * (distance(shoulder, elbow) + distance(elbow, wrist));
		float length = distance(shoulder, target);
		if (length <= reach || length < 0.001f) return target;
		float scale = reach / length;
		return {shoulder.x + (target.x - shoulder.x) * scale, shoulder.y + (target.y - shoulder.y) * scale,
			shoulder.z + (target.z - shoulder.z) * scale};
	}

	//goal and pole are in the frame's axes, the pole from the shoulder
	static void PoseHand(NiAVObject* upper, NiAVObject* fore, NiAVObject* hand, const ArmFrame& frame,
		CowboyLassoPolicy::FollowVec& follow, const LocalVec& goal, const LocalVec& pole, float blend, float step,
		const Trunk* trunk = nullptr, const ArmFrame* brace = nullptr)
	{
		if (!follow.x.live) CowboyLassoPolicy::Seed(follow, ToLocal(frame, hand->m_transformWorld.translate));
		LocalVec at = CowboyLassoPolicy::StepFollow(follow, goal, kHandFollowRate, step);
		ArmFrame shoulder = brace ? *brace : frame;
		shoulder.origin = upper->m_transformWorld.translate;
		NiVector3 poleWorld = ToWorld(shoulder, pole);
		NiVector3 world = ToWorld(frame, at);
		if (trunk) world = ClearOfTrunk(*trunk, world);
		if (brace) world = LimitReach(shoulder.origin, fore->m_transformWorld.translate, hand->m_transformWorld.translate, world);
		SolveBlendedArm(upper, fore, hand, world, poleWorld, poleWorld, blend);
	}

	static void ForgetArmPose()
	{
		s_rightHand = {};
		s_leftHand = {};
		s_twist = {};
		s_lean = {};
		s_elbow = {};
		s_leftWeight = 0.0f;
		s_reelKick = 0.0f;
		s_lastWind = -1.0f;
	}

	void ApplyArmIK(PlayerCharacter* pc, CowboyLassoPolicy::Phase phase,
		float spinAngle, float chargeFrac, float throwWind, bool reeling, bool reelTap,
		const NiVector3& pullTarget, bool mounted, float dt,
		bool haveCamera, const NiVector3& camOrigin, const NiVector3& camFwd,
		const NiVector3& camRight, const NiVector3& camUp)
	{
		using Phase = CowboyLassoPolicy::Phase;
		float step = (std::isfinite(dt) && dt > 0.0f) ? dt : 0.016f;
		if (phase == Phase::Flying && s_prevPhase != Phase::Flying)
			s_throwTimer = 0.0f;
		else if (phase == Phase::Flying)
			s_throwTimer += step;
		s_prevPhase = phase;

		bool caughtPhase = phase >= Phase::CaughtRagdoll && phase != Phase::Retracting;
		if (caughtPhase && reeling) {
			if (reelTap) s_reelKick += 1.25f;
			float give = s_reelKick < step * 9.0f ? s_reelKick : step * 9.0f;
			s_reelKick -= give;
			s_reelWeight = CowboyLassoPolicy::Clamp(s_reelWeight + step / 0.09f, 0.0f, 1.0f);
			s_reelCycle += step * 11.0f + give;
			while (s_reelCycle > 6.2831853f) s_reelCycle -= 6.2831853f;
		} else {
			s_reelKick = 0.0f;
			s_reelWeight = CowboyLassoPolicy::Clamp(s_reelWeight - step / 0.18f, 0.0f, 1.0f);
		}

		if (phase != Phase::Idle) {
			s_armBlend = CowboyLassoPolicy::Clamp(s_armBlend + step / 0.11f, 0.0f, 1.0f);
			s_lastActivePhase = phase;
			s_lastPullTarget = pullTarget;
		} else {
			s_armBlend = CowboyLassoPolicy::Clamp(s_armBlend - step / 0.15f, 0.0f, 1.0f);
		}
		if (!pc || s_armBlend <= 0.001f) {
			ForgetArmPose();
			return;
		}

		Phase effPhase = phase != Phase::Idle ? phase : s_lastActivePhase;
		const NiVector3& effPull = phase != Phase::Idle ? pullTarget : s_lastPullTarget;
		float blend = s_armBlend * s_armBlend * (3.0f - 2.0f * s_armBlend);
		float rw = Smooth01(s_reelWeight);
		bool caught = effPhase >= Phase::CaughtRagdoll && effPhase != Phase::Retracting;
		float wind = phase == Phase::Charging ? throwWind : -1.0f;
		float flown = effPhase == Phase::Flying ? s_throwTimer : -1.0f;
		bool throwing = wind >= 0.0f || flown >= 0.0f;
		bool windStart = wind >= 0.0f && s_lastWind < 0.0f;
		s_lastWind = wind;

		bool firstPerson = !pc->IsThirdPerson();
		if (firstPerson != s_handsFirstPerson) {
			s_handsFirstPerson = firstPerson;
			s_leftWeight = 0.0f;
			s_rightHand = {};
			s_leftHand = {};
		}

		if (firstPerson) {
			NiNode* fp = haveCamera ? pc->node1stPerson : nullptr;
			if (!fp) return;
			ArmFrame frame = {camOrigin, camRight, camFwd, camUp};
			float sx = std::sin(spinAngle);
			float sy = std::cos(spinAngle);
			//hand over hand: pull back low along the centre line, arc up and out on the reach forward
			auto haul = [](float ph, float sideSign) -> LocalVec {
				float c = std::cos(ph);
				float s = std::sin(ph);
				return {sideSign * (s < 0.0f ? (-s * 2.8f) : -0.8f), c * 7.5f, s < 0.0f ? (-s * 3.8f) : (-s * 2.0f)};
			};

			NiAVObject* rUpper = LookupChild(fp, "Bip01 R UpperArm");
			NiAVObject* rFore = LookupChild(fp, "Bip01 R Forearm");
			NiAVObject* rHand = LookupChild(fp, "Bip01 R Hand");
			if (rUpper && rFore && rHand && NearCamera(rUpper->m_transformWorld.translate, camOrigin, 75.0f)) {
				if (!s_rightHand.x.live) CowboyLassoPolicy::Seed(s_rightHand, ToLocal(frame, rHand->m_transformWorld.translate));
				if (windStart) s_throwFrom = {s_rightHand.x.pos, s_rightHand.y.pos, s_rightHand.z.pos};
				LocalVec goal = {10.0f, 28.0f, -3.5f};
				if (throwing) {
					goal = ThrowHand(s_throwFrom, {19.0f, 12.0f, 6.0f}, {7.0f, 31.0f, 7.0f}, {1.0f, 30.0f, -9.0f}, goal, wind, flown);
				} else if (effPhase == Phase::Charging) {
					goal = {14.5f + sx * 3.0f, 24.0f + sy * 2.5f, 3.5f + sy * 1.5f};
				} else if (caught) {
					LocalVec h = haul(s_reelCycle, 1.0f);
					goal = {9.0f + (h.x - 4.5f) * rw, 23.0f + h.y * rw, -6.5f + h.z * rw};
				}
				PoseHand(rUpper, rFore, rHand, frame, s_rightHand, goal, {22.0f, -10.0f, -18.0f}, blend, step);
			}

			NiAVObject* lUpper = LookupChild(fp, "Bip01 L UpperArm");
			NiAVObject* lFore = LookupChild(fp, "Bip01 L Forearm");
			NiAVObject* lHand = LookupChild(fp, "Bip01 L Hand");
			if (lUpper && lFore && lHand && NearCamera(lUpper->m_transformWorld.translate, camOrigin, 75.0f)) {
				LocalVec goal = {-12.0f, 20.0f, -10.5f};
				if (effPhase == Phase::Charging) {
					goal = {-11.5f, 22.0f, -9.5f};
				} else if (caught) {
					LocalVec h = haul(s_reelCycle + 3.14159265f, -1.0f);
					goal = {1.5f + (h.x - 4.0f) * rw, 25.5f + h.y * rw, -6.0f + h.z * rw};
				}
				PoseHand(lUpper, lFore, lHand, frame, s_leftHand, goal, {-22.0f, -10.0f, -18.0f}, blend, step);
			}
			return;
		}

		NiNode* root = pc->GetRefNiNode();
		if (!root) return;
		float yaw = std::isfinite(pc->rotation.z) ? pc->rotation.z : 0;
		CowboyLassoPolicy::Vec3 fwd = {std::sin(yaw), std::cos(yaw), 0};
		CowboyLassoPolicy::Vec3 right = {std::cos(yaw), -std::sin(yaw), 0};
		NiVector3 fwdV = {fwd.x, fwd.y, 0};
		NiVector3 rightV = {right.x, right.y, 0};
		NiVector3 upV = {0, 0, 1.0f};

		//torso coils on the wind-up and unwinds through the throw, leans back and rocks with the haul while reeling
		float twistGoal = 0.0f;
		float leanGoal = 0.0f;
		float coil = -0.10f - 0.06f * chargeFrac;
		if (throwing) {
			auto w = CowboyLassoPolicy::ThrowPathAt(wind, flown);
			twistGoal = coil * w.from + (coil - 0.18f) * w.back + 0.10f * w.release + 0.18f * w.through;
			leanGoal = 0.07f * w.back - 0.10f * w.release - 0.06f * w.through;
		} else if (effPhase == Phase::Charging) {
			twistGoal = coil;
		} else if (caught) {
			twistGoal = (mounted ? 0.08f : -0.15f) * std::cos(s_reelCycle) * rw;
			leanGoal = 0.05f + (0.12f + 0.07f * std::fabs(std::sin(s_reelCycle))) * rw;
		}
		float twist = CowboyLassoPolicy::StepFollow(s_twist, twistGoal, kSpineFollowRate, step) * blend;
		float lean = CowboyLassoPolicy::StepFollow(s_lean, leanGoal, kSpineFollowRate, step) * blend;
		NiAVObject* spine1 = LookupChild(root, "Bip01 Spine1");
		NiAVObject* spine2 = LookupChild(root, "Bip01 Spine2");
		RotateBoneAroundWorldAxis(spine1, rightV, lean * 0.5f);
		RotateBoneAroundWorldAxis(spine2, rightV, lean * 0.5f);
		RotateBoneAroundWorldAxis(spine1, upV, twist * 0.5f);
		RotateBoneAroundWorldAxis(spine2, upV, twist * 0.5f);

		NiAVObject* upper = LookupChild(root, "Bip01 R UpperArm");
		NiAVObject* fore = LookupChild(root, "Bip01 R Forearm");
		NiAVObject* hand = LookupChild(root, "Bip01 R Hand");
		if (!upper || !fore || !hand) return;

		const NiVector3& sh = upper->m_transformWorld.translate;
		ArmFrame frame = {sh, rightV, fwdV, upV};
		CowboyLassoPolicy::Vec3 shV = {sh.x, sh.y, sh.z};
		CowboyLassoPolicy::Vec3 pullV = {effPull.x, effPull.y, effPull.z};

		Trunk trunk = TrunkOf(root, fwdV);
		NiAVObject* lUpper = (caught || s_leftWeight > 0.0f) ? LookupChild(root, "Bip01 L UpperArm") : nullptr;
		ArmFrame brace = frame;
		float halfWidth = BraceFrame(brace, lUpper, trunk);
		if (!s_rightHand.x.live) CowboyLassoPolicy::Seed(s_rightHand, ToLocal(frame, hand->m_transformWorld.translate));
		if (windStart) s_throwFrom = {s_rightHand.x.pos, s_rightHand.y.pos, s_rightHand.z.pos};
		LocalVec goal = {};
		if (throwing) {
			//behind and above the shoulder, out high in front at the release, then through past the braced hold
			auto br = CowboyLassoPolicy::ComputeBracedHandTarget(shV, fwd, right, pullV, mounted);
			LocalVec rest = ToLocal(frame, {br.x, br.y, br.z});
			goal = ThrowHand(s_throwFrom, {15.0f, -11.0f, 13.0f}, {9.0f, 19.0f, 21.0f},
				{rest.x - 3.0f, rest.y + 10.0f, rest.z + 6.0f}, rest, wind, flown);
		} else if (effPhase == Phase::Charging) {
			auto tw = CowboyLassoPolicy::ComputeTwirlHandTarget(shV, fwd, right, spinAngle, chargeFrac);
			goal = ToLocal(frame, {tw.x, tw.y, tw.z});
		} else if (caught) {
			//keep the spring in the throw's frame across the catch
			LocalVec grip = HaulGrip(ToLocal(brace, effPull), halfWidth, rw, mounted);
			goal = ToLocal(frame, ToWorld(brace, grip));
		} else {
			auto br = CowboyLassoPolicy::ComputeBracedHandTarget(shV, fwd, right, pullV, mounted);
			goal = ToLocal(frame, {br.x, br.y, br.z});
		}
		float elbow = CowboyLassoPolicy::StepFollow(s_elbow, effPhase == Phase::Charging ? 2.0f : -22.0f, kSpineFollowRate, step);
		PoseHand(upper, fore, hand, frame, s_rightHand, goal, {caught ? 12.0f : 26.0f, -8.0f, elbow}, blend, step, &trunk, caught ? &brace : nullptr);

		//two-handed alternating hand-over-hand haul on foot (when mounted, left hand stays on horse reins)
		s_leftWeight = mounted ? 0.0f : CowboyLassoPolicy::Clamp(s_leftWeight + (caught ? step / 0.14f : -step / 0.16f), 0.0f, 1.0f);
		if (s_leftWeight <= 0.001f) {
			s_leftHand = {};
			return;
		}
		NiAVObject* lFore = LookupChild(root, "Bip01 L Forearm");
		NiAVObject* lHand = LookupChild(root, "Bip01 L Hand");
		if (!lUpper || !lFore || !lHand) return;
		PoseHand(lUpper, lFore, lHand, brace, s_leftHand, s_leftGoal, {-12.0f, -8.0f, -22.0f}, blend * Smooth01(s_leftWeight), step,
			&trunk, &brace);
	}

	static bool SoundFilePresent(const char* path)
	{
		return path && GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
	}

	void PlayCue(const NiVector3& at, AudioCue cue, float volume)
	{
		const char* path = nullptr;
		switch (cue) {
			case AudioCue::Whirl: path = "Data\\Sound\\fx\\drivables\\actions\\lasso_whirl.wav"; break;
			case AudioCue::Throw: path = "Data\\Sound\\fx\\drivables\\actions\\lasso_throw.wav"; break;
			case AudioCue::Catch: path = "Data\\Sound\\fx\\drivables\\actions\\lasso_catch.wav"; break;
			case AudioCue::Snap: path = "Data\\Sound\\fx\\drivables\\actions\\lasso_snap.wav"; break;
			case AudioCue::Hogtie: path = "Data\\Sound\\fx\\drivables\\actions\\lasso_hogtie.wav"; break;
			case AudioCue::Creak: {
				constexpr const char* kCreak = "Data\\Sound\\fx\\drivables\\actions\\lasso_creak.wav";
				static const bool available = SoundFilePresent(kCreak);
				path = available ? kCreak : nullptr;
				break;
			}
			case AudioCue::Heave: {
				constexpr const char* kHeave = "Data\\Sound\\fx\\drivables\\actions\\lasso_heave.wav";
				static const bool available = SoundFilePresent(kHeave);
				path = available ? kHeave : "Data\\Sound\\fx\\drivables\\actions\\lasso_hogtie.wav";
				break;
			}
		}
		if (!path) return;
		NiVector3 pos = at;
		float gain = SoundPlayback::ListenerGainTo(pos);
		SoundPlayback::Source source{0, true, false, false, gain, 1.0f, false};
		SoundPlayback::PlayOneShotVol(source, path, volume, &pos);
	}

	void Reset()
	{
		SetHeldWeaponHidden(nullptr, false);
		s_tiles = s_cuffs = s_trusses = s_prepared = 0;
		s_heldWeaponHidden = false;
		s_armBlend = 0.0f;
		s_carryBlend = 0.0f;
		s_throwTimer = 0.0f;
		s_reelCycle = 0.0f;
		s_reelWeight = 0.0f;
		s_prevPhase = CowboyLassoPolicy::Phase::Idle;
		s_lastActivePhase = CowboyLassoPolicy::Phase::Idle;
		ForgetArmPose();
		for (auto*& t : s_ropeTiles) DetachAndRelease(t);
		DetachAndRelease(s_loop);
		for (auto*& h : s_hogties) DetachAndRelease(h);
		for (auto*& tr : s_hogtieTrusses) DetachAndRelease(tr);
		DetachAndRelease(s_saddleCoil);
	}
}
