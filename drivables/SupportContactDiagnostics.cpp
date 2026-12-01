#ifndef SUPPORT_CONTACT_DIAGNOSTICS_TEST
#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "HavokBodyApi.h"
#include "SceneApi.h"
#include "SceneQueries.h"
#include "internal/HavokContactEvent.h"
#endif
#include "SupportContactDiagnostics.h"
#include "SupportDiagnostics.h"
#include "dynamics/SupportContactDiagnostic.h"
#include "Log.h"
#include <chrono>

namespace Drivables::SupportContactDiagnostics
{
	using namespace SupportContactDiagnostic;
	static Mailbox s_mail;
	static Sample s_batch[kCapacity];
	static RayComparison s_comparisons[kCapacity];
	static unsigned s_batchFrame = 0, s_batchCount = 0;
	static bool s_updating = false;
	static unsigned s_reportTick = 0;
	static unsigned s_rayFrame = 0, s_raysThisFrame = 0;
	static double s_maxDrainUs = 0, s_previousLogUs = 0;
	struct Totals {
		unsigned samples = 0, baselineReject = 0, priorReject = 0, toi = 0;
		unsigned positiveGap = 0, nonpositiveGap = 0;
		unsigned rays = 0, matched = 0, miss = 0, incomplete = 0, otherBody = 0, self = 0;
		unsigned invalid = 0, stale = 0, rebound = 0, budget = 0;
		unsigned maximumMs = 0, maximumFrames = 0;
		float maximumAngle = 0;
	} static s_totals;
	struct Example {
		Sample sample;
		Geometry geometry;
		float rayNormal[3] = {}, angle = 0, offset = 0;
		unsigned ageMs = 0, ageFrames = 0, probeFrame = 0;
	};
	static Example s_worst[kWorstCount];
	static unsigned s_worstSize = 0;

	void Bind(TESObjectREFR* vehicle, unsigned proxyRefID, hkpRigidBody* body,
		unsigned frame, unsigned filterInfo)
	{
		if (!SupportDiagnostics::Enabled()) { Reset(); return; }
		if (!vehicle || !vehicle->baseForm || !vehicle->parentCell || vehicle->IsDeleted()
			|| !proxyRefID || !body || !body->pWorld) { Reset(); return; }
		Binding binding;
		binding.refID = vehicle->refID;
		binding.baseID = vehicle->baseForm->refID;
		binding.cellID = vehicle->parentCell->refID;
		binding.proxyID = proxyRefID;
		binding.body = reinterpret_cast<std::uintptr_t>(body);
		binding.world = reinterpret_cast<std::uintptr_t>(body->pWorld);
		binding.frame = frame;
		binding.filter = filterInfo;
		s_mail.Bind(binding);
	}

	void Reset() { s_mail.Reset(); }

	void Capture(const hkpRigidBody* ours, const hkpRigidBody* ground,
		const HavokContact::Point* point, bool oursIsA, bool baselineReject,
		bool priorReject, bool toi)
	{
		if (!s_mail.Active()) return;
		//0xd1e160 sets fixed motion type 5; the callback owns both bodies only until it returns
		if (!ours || !ground || !point || ours == ground || !ours->pWorld
			|| ours->pWorld != ground->pWorld || ground->motion.type != hkpMotion::kMotionType_FixedRigid)
			return;
		Sample sample;
		sample.ground = reinterpret_cast<std::uintptr_t>(ground);
		//0xc86400/0xcf2020: motion +0x10 holds the body's world transform
		const auto& transform = ours->motion.motionState.transform;
		for (unsigned i = 0; i < 3; ++i) {
			sample.position[i] = point->position[i];
			sample.normal[i] = point->normal[i];
			sample.origin[i] = (&transform.translation.x)[i];
			for (unsigned axis = 0; axis < 3; ++axis)
				sample.axes[axis][i] = transform.rotation.cr[axis][i];
		}
		sample.gap = point->normal[3];
		sample.oursIsA = oursIsA;
		sample.baselineReject = baselineReject;
		sample.priorReject = priorReject;
		sample.toi = toi;
		s_mail.Push(reinterpret_cast<std::uintptr_t>(ours), reinterpret_cast<std::uintptr_t>(ours->pWorld),
			sample, [] { return GetTickCount(); });
	}

	void CopyFrame(unsigned frame, std::uintptr_t body, std::uintptr_t world,
		unsigned vehicle, unsigned proxy, FrameContacts& out)
	{
		out = FrameContacts();
		if (s_updating || s_batchFrame != frame) return;
		out.available = true;
		out.tick = GetTickCount();
		for (unsigned i = 0; i < s_batchCount; ++i) {
			const auto& sample = s_batch[i];
			const auto& b = sample.binding;
			if (!s_mail.Current(b.epoch) || b.body != body || b.world != world
				|| b.refID != vehicle || b.proxyID != proxy) continue;
			if (frame - b.frame != 1) { ++out.older; continue; }
			++out.total;
			if (out.count == kEnergyContacts) continue;
			out.contacts[out.count++] = { sample, s_comparisons[i] };
		}
	}

