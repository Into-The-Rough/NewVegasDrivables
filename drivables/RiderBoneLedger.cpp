#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "dynamics/SkidMarks.h"
#include "drivables/Config.h"
#include "drivables/CoreState.h"
#include "drivables/RiderAnim.h"
#include "drivables/RiderVisualDiag.h"
#include "drivables/SeatNodeEpoch.h"
#include <cstring>

namespace Drivables {
	NiAVObject* RiderLedgerNode(const BicycleRider& r, UInt32 id)
	{
		if (id < kRiderUpperNodes) return reinterpret_cast<NiAVObject* const*>(&r.nodes)[id];
		if (id < kRiderLedgerBones) return reinterpret_cast<NiAVObject* const*>(&r.legNodes)[id - kRiderUpperNodes];
		return nullptr;
	}

	//only a table refreshed in this callback may be dereferenced
	static bool RiderLedgerFresh(const BicycleRider& r, UInt32 id)
	{
		return id < kRiderUpperNodes ? r.nodesResolved && r.nodesEpoch == SeatNodeEpoch::g_current
									 : r.legNodesResolved && r.legEpoch == SeatNodeEpoch::g_current;
	}

	static int RiderLedgerId(const BicycleRider& r, NiAVObject* node)
	{
		if (!node) return -1;
		for (UInt32 id = 0; id < kRiderLedgerBones; id++)
			if (RiderLedgerNode(r, id) == node) return (int)id;
		return -1;
	}

	static void RestoreRiderLedger(BicycleRider& r)
	{
		RiderBoneLedger& l = r.ledger;
		l.previous = l.committed;
		l.committed = l.claimed = l.restored = 0;
		NiAVObject* restored[kRiderLedgerBones];
		UInt32 count = 0;
		for (UInt32 id = 0; id < kRiderLedgerBones; id++) {
			l.foreign[id] = 0;
			UInt32 bit = 1u << id;
			if (!(l.previous & bit) || !RiderLedgerFresh(r, id)) continue;
			NiAVObject* node = RiderLedgerNode(r, id);
			if (!node) continue;
			if (!memcmp(&node->m_transformLocal.rotate, &l.written[id], sizeof(NiMatrix33))) {
				node->m_transformLocal.rotate = l.base[id];
				l.restored |= bit;
				restored[count++] = node;
			} else
				l.foreign[id] = RiderVisualDiag::AngleDegrees(node->m_transformLocal.rotate, l.written[id]);
		}
		for (UInt32 i = 0; i < count; i++) {
			bool nested = false;
			for (NiAVObject* p = restored[i]->m_parent; p && !nested; p = p->m_parent)
				for (UInt32 j = 0; j < count && !nested; j++) nested = restored[j] == p;
			if (!nested) UpdateSceneObject((UInt8*)restored[i]);
		}
	}

	//a clip that stops keying a bone hands our last write back, every pass solves from the pose it found
	void BeginRiderBonePass(BicycleRider& r)
	{
		if (r.ledger.frame == RiderPoseFrame()) return;
		r.ledger.frame = RiderPoseFrame();
		RestoreRiderLedger(r);
	}

	void ClaimRiderBone(BicycleRider& r, NiAVObject* node)
	{
		if (!node) return;
		BeginRiderBonePass(r);
		RiderBoneLedger& l = r.ledger;
		int id = RiderLedgerId(r, node);
		if (id < 0) {
			RiderVisualDiag::Bone(r, node, RiderVisualDiag::kBoneUntracked, 0, l.frame);
			return;
		}
		UInt32 bit = 1u << id;
		auto outcome = l.claimed & bit ? RiderVisualDiag::kBoneSameFrame
			: l.restored & bit         ? RiderVisualDiag::kBoneRestored
			: l.previous & bit         ? RiderVisualDiag::kBoneFresh
									   : RiderVisualDiag::kBoneNew;
		if (!(l.claimed & bit)) {
			l.base[id] = node->m_transformLocal.rotate;
			l.claimed |= bit;
		}
		RiderVisualDiag::Bone(r, node, outcome, l.foreign[id], l.frame);
	}

	void CommitRiderBone(BicycleRider& r, NiAVObject* node)
	{
		int id = RiderLedgerId(r, node);
		if (id < 0 || !(r.ledger.claimed & (1u << id))) return;
		r.ledger.written[id] = node->m_transformLocal.rotate;
		r.ledger.committed |= 1u << id;
	}

	void ReleaseRiderBones(BicycleRider& r)
	{
		RestoreRiderLedger(r);
		r.ledger = RiderBoneLedger();
	}
}
