#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "nvse/GameAPI.h"
#include "nvse/GameData.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "internal/HavokContactEvent.h"
#include "internal/SupportImpulseLayout.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/Log.h"
#include "drivables/TrackedRollTrace.h"
#include <cmath>

#if DRIVABLES_BUILD_MODE == 0
namespace Drivables::TrackedRollTrace {
	using namespace TrackedRollDiagnostic;

	//0xd27ac0/0xd27820: master constraints live at +0xac (0x30-byte entries, u16 count at +0xb0) and slave at +0xb4
	static_assert(offsetof(hkpRigidBody, contactsArr) == 0xAC);
	static_assert(offsetof(hkpRigidBody, contactsSize) == 0xB0);
	static_assert(offsetof(hkpRigidBody, constraintInst) == 0xB4);
	static_assert(sizeof(ConstraintContact) == 0x30);
	static_assert(offsetof(ConstraintContact, instance) == 0x00);

	constexpr unsigned kMaxConstraints = 64;
	constexpr unsigned kMaxAtomContacts = 256;
	constexpr unsigned kMaxCdDepth = 16;

	static ContactMailbox s_mailbox;
	static Recorder s_recorder;
	static AddedContact s_drainScratch[kAddedMailbox];
	static UInt32 s_activeProxyID = 0;
	static std::uintptr_t s_activeBody = 0, s_activeWorld = 0;

	static uint32_t ChildKeyUnderRoot(const hkCdBody* leaf)
	{
		if (!leaf || !leaf->parent) return kInvalidKey;
		const hkCdBody* node = leaf;
		const hkCdBody* parent = leaf->parent;
		for (unsigned depth = 0; depth < kMaxCdDepth && parent->parent; ++depth) {
			node = parent;
			parent = parent->parent;
		}
		return node->shapeKey;
	}

	static uint32_t LeafShapeKey(const hkCdBody* leaf)
	{
		if (!leaf) return kInvalidKey;
		if (leaf->shapeKey != kInvalidKey) return leaf->shapeKey;
		return leaf->parent ? leaf->parent->shapeKey : kInvalidKey;
	}

	static bool ToHullLocal(const hkTransform& t, const float position[3], const float normal[3],
		float gap, bool oursIsA, float outLocal[3], float outNormal[3], float& outGap)
	{
		if (!std::isfinite(gap)) return false;
		float sign = oursIsA ? 1.0f : -1.0f;
		//0xdabca0: point lies on b, point + normal * gap lies on a, normal points b to a
		float d[3];
		for (unsigned i = 0; i < 3; ++i) {
			if (!std::isfinite(position[i]) || !std::isfinite(normal[i])) return false;
			float hull = position[i] + (oursIsA ? normal[i] * gap : 0);
			d[i] = hull - (&t.translation.x)[i];
		}
		for (unsigned axis = 0; axis < 3; ++axis) {
			const float* a = t.rotation.cr[axis];
			outLocal[axis] = (a[0] * d[0] + a[1] * d[1] + a[2] * d[2]) * HavokUnits::kGameUnitsPerPosition;
			outNormal[axis] = (a[0] * normal[0] + a[1] * normal[1] + a[2] * normal[2]) * sign;
			if (!std::isfinite(outLocal[axis]) || !std::isfinite(outNormal[axis])) return false;
		}
		outGap = gap * HavokUnits::kGameUnitsPerPosition;
		return std::isfinite(outGap);
	}

	static BodySample ReadBody(const hkpRigidBody* body)
	{
		if (!body) return BodySample();
		const auto& rot = body->motion.motionState.transform.rotation;
		float axes[3][3];
		for (unsigned axis = 0; axis < 3; ++axis)
			for (unsigned i = 0; i < 3; ++i) axes[axis][i] = rot.cr[axis][i];
		const auto& av = body->motion.angVelocity;
		const auto& lv = body->motion.linVelocity;
		float ang[3] = {av.x, av.y, av.z};
		float lin[3] = {lv.x, lv.y, lv.z};
		float published = kHavokPerGameVel * 70.0f * s_hkImpScale;
		float velToMS = published > 0 ? 1.0f / published : (HavokUnits::kGameUnitsPerPosition / 70.0f);
		return SampleBody(axes, ang, lin, velToMS);
	}

