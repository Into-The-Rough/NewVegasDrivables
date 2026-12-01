#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokBodyApi.h"
#include "drivables/OneBody.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/LooseBodies.h"
#include "drivables/Log.h"
#include "dynamics/LooseBody.h"
#include <cmath>

namespace Drivables::LooseBodies
{
	constexpr unsigned kSeen = 16;
	constexpr unsigned kMail = 8;
	constexpr unsigned kEpisodes = 8;
	//seconds of driving after first contact before the meeting is judged and logged
	constexpr float kJudgeTime = 0.5f;
	//frames a body stays named after a probe saw it, and frames before a failed wake retries
	constexpr UInt32 kSeenFrames = 120;
	constexpr UInt32 kWakeRetryFrames = 60;
	//a mailbox or meeting whose hull stopped updating is dropped after this many frames
	constexpr UInt32 kOrphanFrames = 240;

	struct Seen
	{
		const UInt8* body = nullptr;
		UInt32 refID = 0, baseID = 0, frame = 0, wokeFrame = 0;
		float mass = 0, limit = 0;
		bool wake = false, skipLogged = false;
	};

	struct Mail
	{
		volatile LONG state = 0;
		const UInt8* hull = nullptr;
		const UInt8* other = nullptr;
		unsigned layer = 0, motion = 0;
		float mass = 0, limit = 0;
		float point[3] = {};
		UInt32 age = 0;
	};

	struct Episode
	{
		const UInt8* hull = nullptr;
		const UInt8* other = nullptr;
		UInt32 vehicleID = 0, refID = 0, baseID = 0;
		unsigned layer = 0, motion = 0;
		float mass = 0, limit = 0, speed = 0, wait = 0, quiet = 0;
		float point[3] = {};
		UInt32 frame = 0;
		bool woke = false;
	};

	static Seen s_seen[kSeen];
	static unsigned s_seenNext = 0;
	static Mail s_mail[kMail];
	static Episode s_episodes[kEpisodes];
	static UInt32 s_wakeFrame = 0;

	static float RealMass(const hkpRigidBody* body)
	{
		const hkpMotion& motion = body->motion;
		const hkpMotion* saved = LooseBody::Settled(motion.type) ? motion.savedMotion : nullptr;
		return LooseBody::RealMass(motion.type, motion.bodyMassInv, saved != nullptr,
			saved ? saved->type : 0, saved ? saved->bodyMassInv : 0);
	}

	static Seen* FindSeen(const UInt8* body)
	{
		for (Seen& seen : s_seen)
			if (seen.body == body && seen.body) return &seen;
		return nullptr;
	}

	bool SeeThrough(UInt8* object, TESObjectREFR* owner)
	{
		const auto* hull = (const hkpRigidBody*)s_hkBody;
		const auto* body = (const hkpRigidBody*)object;
		if (!hull || !body || body == hull || body->collisionType != 1
			|| !LooseBody::Eligible(body->layerType & 0x7F)) return false;
		float limit = LooseBody::Limit(hull->motion.bodyMassInv, s_cfgGlobal.looseBodyMassRatio);
		float mass = RealMass(body);
		if (!LooseBody::Light(mass, limit)) return false;
		//vehicles keep their own wake and bump paths
		if (owner && (owner->IsActor() || OneBody::IsHull(owner->refID)
			|| (owner->baseForm && IsWorkerVehicleBase(owner->baseForm)))) return false;
		Seen* seen = FindSeen(object);
		if (!seen || (owner && seen->refID != owner->refID)) {
			seen = &s_seen[s_seenNext++ % kSeen];
			*seen = Seen();
			seen->body = object;
		}
		seen->refID = owner ? owner->refID : 0;
		seen->baseID = owner && owner->baseForm ? owner->baseForm->refID : 0;
		seen->frame = DrivablesFrame();
		seen->mass = mass;
		seen->limit = limit;
		if (owner && LooseBody::Settled(body->motion.type)) seen->wake = true;
		return true;
	}

	void NoteContact(const UInt8* hullObject, const UInt8* otherObject, unsigned layer,
		const float* point)
	{
		const auto* hull = (const hkpRigidBody*)hullObject;
		const auto* other = (const hkpRigidBody*)otherObject;
		if (!hull || !other || hull == other || !LooseBody::Eligible(layer)) return;
		float limit = LooseBody::Limit(hull->motion.bodyMassInv, s_cfgGlobal.looseBodyMassRatio);
		float mass = RealMass(other);
		if (!LooseBody::Light(mass, limit)) return;
		for (Mail& mail : s_mail)
			if (mail.state == 1 && mail.other == otherObject && mail.hull == hullObject) return;
		for (Mail& mail : s_mail) {
			if (InterlockedCompareExchange(&mail.state, -1, 0) != 0) continue;
			mail.hull = hullObject;
			mail.other = otherObject;
			mail.layer = layer;
			mail.motion = other->motion.type;
			mail.mass = mass;
			mail.limit = limit;
			mail.age = 0;
			for (int i = 0; i < 3; i++) mail.point[i] = point ? point[i] : 0;
			InterlockedExchange(&mail.state, 1);
			return;
		}
	}

	static const char* EditorID(UInt32 baseID)
	{
		TESForm* base = baseID ? LookupForm(baseID) : nullptr;
		const char* name = base ? base->GetEditorID() : nullptr;
		return name && *name ? name : "<none>";
	}

