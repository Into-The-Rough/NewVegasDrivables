#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "internal/havok.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/SceneApi.h"
#include "drivables/HavokPhysics.h"
#include "drivables/SupportRide.h"
#include "drivables/SupportEnergyDiagnostics.h"
#include "drivables/SupportDiagnostics.h"
#include "drivables/SupportContactDiagnostics.h"
#include "drivables/SupportImpulseDiagnostics.h"
#include "dynamics/SupportContactDiagnostic.h"
#include "dynamics/SupportImpulseDiagnostic.h"
#include "drivables/Log.h"
#include "dynamics/SupportEnergyDiagnostic.h"

namespace Drivables::SupportEnergyDiagnostics
{
	using namespace SupportEnergyDiagnostic;

	struct Window
	{
		unsigned frames = 0, samples[kCount] = {};
		float seconds = 0;
		double kinetic[kCount] = {}, gravity[kCount] = {};
		double gain[kCount] = {};
		unsigned gainFrame[kCount] = {};
		Sample gainBefore[kCount], gainAfter[kCount];
		double worst = 0;
		unsigned worstFrame = 0;
		Part worstPart = kBetween;
		Sample worstBefore, worstAfter;
		SupportContactDiagnostic::FrameContacts contacts;
		SupportImpulseDiagnostic::Frame impulses;
	};

	struct State
	{
		unsigned body = 0, world = 0, proxy = 0, vehicle = 0, base = 0, frame = 0;
		unsigned reportTick = 0;
		float scale = 0;
		bool valid = false;
		Sample previous;
		Window window;
	};
	static State s_state;
	static SupportImpulseDiagnostic::Frame s_impulses;
	static const char* const s_names[kCount] = { "between", "other", "springs", "stops", "drive", "assist" };

	static void Report();

	void Reset()
	{
		if (s_state.valid && s_state.window.frames) Report();
		s_state = State();
		s_impulses = {};
		SupportImpulseDiagnostics::Reset();
	}

	static bool Read(hkpRigidBody* body, Sample& sample)
	{
		if (!body || !body->pWorld) return false;
		auto& motion = body->motion;
		if ((motion.type != hkpMotion::kMotionType_Box && motion.type != hkpMotion::kMotionType_Sphere)
			|| !std::isfinite(motion.bodyMassInv) || motion.bodyMassInv <= 0) return false;
		sample.mass = 1.0 / motion.bodyMassInv;
		const auto& com = motion.motionState.sweptTransform.centerOfMass1;
		const auto& transform = motion.motionState.transform;
		for (int i = 0; i < 3; i++) {
			sample.position[i] = (&com.x)[i];
			sample.velocity[i] = (&motion.linVelocity.x)[i];
			sample.angular[i] = (&motion.angVelocity.x)[i];
			sample.gravity[i] = (&body->pWorld->gravity.x)[i];
			sample.origin[i] = (&transform.translation.x)[i];
			for (int axis = 0; axis < 3; axis++) sample.axes[axis][i] = transform.rotation.cr[axis][i];
		}
		__declspec(align(16)) hkMatrix3x4 inertia;
		//slot 0x18: sphere 0xd1e230, box 0xd1e8c0, thiscall with aligned output only
		motion.GetInertiaWorld(&inertia);
		Kinetic(sample, inertia.cr);
		return Valid(sample);
	}

	static void Record(Part part, const Sample& sample)
	{
		if (!Comparable(s_state.previous, sample)) {
			Reset();
			return;
		}
		Change change = Difference(s_state.previous, sample);
		auto& window = s_state.window;
		window.samples[part]++;
		window.kinetic[part] += change.kinetic;
		window.gravity[part] += change.gravity;
		if (change.remainder > window.gain[part]) {
			window.gain[part] = change.remainder;
			window.gainFrame[part] = s_state.frame;
			window.gainBefore[part] = s_state.previous;
			window.gainAfter[part] = sample;
		}
		if (change.remainder < window.worst) {
			window.worst = change.remainder;
			window.worstFrame = s_state.frame;
			window.worstPart = part;
			window.worstBefore = s_state.previous;
			window.worstAfter = sample;
			window.contacts = SupportContactDiagnostic::FrameContacts();
			window.impulses = part == kBetween ? s_impulses : SupportImpulseDiagnostic::Frame();
			if (part == kBetween)
				SupportContactDiagnostics::CopyFrame(s_state.frame, s_state.body, s_state.world,
					s_state.vehicle, s_state.proxy, window.contacts);
		}
		s_state.previous = sample;
	}