	static const hkpRigidBody* ResolveActiveBody()
	{
		if (!s_activeProxyID || !s_activeBody || !s_activeWorld) return nullptr;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		TESObjectREFR* proxy = nullptr;
		auto* body = reinterpret_cast<const hkpRigidBody*>(HkResolveBodyByID(s_activeProxyID, &wrapper, &root, &proxy));
		if (!body || !wrapper || !root || !proxy || proxy->IsDeleted() || !proxy->parentCell) return nullptr;
		if (reinterpret_cast<std::uintptr_t>(body) != s_activeBody
			|| reinterpret_cast<std::uintptr_t>(body->pWorld) != s_activeWorld)
			return nullptr;
		return body;
	}

	static void ScanConstraint(const hkpRigidBody* body, const void* rawConstraint, FrameRecord& rec)
	{
		using namespace SupportImpulseDiagnostics::Layout;
		const auto* constraint = reinterpret_cast<const Constraint*>(rawConstraint);
		if (!constraint || !constraint->data || constraint->data->vtable != kContactDataVtbl) return;
		const hkpRigidBody* a = constraint->body[0];
		const hkpRigidBody* b = constraint->body[1];
		if (a != body && b != body) return;
		bool oursIsA = a == body;
		const hkpRigidBody* other = oursIsA ? b : a;
		if (!other || other == body || !body->pWorld || other->pWorld != body->pWorld) return;
		const Atom* atom = constraint->data->atom;
		if (!atom || !atom->count || atom->count > atom->capacity || atom->capacity > kMaxAtomContacts
			|| atom->stride < 0x14)
			return;
		++rec.persistManifolds;
		float fric0 = std::isfinite(atom->frictionResults[0]) ? atom->frictionResults[0] : 0;
		float fric1 = std::isfinite(atom->frictionResults[2]) ? atom->frictionResults[2] : 0;
		float friction = std::hypot(fric0, fric1);
		//0xcfd800 appends userDataA then userDataB u32 shape keys at prop +0x14
		const unsigned keyWords = unsigned(atom->userDataA) + unsigned(atom->userDataB);
		const bool hasKeys = keyWords > 0 && (0x14u + 4u * keyWords) <= atom->stride;
		const auto& transform = body->motion.motionState.transform;
		const uint8_t layer = static_cast<uint8_t>(other->layerType & 0x7F);
		const uint8_t motion = other->motion.type;
		for (unsigned p = 0; p < atom->count; ++p) {
			const uint8_t* prop = atom->Properties() + p * atom->stride;
			if (prop[0x0F] & HavokContact::Properties::kDisabled) continue;
			const auto& pt = atom->Points()[p];
			PersistentContact c;
			if (!ToHullLocal(transform, pt.position, pt.normal, pt.normal[3], oursIsA, c.local, c.normal, c.gap))
				continue;
			c.otherBody = reinterpret_cast<std::uintptr_t>(other);
			c.layer = layer;
			c.motion = motion;
			//0xdef570 exports the solved normal impulse to prop +0x00
			float imp = *reinterpret_cast<const float*>(prop);
			c.impulse = std::isfinite(imp) ? imp : 0;
			c.friction = std::isfinite(friction) ? friction : 0;
			if (hasKeys) {
				const auto* keys = reinterpret_cast<const uint32_t*>(prop + 0x14);
				if (oursIsA) {
					c.oursKey = atom->userDataA ? keys[0] : kInvalidKey;
					c.otherKey = atom->userDataB ? keys[atom->userDataA] : kInvalidKey;
				} else {
					c.oursKey = atom->userDataB ? keys[atom->userDataA] : kInvalidKey;
					c.otherKey = atom->userDataA ? keys[0] : kInvalidKey;
				}
			}
			KeepPersistent(rec, c);
		}
	}

