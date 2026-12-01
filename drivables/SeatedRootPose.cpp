#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "internal/netimmerse.h"
#include "SeatedRootPose.h"
#include "dynamics/RiderAlignment.h"
#include <cmath>
#include <cstring>

//the sdk math translation unit is not linked; use the native quaternion-to-matrix primitive
NiMatrix33& __fastcall NiMatrix33::FromQuaternion(const NiQuaternion& qt)
{
	((void(__thiscall*)(const NiQuaternion*, NiMatrix33*))0x4F0180)(&qt, this);
	return *this;
}

namespace Drivables::SeatedRootPose
{
	static auto RootBlock(const NiControllerSequence* sequence) -> decltype(sequence->controlledBlocks)
	{
		constexpr unsigned kBlockLimit = 256;
		if (!sequence->controlledBlocks || !sequence->idTags
			|| sequence->numControlledBlocks > kBlockLimit) return nullptr;
		for (unsigned i = 0; i < sequence->numControlledBlocks; ++i) {
			const char* name = sequence->idTags[i].m_kAVObjectName.Get();
			if (name && !strcmp(name, "Bip01 NonAccum")) return &sequence->controlledBlocks[i];
		}
		return nullptr;
	}

	//0xa3fdb0 caches the native sampled transform at +0x0c
	template<class Block, class Vector>
	static bool Sampled(const Block& block, Vector& translate, NiMatrix33& rotate)
	{
		constexpr float kPoseTolerance = .001f;
		constexpr float kMaxRootTranslation = 1e6f;
		if (!block.interpolator || *(UInt32*)block.interpolator != kVtbl_NiTransformInterpolator
			|| RiderAlignment::Contribution(block) < 1.0f - kPoseTolerance) return false;
		const auto& sampled = ((NiTransformInterpolator*)block.interpolator)->transformValue;
		const float* translation = &sampled.translate.x;
		for (unsigned axis = 0; axis < 3; ++axis)
			if (!std::isfinite(translation[axis]) || fabsf(translation[axis]) > kMaxRootTranslation) return false;
		const auto& q = sampled.rotate;
		float norm = q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z;
		if (!std::isfinite(norm) || fabsf(norm - 1) > kPoseTolerance) return false;
		translate = sampled.translate;
		rotate = NiMatrix33(q);
		return true;
	}

	//state alone can lead the displayed pose
	bool Ready(const NiControllerSequence* sequence, const NiAVObject* root)
	{
		constexpr float kPoseTolerance = .001f;
		if (!sequence || !root || sequence->state != NiControllerSequence::kState_Animating) return false;
		auto* block = RootBlock(sequence);
		auto translate = root->m_transformLocal.translate;
		NiMatrix33 rotate;
		if (!block || !Sampled(*block, translate, rotate)) return false;
		const auto& displayed = root->m_transformLocal;
		const float* sampled = &translate.x;
		const float* actual = &displayed.translate.x;
		for (unsigned axis = 0; axis < 3; ++axis)
			if (!std::isfinite(actual[axis]) || fabsf(sampled[axis] - actual[axis]) > kPoseTolerance) return false;
		for (unsigned row = 0; row < 3; ++row)
			for (unsigned col = 0; col < 3; ++col)
				if (!std::isfinite(displayed.rotate.cr[row][col])
					|| fabsf(rotate.cr[row][col] - displayed.rotate.cr[row][col]) > kPoseTolerance) return false;
		return true;
	}

	//a clip holding the whole root gives its own sample, native foot placement can shift the displayed bone.
	//a clip out of the root's blend leaves the displayed root to the clips under it
	bool Root(const NiControllerSequence* sequence, const NiAVObject* root, NiVector3& translate, NiMatrix33& rotate, bool requireClipRoot)
	{
		if (!sequence || !root || sequence->state != NiControllerSequence::kState_Animating) return false;
		auto* block = RootBlock(sequence);
		if (requireClipRoot || (block && RiderAlignment::Contribution(*block) > 0))
			return block && Sampled(*block, translate, rotate);
		const auto& displayed = root->m_transformLocal;
		const float* actual = &displayed.translate.x;
		for (unsigned axis = 0; axis < 3; ++axis)
			if (!std::isfinite(actual[axis])) return false;
		for (unsigned row = 0; row < 3; ++row)
			for (unsigned col = 0; col < 3; ++col)
				if (!std::isfinite(displayed.rotate.cr[row][col])) return false;
		translate = displayed.translate;
		rotate = displayed.rotate;
		return true;
	}

	float Share(const NiControllerSequence* sequence)
	{
		auto* block = sequence ? RootBlock(sequence) : nullptr;
		return block ? RiderAlignment::Contribution(*block) : -1;
	}
}