	static bool Current(const Binding& binding)
	{
		if (!s_mail.Current(binding.epoch)) return false;
		TESForm* form = LookupForm(binding.refID);
		if (!form || !form->GetIsReference()) return false;
		auto vehicle = static_cast<TESObjectREFR*>(form);
		if (!s_mail.Current(binding.epoch) || vehicle->IsDeleted() || !vehicle->baseForm
			|| vehicle->baseForm->refID != binding.baseID || !vehicle->parentCell
			|| vehicle->parentCell->refID != binding.cellID
			|| vehicle->parentCell->loadingStage != TESObjectCELL::kState_Attached) return false;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		TESObjectREFR* proxy = nullptr;
		//the resolver writes both out-pointers even when no body is found
		auto body = reinterpret_cast<hkpRigidBody*>(HkResolveBodyByID(binding.proxyID, &wrapper, &root, &proxy));
		if (!s_mail.Current(binding.epoch) || !body || !wrapper || !root || !proxy
			|| proxy->IsDeleted() || !proxy->parentCell || proxy->parentCell->refID != binding.cellID)
			return false;
		return reinterpret_cast<std::uintptr_t>(body) == binding.body
			&& reinterpret_cast<std::uintptr_t>(body->pWorld) == binding.world;
	}

	static void KeepWorst(const Example& example)
	{
		unsigned slot = s_worstSize;
		if (slot == kWorstCount) {
			slot = 0;
			for (unsigned i = 1; i < kWorstCount; ++i)
				if (s_worst[i].angle < s_worst[slot].angle) slot = i;
			if (example.angle <= s_worst[slot].angle) return;
		}
		else ++s_worstSize;
		s_worst[slot] = example;
	}

	static void Invalidate(const Binding& binding)
	{
		if (s_mail.Current(binding.epoch)) Reset();
		++s_totals.rebound;
	}

	static void Report(unsigned frame, unsigned tick)
	{
		if (tick - s_reportTick < kReportMs) return;
		auto start = std::chrono::steady_clock::now();
		unsigned elapsed = tick - s_reportTick;
		s_reportTick = tick;
		Drops drops = s_mail.TakeDrops();
		const auto& t = s_totals;
		if (t.samples || drops.busy || drops.full || drops.unbound || drops.epoch
			|| drops.publishBusy || drops.drainBusy) {
			Log("support contact diag: frame=%u tick=%u elapsed_ms=%u samples=%u baseline_reject=%u prior_reject=%u toi=%u positive_gap=%u nonpositive_gap=%u rays=%u matched=%u miss=%u incomplete=%u other_body=%u self=%u invalid=%u stale=%u rebound=%u budget_drop=%u queue_full=%u capture_busy=%u unbound=%u epoch_drop=%u publish_busy=%u drain_busy=%u max_angle=%.2f max_age_ms=%u max_age_frames=%u max_drain_us=%.1f previous_log_us=%.1f",
				frame, tick, elapsed, t.samples, t.baselineReject, t.priorReject, t.toi,
				t.positiveGap, t.nonpositiveGap, t.rays, t.matched, t.miss,
				t.incomplete, t.otherBody, t.self, t.invalid, t.stale, t.rebound, t.budget,
				drops.full, drops.busy, drops.unbound, drops.epoch, drops.publishBusy, drops.drainBusy,
				t.maximumAngle, t.maximumMs, t.maximumFrames, s_maxDrainUs, s_previousLogUs);
			for (unsigned i = 0; i < s_worstSize; ++i) {
				const auto& e = s_worst[i];
				const auto& s = e.sample;
				Log("support contact diag worst: car=%08X base=%08X proxy=%08X epoch=%u bind_frame=%u sample_tick=%u probe_frame=%u ground=%p side=%c baseline_reject=%u prior_reject=%u toi=%u gap_hk=%.5f position=(%.3f,%.3f,%.3f) ground_position=(%.3f,%.3f,%.3f) raw_normal=(%.5f,%.5f,%.5f) car_normal=(%.5f,%.5f,%.5f) ray_normal=(%.5f,%.5f,%.5f) angle=%.2f offset_u=%.3f age_ms=%u age_frames=%u",
					s.binding.refID, s.binding.baseID, s.binding.proxyID, s.binding.epoch, s.binding.frame,
					s.tick, e.probeFrame,
					reinterpret_cast<void*>(s.ground), s.oursIsA ? 'A' : 'B', unsigned(s.baselineReject),
					unsigned(s.priorReject), unsigned(s.toi), s.gap,
					s.position[0] * HavokUnits::kGameUnitsPerPosition,
					s.position[1] * HavokUnits::kGameUnitsPerPosition,
					s.position[2] * HavokUnits::kGameUnitsPerPosition,
					e.geometry.ground[0], e.geometry.ground[1], e.geometry.ground[2],
					s.normal[0], s.normal[1], s.normal[2], e.geometry.normal[0], e.geometry.normal[1],
					e.geometry.normal[2], e.rayNormal[0], e.rayNormal[1], e.rayNormal[2],
					e.angle, e.offset, e.ageMs, e.ageFrames);
			}
		}
		s_totals = {};
		s_worstSize = 0;
		s_maxDrainUs = 0;
		s_previousLogUs = std::chrono::duration<double, std::micro>(
			std::chrono::steady_clock::now() - start).count();
	}