	static void SnapshotPersistent(const hkpRigidBody* body, FrameRecord& rec)
	{
		if (!body) return;
		if (body->contactsArr && body->contactsSize) {
			unsigned n = body->contactsSize < kMaxConstraints ? body->contactsSize : kMaxConstraints;
			for (unsigned i = 0; i < n; ++i) ScanConstraint(body, body->contactsArr[i].instance, rec);
		}
		if (body->constraintInst.data && body->constraintInst.size) {
			unsigned n = body->constraintInst.size < kMaxConstraints ? body->constraintInst.size : kMaxConstraints;
			for (unsigned i = 0; i < n; ++i) ScanConstraint(body, body->constraintInst.data[i], rec);
		}
	}

	static bool LogContactsForFrame(const FrameRecord& f, int rel)
	{
		if (rel >= -10 && rel <= 10) return true;
		if (std::fabs(f.preLimit.rollRate) >= 15.0f || std::fabs(f.end.rollRate) >= 15.0f) return true;
		for (unsigned s = 0; s < kStageCount; ++s) {
			if (s == kUnattributed && !f.hasPrev) continue;
			if (std::fabs(f.stageRoll[s]) >= 5.0f) return true;
		}
		return false;
	}

	static void DumpIfReady()
	{
		s_recorder.ConsumeEpisode([](const EpisodeMeta& meta, auto&& at) {
			Log("rolltrace begin: ep %u veh %08X base %08X body %p mass %.0f comZ %.1f invIx %.2e trig_frame %u reason %02X stage %s val %.1f frames %u",
				meta.episode, meta.vehicleID, meta.baseID, reinterpret_cast<void*>(meta.body),
				meta.mass, meta.comZ, meta.invIx, meta.triggerFrame, meta.reason,
				StageName(meta.triggerStage), meta.triggerValue, meta.count);
			for (unsigned i = 0; i < meta.count; ++i) {
				const FrameRecord& f = at(i);
				int rel = static_cast<int>(f.frame) - static_cast<int>(meta.triggerFrame);
				Log("rolltrace f %+d (#%u dt %.4f): roll %.1f>%.1f pitch %.1f up %.2f spd %.1f vz %.2f wR %.1f>%.1f>%.1f wP %.1f>%.1f wY %.1f | dR unat %.1f lim %.1f drv %.1f susp %.1f trv %.1f ast %.1f crsh %.1f oth %.1f | gnd %X sup %.2f/%.2f/%.2f/%.2f flg %02X | add %u(%u) drp %u/%u per %u/%u(%u)",
					rel, f.frame, f.dt,
					f.preLimit.rollDeg, f.end.rollDeg, f.end.pitchDeg, f.end.upDot,
					f.end.speed, f.end.vz,
					f.preLimit.rollRate, f.postLimit.rollRate, f.end.rollRate,
					f.preLimit.pitchRate, f.end.pitchRate, f.end.yawRate,
					f.hasPrev ? f.stageRoll[kUnattributed] : 0.0f,
					f.stageRoll[kHullLimit], f.stageRoll[kDrive], f.stageRoll[kSusp],
					f.stageRoll[kTravel], f.stageRoll[kAssist], f.stageRoll[kCrush], f.stageRoll[kOther],
					unsigned(f.support.gndMask),
					f.support.support[0], f.support.support[1], f.support.support[2], f.support.support[3],
					unsigned(f.support.flags),
					f.addedTotal, f.addedKept, f.addedBusy, f.addedFull,
					f.persistManifolds, f.persistTotal, f.persistKept);
				if (!LogContactsForFrame(f, rel)) continue;
				for (unsigned c = 0; c < f.addedKept; ++c) {
					const AddedContact& a = f.added[c];
					Log("rolltrace add f %+d: kOurs %X kOth %X oth %p L%u M%u loc %.0f/%.0f/%.0f n %.2f/%.2f/%.2f gap %.1f toi %u rej %u",
						rel, a.oursKey, a.otherKey, reinterpret_cast<void*>(a.otherBody),
						unsigned(a.layer), unsigned(a.motion),
						a.local[0], a.local[1], a.local[2],
						a.normal[0], a.normal[1], a.normal[2],
						a.gap, unsigned(a.toi), unsigned(a.rejected));
				}
				for (unsigned c = 0; c < f.persistKept; ++c) {
					const PersistentContact& p = f.persist[c];
					Log("rolltrace per f %+d: kOurs %X kOth %X oth %p L%u M%u loc %.0f/%.0f/%.0f n %.2f/%.2f/%.2f gap %.1f imp %.2f fric %.2f",
						rel, p.oursKey, p.otherKey, reinterpret_cast<void*>(p.otherBody),
						unsigned(p.layer), unsigned(p.motion),
						p.local[0], p.local[1], p.local[2],
						p.normal[0], p.normal[1], p.normal[2],
						p.gap, p.impulse, p.friction);
				}
			}
			Log("rolltrace end: ep %u veh %08X", meta.episode, meta.vehicleID);
		});
	}