	static void Report()
	{
		const auto& w = s_state.window;
		double remainder[kCount], gravity = 0;
		for (int i = 0; i < kCount; i++) {
			remainder[i] = (w.kinetic[i] - w.gravity[i]) * 0.001;
			gravity += w.gravity[i] * 0.001;
		}
		const auto& p = s_state.previous;
		//native energy / 1000, independent of the mod's velocity calibration
		Log("support energy: %08X base %08X frame %u frames %u dt %.3f unit native/1000 scale %.4f mass %.1f kinetic %.3f/%.3f gravity %.3f work between/other/springs/stops/drive %.3f/%.3f/%.3f/%.3f/%.3f samples %u/%u/%u/%u/%u at %.2f/%.2f/%.2f",
			s_state.vehicle, s_state.base, s_state.frame, w.frames, w.seconds, s_state.scale, p.mass,
			p.linear * 0.001, p.rotational * 0.001, gravity,
			remainder[0], remainder[1], remainder[2], remainder[3], remainder[4],
			w.samples[0], w.samples[1], w.samples[2], w.samples[3], w.samples[4],
			p.position[0] * 7, p.position[1] * 7, p.position[2] * 7);
		Log("support energy assist: %08X frame %u work %.3f samples %u", s_state.vehicle,
			s_state.frame, remainder[kAssist], w.samples[kAssist]);
		for (unsigned part = 0; part < kCount; ++part) {
			if (w.gain[part] <= 0) continue;
			const auto& a = w.gainBefore[part];
			const auto& b = w.gainAfter[part];
			Log("support energy gain: %08X frame %u part %s work %.3f native-v %.4f/%.4f/%.4f>%.4f/%.4f/%.4f angular %.4f/%.4f/%.4f>%.4f/%.4f/%.4f",
				s_state.vehicle, w.gainFrame[part], s_names[part], w.gain[part] * 0.001,
				a.velocity[0], a.velocity[1], a.velocity[2], b.velocity[0], b.velocity[1], b.velocity[2],
				a.angular[0], a.angular[1], a.angular[2], b.angular[0], b.angular[1], b.angular[2]);
		}
		if (w.worst < 0) {
			const auto& a = w.worstBefore;
			const auto& b = w.worstAfter;
			Log("support energy worst: %08X frame %u part %s work %.3f native-v %.3f/%.3f/%.3f>%.3f/%.3f/%.3f angular %.3f/%.3f/%.3f>%.3f/%.3f/%.3f at %.2f/%.2f/%.2f>%.2f/%.2f/%.2f gravity %.3f/%.3f/%.3f",
				s_state.vehicle, w.worstFrame, s_names[w.worstPart], w.worst * 0.001,
				a.velocity[0], a.velocity[1], a.velocity[2], b.velocity[0], b.velocity[1], b.velocity[2],
				a.angular[0], a.angular[1], a.angular[2], b.angular[0], b.angular[1], b.angular[2],
				a.position[0] * 7, a.position[1] * 7, a.position[2] * 7,
				b.position[0] * 7, b.position[1] * 7, b.position[2] * 7,
				b.gravity[0], b.gravity[1], b.gravity[2]);
			Log("support energy pose: %08X frame %u origin %.2f/%.2f/%.2f>%.2f/%.2f/%.2f fwd %.5f/%.5f/%.5f>%.5f/%.5f/%.5f up %.5f/%.5f/%.5f>%.5f/%.5f/%.5f contacts available %u total %u kept %u older %u",
				s_state.vehicle, w.worstFrame,
				a.origin[0] * 7, a.origin[1] * 7, a.origin[2] * 7,
				b.origin[0] * 7, b.origin[1] * 7, b.origin[2] * 7,
				a.axes[0][0], a.axes[0][1], a.axes[0][2], b.axes[0][0], b.axes[0][1], b.axes[0][2],
				a.axes[2][0], a.axes[2][1], a.axes[2][2], b.axes[2][0], b.axes[2][1], b.axes[2][2],
				unsigned(w.contacts.available), w.contacts.total, w.contacts.count, w.contacts.older);
			for (unsigned i = 0; i < w.contacts.count; ++i) {
				const auto& c = w.contacts.contacts[i];
				const auto& s = c.sample;
				float local[3] = {};
				bool valid = SupportContactDiagnostic::LocalHullPoint(s, local);
				constexpr float units = HavokUnits::kGameUnitsPerPosition;
				Log("support energy contact: %08X loss_frame %u bind_frame %u sample_tick %u age_ms %u ground %p side %c rejected %u/%u toi %u gap_u %.3f local_valid %u hull_local %.3f/%.3f/%.3f raw_position %.3f/%.3f/%.3f normal %.5f/%.5f/%.5f ray_matched %u ray_frame %u ray_normal %.5f/%.5f/%.5f angle %.2f",
					s_state.vehicle, w.worstFrame, s.binding.frame, s.tick, w.contacts.tick - s.tick, reinterpret_cast<void*>(s.ground),
					s.oursIsA ? 'A' : 'B', unsigned(s.baselineReject), unsigned(s.priorReject), unsigned(s.toi),
					s.gap * units, unsigned(valid), local[0], local[1], local[2],
					s.position[0] * units, s.position[1] * units, s.position[2] * units,
					s.normal[0], s.normal[1], s.normal[2], unsigned(c.ray.matched), c.ray.frame,
					c.ray.normal[0], c.ray.normal[1], c.ray.normal[2], c.ray.angle);
			}
		}
		SupportImpulseDiagnostics::Report(s_state.vehicle, w.worstFrame, w.impulses);
		s_state.window = Window();
	}