	void Update(unsigned frame)
	{
		if (!SupportDiagnostics::Enabled() || s_updating) return;
		s_updating = true;
		struct Guard { ~Guard() { s_updating = false; } } guard;
		auto start = std::chrono::steady_clock::now();
		if (s_rayFrame != frame) { s_rayFrame = frame; s_raysThisFrame = 0; }
		unsigned count = s_mail.Drain(frame, s_batch);
		s_batchFrame = frame;
		s_batchCount = count;
		for (unsigned i = 0; i < count; ++i) s_comparisons[i] = RayComparison();
		for (unsigned i = 0; i < count; ++i) {
			const Sample& sample = s_batch[i];
			++s_totals.samples;
			s_totals.baselineReject += sample.baselineReject;
			s_totals.priorReject += sample.priorReject;
			s_totals.toi += sample.toi;
			if (std::isfinite(sample.gap)) {
				s_totals.positiveGap += sample.gap > 0;
				s_totals.nonpositiveGap += sample.gap <= 0;
			}
			unsigned tick = GetTickCount();
			if (Stale(sample, frame, tick)) { ++s_totals.stale; continue; }
			if (!s_mail.Current(sample.binding.epoch)) { ++s_totals.rebound; continue; }
			if (s_raysThisFrame == kRaysPerFrame) { ++s_totals.budget; continue; }
			Example example;
			example.sample = sample;
			example.ageMs = tick - sample.tick;
			example.ageFrames = frame - sample.binding.frame;
			example.probeFrame = frame;
			if (!GroundRay(sample, example.geometry)) { ++s_totals.invalid; continue; }
			if (!Current(sample.binding)) { Invalidate(sample.binding); continue; }
			SceneQueries::Context context;
			context.frame = frame;
			const auto& g = example.geometry;
			SceneQueries::RayRequest request { {g.from[0], g.from[1], g.from[2]},
				{g.to[0], g.to[1], g.to[2]}, sample.binding.filter, false };
			float fraction = 0;
			UInt8* hitBody = nullptr;
			NiVector3 normal;
			bool complete = false;
			SceneQueries::RayOutputs output { &fraction };
			output.body = &hitBody;
			output.normal = &normal;
			output.complete = &complete;
			++s_raysThisFrame;
			++s_totals.rays;
			bool hit = SceneQueries::ProbeRay(context, request, output);
			//never dereference a captured body token or keep a form pointer across the ray
			if (!Current(sample.binding)) { Invalidate(sample.binding); continue; }
			tick = GetTickCount();
			if (Stale(sample, frame, tick)) { ++s_totals.stale; continue; }
			example.ageMs = tick - sample.tick;
			if (!complete) { ++s_totals.incomplete; continue; }
			if (!hit) { ++s_totals.miss; continue; }
			std::uintptr_t identity = reinterpret_cast<std::uintptr_t>(hitBody);
			if (identity == sample.binding.body) { ++s_totals.self; continue; }
			if (identity != sample.ground) { ++s_totals.otherBody; continue; }
			example.rayNormal[0] = normal.x;
			example.rayNormal[1] = normal.y;
			example.rayNormal[2] = normal.z;
			if (!std::isfinite(fraction) || fraction < 0 || fraction > 1
				|| !Angle(g.normal, example.rayNormal, example.angle)) { ++s_totals.invalid; continue; }
			example.offset = kRayHalfLength * (1 - 2 * fraction);
			auto& comparison = s_comparisons[i];
			for (unsigned axis = 0; axis < 3; ++axis) comparison.normal[axis] = example.rayNormal[axis];
			comparison.angle = example.angle;
			comparison.frame = frame;
			comparison.matched = true;
			++s_totals.matched;
			if (example.angle > s_totals.maximumAngle) s_totals.maximumAngle = example.angle;
			if (example.ageMs > s_totals.maximumMs) s_totals.maximumMs = example.ageMs;
			if (example.ageFrames > s_totals.maximumFrames) s_totals.maximumFrames = example.ageFrames;
			KeepWorst(example);
		}
		double elapsed = std::chrono::duration<double, std::micro>(
			std::chrono::steady_clock::now() - start).count();
		if (elapsed > s_maxDrainUs) s_maxDrainUs = elapsed;
		Report(frame, GetTickCount());
	}
}