	void CaptureContact(const hkpRigidBody* ours, const hkpRigidBody* other,
		const hkCdBody* oursCd, const hkCdBody* otherCd,
		const HavokContact::Point* point, bool oursIsA, bool toi, bool rejected)
	{
		if (!s_mailbox.Active() || !ours || !other || !point || ours == other
			|| !ours->pWorld || ours->pWorld != other->pWorld)
			return;
		uint8_t layer = static_cast<uint8_t>(other->layerType & 0x7F);
		if (layer == LAYER_BIPED) return;
		AddedContact c;
		if (!ToHullLocal(ours->motion.motionState.transform, point->position, point->normal,
				point->normal[3], oursIsA, c.local, c.normal, c.gap))
			return;
		c.otherBody = reinterpret_cast<std::uintptr_t>(other);
		c.oursKey = ChildKeyUnderRoot(oursCd);
		c.otherKey = LeafShapeKey(otherCd);
		c.layer = layer;
		c.motion = other->motion.type;
		c.toi = toi ? 1 : 0;
		c.rejected = rejected ? 1 : 0;
		c.tick = GetTickCount();
		s_mailbox.Push(reinterpret_cast<std::uintptr_t>(ours), reinterpret_cast<std::uintptr_t>(ours->pWorld), c);
	}

	void Reset()
	{
		s_mailbox.Reset();
		s_activeProxyID = 0;
		s_activeBody = 0;
		s_activeWorld = 0;
		if (s_recorder.FlushPending()) DumpIfReady();
	}