	void Begin(TESObjectREFR* vehicle, hkpRigidBody* body, float dt)
	{
		if (s_cur != &s_playerSession) return;
		if (!SupportDiagnostics::Enabled()) { Reset(); return; }
		if (!vehicle || !s_cfg.supportRide || s_cur->passiveMotion || s_cur->flightAuthority
			|| !UsesTyreContact(s_cfg) || UsesSuspensionContactAuthority(s_cfg)
			|| !std::isfinite(dt) || dt <= 0 || dt >= 0.1f) { Reset(); return; }
		Sample sample;
		if (!Read(body, sample)) { Reset(); return; }
		unsigned frame = DrivablesFrame();
		if (s_state.body != (unsigned)body || s_state.world != (unsigned)body->pWorld
			|| s_state.vehicle != vehicle->refID || s_state.proxy != s_hkProxyID
			|| frame - s_state.frame != 1 || !Comparable(s_state.previous, sample)) Reset();
		SupportImpulseDiagnostics::Begin(frame, reinterpret_cast<std::uintptr_t>(body),
			reinterpret_cast<std::uintptr_t>(body->pWorld), vehicle->refID, s_hkProxyID, s_impulses);
		s_state.frame = frame;
		if (s_state.valid) Record(kBetween, sample);
		else {
			s_state.body = (unsigned)body;
			s_state.world = (unsigned)body->pWorld;
			s_state.vehicle = vehicle->refID;
			s_state.base = vehicle->baseForm ? vehicle->baseForm->refID : 0;
			s_state.proxy = s_hkProxyID;
			s_state.previous = sample;
			s_state.reportTick = GetTickCount();
			s_state.valid = true;
		}
		s_state.scale = kHavokPerGameVel * 70.0f * s_hkImpScale;
		s_state.window.frames++;
		s_state.window.seconds += dt;
		unsigned tick = GetTickCount();
		if (tick - s_state.reportTick >= 1000) {
			s_state.reportTick = tick;
			Report();
		}
	}

	void TraceWheel(const Wheel& w)
	{
#if DRIVABLES_BUILD_MODE != 0
		return;
#endif
		if (s_cur != &s_playerSession || !s_state.valid || s_state.frame != DrivablesFrame()
			|| s_state.body != (unsigned)s_hkBody) return;
		//retain short stop events and damper reversals, sample ordinary spring motion every eight frames
		if (w.impulse == 0 && w.rawRate * w.filteredRate >= 0
			&& s_state.frame % 8 != 0) return;
		Log("support wheel energy: %08X frame %u wheel %u dt %.5f compression-m %.5f rate probe-limited/contact %.4f/%.4f force preload/elastic/damper/applied %.2f/%.2f/%.2f/%.2f elastic-model-J %.3f native-gap %.5f allowed recovery/lead/final %.4f/%.4f/%.4f approach before/after %.4f/%.4f impulse %.5f road %.2f stop-softness %.7f native-k/c %.2f/%.2f contact-offset/refined-rise-u %.4f/%.4f normal %.5f/%.5f/%.5f tyre-deflection-u %.4f",
			s_state.vehicle, s_state.frame, w.index, w.dt, w.compression, w.rawRate, w.filteredRate,
			w.preload, w.elastic, w.damper, w.force, w.potential, w.gap,
			w.recoveryAllowed, w.lead, w.allowed, w.before, w.after, w.impulse, w.road, w.softness, w.stiffness, w.stopDamping,
			w.contactOffset, w.refinedRise, w.normal[0], w.normal[1], w.normal[2], w.tyreDeflection);
	}

	void Observe(Part part)
	{
		if (s_cur != &s_playerSession || !s_state.valid || !SupportRide::Enabled()) return;
		if ((unsigned)s_hkBody != s_state.body || s_state.frame != DrivablesFrame()) { Reset(); return; }
		Sample sample;
		if (!Read((hkpRigidBody*)s_hkBody, sample)) { Reset(); return; }
		Record(part, sample);
	}
}