	//the reference re-resolves the body, a pointer alone is never trusted across frames
	static bool Wake(Seen& seen, UInt32 vehicleID)
	{
		seen.wake = false;
		UInt32 frame = DrivablesFrame();
		if (seen.wokeFrame && frame - seen.wokeFrame < kWakeRetryFrames) return false;
		seen.wokeFrame = frame;
		TESForm* form = seen.refID ? LookupForm(seen.refID) : nullptr;
		if (!form || form->typeID != kFormType_TESObjectREFR) return false;
		auto* ref = (TESObjectREFR*)form;
		if (!ref->baseForm || ref->baseForm->refID != seen.baseID || ref->IsDeleted() || ref->GetDisabled())
			return false;
		UInt8* worldObj = nullptr;
		NiAVObject* root = nullptr;
		auto* body = (hkpRigidBody*)HkResolveBody(ref, &worldObj, &root);
		bhkNiCollisionObject* collision = root ? root->m_collisionObject : nullptr;
		if (!body || (const UInt8*)body != seen.body || !collision || !worldObj) {
			if (!seen.skipLogged)
				Log("loose body: wake skipped ref %08X %s, its root carries another body",
					seen.refID, EditorID(seen.baseID));
			seen.skipLogged = true;
			return false;
		}
		unsigned before = body->motion.type;
		if (!LooseBody::Settled(before) || !body->motion.savedMotion) return false;
		//dynamic restores the saved concrete motion, 0xc65f40 also flags the node as havok driven
		collision->SetMotionType(hkpMotion::kMotionType_Dynamic, (bhkRigidBody*)worldObj, true);
		Log("loose body: veh %08X woke ref %08X %s layer %u motion %u>%u mass %.1f limit %.1f",
			vehicleID, seen.refID, EditorID(seen.baseID), body->layerType & 0x7F,
			before, body->motion.type, seen.mass, seen.limit);
		return !LooseBody::Settled(body->motion.type);
	}

	static Episode* FindEpisode(const UInt8* hull, const UInt8* other)
	{
		for (Episode& episode : s_episodes)
			if (episode.other == other && episode.hull == hull && episode.other) return &episode;
		return nullptr;
	}

	void Update(TESObjectREFR* vehicle, UInt8* hull, float speed, float dt)
	{
		if (!vehicle || !hull) return;
		UInt32 frame = DrivablesFrame();
		if (s_wakeFrame != frame) {
			s_wakeFrame = frame;
			for (Seen& seen : s_seen)
				if (seen.body && seen.wake) Wake(seen, vehicle->refID);
		}
		for (Mail& slot : s_mail) {
			if (slot.state != 1) continue;
			if (slot.hull != hull) {
				if (++slot.age > kOrphanFrames && InterlockedCompareExchange(&slot.state, -1, 1) == 1)
					InterlockedExchange(&slot.state, 0);
				continue;
			}
			if (InterlockedCompareExchange(&slot.state, -1, 1) != 1) continue;
			Mail mail;
			mail.hull = slot.hull;
			mail.other = slot.other;
			mail.layer = slot.layer;
			mail.motion = slot.motion;
			mail.mass = slot.mass;
			mail.limit = slot.limit;
			for (int i = 0; i < 3; i++) mail.point[i] = slot.point[i];
			InterlockedExchange(&slot.state, 0);
			//identity only, the solver's pointer is named by a probe that saw it this frame or lately
			Seen* seen = FindSeen(mail.other);
			if (seen && frame - seen->frame > kSeenFrames) seen = nullptr;
			bool woke = false;
			if (seen && LooseBody::Settled(mail.motion)) woke = Wake(*seen, vehicle->refID);
			if (FindEpisode(mail.hull, mail.other)) continue;
			Episode* episode = nullptr;
			for (Episode& candidate : s_episodes)
				if (!candidate.other) { episode = &candidate; break; }
			if (!episode) continue;
			*episode = Episode();
			episode->hull = mail.hull;
			episode->other = mail.other;
			episode->vehicleID = vehicle->refID;
			episode->refID = seen ? seen->refID : 0;
			episode->baseID = seen ? seen->baseID : 0;
			episode->layer = mail.layer;
			episode->motion = mail.motion;
			episode->mass = mail.mass;
			episode->limit = mail.limit;
			episode->speed = speed;
			episode->wait = kJudgeTime;
			episode->woke = woke;
			episode->frame = frame;
			for (int i = 0; i < 3; i++) episode->point[i] = mail.point[i] * kGameUnitsPerHavok;
		}
		for (Episode& episode : s_episodes) {
			if (!episode.other) continue;
			if (episode.hull != hull) {
				if (frame - episode.frame > kOrphanFrames) episode = Episode();
				continue;
			}
			episode.frame = frame;
			if (episode.wait > 0) {
				episode.wait -= dt;
				if (episode.wait > 0) continue;
				//one line per meeting, the speed either side of it shows a stop at a glance
				Log("loose body: veh %08X met ref %08X %s layer %u motion %u mass %.1f limit %.1f speed %.1f>%.1f m/s woke %u at %.0f/%.0f/%.0f",
					episode.vehicleID, episode.refID, episode.refID ? EditorID(episode.baseID) : "<unseen>",
					episode.layer, episode.motion, episode.mass, episode.limit, episode.speed, speed,
					episode.woke ? 1u : 0u, episode.point[0], episode.point[1], episode.point[2]);
				episode.quiet = 2.0f;
				continue;
			}
			episode.quiet -= dt;
			if (episode.quiet <= 0) episode = Episode();
		}
	}

	void Reset()
	{
		for (Seen& seen : s_seen) seen = Seen();
		for (Mail& mail : s_mail) InterlockedExchange(&mail.state, 0);
		for (Episode& episode : s_episodes) episode = Episode();
		s_seenNext = 0;
		s_wakeFrame = 0;
	}
}