	Frame::Frame()
	{
		if (s_recorder.Open()) return;
		if (!s_playerSession.driving || s_playerSession.aiDriving || s_playerSession.passiveMotion
			|| !s_playerSession.cfg.tracked || !s_playerSession.vehRefID || !s_playerSession.hkProxyID) {
			if (s_activeBody) Reset();
			return;
		}
		TimeGlobal* tg = TimeGlobal::Get();
		float dt = tg ? tg->secondsPassed : 0;
		if (!std::isfinite(dt) || dt <= 0.0001f) return;
		if (dt > 0.1f) dt = 0.1f;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		TESObjectREFR* proxy = nullptr;
		auto* body = reinterpret_cast<const hkpRigidBody*>(
			HkResolveBodyByID(s_playerSession.hkProxyID, &wrapper, &root, &proxy));
		if (!body || !wrapper || !root || !proxy || proxy->IsDeleted() || !proxy->parentCell
			|| !body->pWorld || body->motion.type >= hkpMotion::kMotionType_KeyframedRigid
			|| body->motion.bodyMassInv <= 0) {
			if (s_activeBody) Reset();
			return;
		}
		const auto bodyToken = reinterpret_cast<std::uintptr_t>(body);
		const auto worldToken = reinterpret_cast<std::uintptr_t>(body->pWorld);
		s_mailbox.Bind(bodyToken, worldToken);
		UInt32 baseID = proxy->baseForm ? proxy->baseForm->refID : 0;
		float mass = 1.0f / body->motion.bodyMassInv;
		float comZ = body->motion.motionState.sweptTransform.centerOfMassLoc.z * HavokUnits::kGameUnitsPerPosition;
		float invIx = body->motion.inertia.x;
		BodySample pre = ReadBody(body);
		expectedFrame = DrivablesFrame() + 1;
		unsigned now = GetTickCount();
		if (!s_recorder.BeginFrame(s_playerSession.vehRefID, baseID, bodyToken, expectedFrame,
				now, dt, mass, comZ, invIx, pre)) {
			if (s_recorder.Ready()) {
				DumpIfReady();
				if (!s_recorder.BeginFrame(s_playerSession.vehRefID, baseID, bodyToken, expectedFrame,
						now, dt, mass, comZ, invIx, pre))
					return;
			} else return;
		}
		s_activeProxyID = s_playerSession.hkProxyID;
		s_activeBody = bodyToken;
		s_activeWorld = worldToken;
		FrameRecord& rec = s_recorder.ActiveFrame();
		unsigned drained = s_mailbox.Drain(bodyToken, worldToken, s_drainScratch, rec.addedBusy, rec.addedFull);
		for (unsigned i = 0; i < drained; ++i) KeepAdded(rec, s_drainScratch[i]);
		SnapshotPersistent(body, rec);
		active = true;
	}

	void AfterHullLimit()
	{
		if (!s_recorder.Open()) return;
		const hkpRigidBody* body = ResolveActiveBody();
		if (!body) {
			s_recorder.CancelFrame();
			return;
		}
		s_recorder.Observe(kHullLimit, ReadBody(body));
	}

	void BeforeStage(Stage)
	{
		if (!s_recorder.Open() || s_cur != &s_playerSession || s_aiDriving || s_cur->passiveMotion) return;
		const hkpRigidBody* body = ResolveActiveBody();
		if (!body) return;
		s_recorder.Observe(kOther, ReadBody(body));
	}

	void AfterStage(Stage stage)
	{
		if (!s_recorder.Open() || s_cur != &s_playerSession || s_aiDriving || s_cur->passiveMotion) return;
		const hkpRigidBody* body = ResolveActiveBody();
		if (!body) return;
		s_recorder.Observe(stage, ReadBody(body));
	}

	Frame::~Frame()
	{
		if (!active) return;
		if (!s_recorder.Open()) return;
		if (DrivablesFrame() != expectedFrame) {
			s_recorder.CancelFrame();
			return;
		}
		const hkpRigidBody* body = ResolveActiveBody();
		if (!body) {
			s_recorder.CancelFrame();
			if (s_recorder.FlushPending()) DumpIfReady();
			return;
		}
		SupportState sup;
		for (unsigned w = 0; w < 4; ++w) {
			if (s_playerSession.springs.fWheelGnd[w]) sup.gndMask |= static_cast<uint8_t>(1u << w);
			sup.support[w] = s_playerSession.springs.fWheelSupport[w];
			sup.suspN[w] = s_playerSession.hkSuspN[w];
		}
		if (s_playerSession.airborne) sup.flags |= kFlagAirborne;
		if (s_playerSession.rolloverPose.rollover) sup.flags |= kFlagRollover;
		if (s_playerSession.hkRollover.active) sup.flags |= kFlagHkRollover;
		if (s_playerSession.hkFrame.upDot < 0.55f) sup.flags |= kFlagOffWheels;
		if (s_playerSession.passiveMotion) sup.flags |= kFlagPassive;
		s_recorder.FinishFrame(ReadBody(body), sup, expectedFrame);
		DumpIfReady();
		if (!s_playerSession.driving) Reset();
	}
}
#endif
