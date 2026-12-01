#include "HordeDiagnostics.h"
#include "Log.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace Drivables::HordeDiagnostics {
	enum Category : uint32_t {
		kSweep,
		kRunover,
		kPedestrian,
		kAudio,
		kRetirement,
		kPhysics,
		kCamera,
		kCombat,
		kCategories
	};

	struct Format {
		const char* text;
		Category category;
	};

	static constexpr Format kFormats[] = {
		{"sweep: actor %08X base %08X veh %08X speed gu %.0f launch %.1f m/s %s "
		 "pos %.1f/%.1f/%.1f hit %.1f/%.1f/%.1f body %p layer %u group %04X root %p flags %08X life %u",
			kSweep},
		{"sweep: cleared %08X ahead at %.0f", kSweep},
		{"%s %08X (%s) dmg %.1f speed %.0f launch %.1f m/s %s", kRunover},
		{"pedestrian: contact %08X base %08X hull %08X hullbase %08X %s contact %s observe %s speed %.0f clearance %.1f closing %.0f lift %.1f local %.1f/%.1f/%.1f", kPedestrian},
		{"pedestrian: catch %08X base %08X hull %08X hullbase %08X snag bone %s speed %.0f acceleration %.0f break-stretch %.1f local %.1f/%.1f/%.1f", kPedestrian},
		{"pedestrian: tracking %08X %s elapsed %.3f spring %d stretch %.1f relative-speed %.0f local %.1f/%.1f/%.1f", kPedestrian},
		{"sim: oneshot %s vol %.2f", kAudio},
		{"spawn retirement: queued %08X ptr %p base %08X world %u fuse %.1f", kRetirement},
		{"spawn retirement: %08X process %p anim %p node %p controller %p phantom %p", kRetirement},
		{"spawn retirement: submitted %08X ptr %p base %08X world %u", kRetirement},
		{"organic hits: %.0f kg struck, speed kept %.3f%s", kRunover},
		{"support wheel energy: %08X frame %u wheel %u dt %.5f compression-m %.5f rate probe-limited/contact %.4f/%.4f force preload/elastic/damper/applied %.2f/%.2f/%.2f/%.2f elastic-model-J %.3f native-gap %.5f allowed recovery/lead/final %.4f/%.4f/%.4f approach before/after %.4f/%.4f impulse %.5f road %.2f stop-softness %.7f native-k/c %.2f/%.2f contact-offset/refined-rise-u %.4f/%.4f normal %.5f/%.5f/%.5f tyre-deflection-u %.4f", kPhysics},
		{"prop probe: veh %08X col %d %s ref %08X base %08X edid %s actor %08X material %d dist %.1f available %.3f need %.3f work %.3f", kPhysics},
		{"fov probe [%s] t %.2f pc %.1f/%.1f/%.1f pov %u/%u/%u/%u scene fov %.2f flag %u frustum %.4f/%.4f/%.4f/%.4f (%.1f deg) n/f %.1f/%.0f ortho %u cam scale %.3f/%.3f local %.1f/%.1f/%.1f to-marker %.1f fp scale %.3f fp %.1f/%.1f/%.1f cam %.1f/%.1f/%.1f zoom %.1f dist %.1f/%.1f flags %u/%u/%u/%u settings %.1f/%.1f/%.1f/%.1f", kCamera},
		{"fov probe rig: rhand %.1f/%.1f/%.1f lhand %.1f/%.1f/%.1f weapon %.1f/%.1f/%.1f spine2 %.1f/%.1f/%.1f fp-y.cam-x %.3f fp local scale %.3f", kCamera},
		{"fov probe render: camera %p frustum %.6f/%.6f/%.6f/%.6f n/f %.3f/%.1f ortho %u pos %.2f/%.2f/%.2f fp %p hidden %u local %.2f/%.2f/%.2f pov-extra %u/%u", kCamera},
		{"fov probe offset: %s node %p local %.4f/%.4f/%.4f", kCamera},
		{"fov probe animation: %s %u seq %p state %u weight %.3f sample %.3f name %.180s", kCamera},
		{"fov probe animation: arms %p manager %p active %u groups %04X/%04X/%04X/%04X/%04X/%04X/%04X/%04X", kCamera},
		{"combat proxy: actor %08X reason %02X group swap target %08X -> %08X", kCombat},
		{"car target: actor %08X target %08X proxy %08X group car/player %u/%u combat %u distance %.0f actorZ/targetZ %.0f/%.0f controls %02X moved %.0f", kCombat},
		{"car stored: actor %08X no current combat target record", kCombat},
		{"car stored: actor %08X record target %08X locA %.0f/%.0f/%.0f locB %.0f/%.0f/%.0f live %.0f/%.0f/%.0f gap %.0f los %u/%u", kCombat},
		{"wheelguardsample: session P basis %s frame %u substeps %u ref %08X base %08X %s pre %.3f local raw/applied/ground/presentation/cap %.3f/%.3f/%.3f/%.3f/%.3f world ground/presentation %.3f/%.3f pcap %.2f rechecks %u post %.3f saturated %u support %.3f flight %u rollover %u rigDrop %.3f rail %.3f/%.3f node/parent %p/%p rest/local %.3f/%.3f radius/half/scale %.3f/%.3f/%.4f axisZ/localZworldZ %.4f/%.4f", kPhysics},
		{"%s: session P frame %u substeps %u query %u/%u ref %08X base %08X %s phase %s sample %s probe/hit/derived %u/%u/%u centre %.2f/%.2f/%.2f support %.2f/%.2f/%.2f ray %.2f/%.2f/%.2f..%.2f fraction %.6f hit %.2f/%.2f/%.2f clr/calc/safe %.3f/%.3f/%.2f normal %.3f/%.3f/%.3f owner %08X/%08X body/col %p/%p filter %08X/%08X layer %u mat %d keys %08X/%08X/%08X/%08X/%08X/%08X/%08X/%08X cand %u reject self/actor/vehicle/above/invalid %u/%u/%u/%u/%u fail %u/%u", kPhysics},
		{"wheelguardchain: session P frame %u substeps %u ref %08X base %08X WheelFL pre %.3f local raw/applied/ground/presentation/cap %.3f/%.3f/%.3f/%.3f/%.3f world ground/presentation %.3f/%.3f pcap %.2f rechecks %u post %.3f saturated %u support %.3f flight %u rollover %u rigDrop %.3f rail %.3f/%.3f", kPhysics},
		{"wheelguardFL: frame %u substeps %u node %p parent %p rest/local %.3f/%.3f centre/support/gnd %.2f/%.2f/%.2f landscape %u/%.2f radius/half/scale %.3f/%.3f/%.4f axisZ %.4f localZworldZ %.4f rail %.3f/%.3f rigDrop %.3f rayXY %.1f/%.1f", kPhysics},
		{"support: %08X %s mask %X n %.2f/%.2f/%.2f rel %.2f u %.1f/%.1f/%.1f/%.1f spring %.0f/%.0f/%.0f/%.0f stop %.0f/%.0f/%.0f/%.0f skid %d/%.0f peak %.0f@%.0f/%.0f at %.1f/%.1f/%.1f fwd %.3f/%.3f/%.3f road %.2f/%.2f damping %.2f pitch-delta %.4f hop %.3f/%.4f catch %u", kPhysics},
		{"support energy gain: %08X frame %u part %s work %.3f native-v %.4f/%.4f/%.4f>%.4f/%.4f/%.4f angular %.4f/%.4f/%.4f>%.4f/%.4f/%.4f", kPhysics},
		{"support impulse: %08X loss_frame %u export %u pair %p ground %p kind %s point %u/%u schema %u side %c gap_u %.3f position %.3f/%.3f/%.3f normal %.5f/%.5f/%.5f coefficients %.3f/%.3f/%.3f linear %.3f/%.3f/%.3f angular_jacobian %.3f/%.3f/%.3f", kPhysics},
		{"body dent: applied ref %08X root %p shape %p source %p private %p buffers %p/%p amount %.2f moved %u peak %.2f gu total %.2f gu elapsed %u ms part %s", kPhysics},
		{"body dent: %s ref %08X center %.1f/%.1f/%.1f inward %.2f/%.2f/%.2f depth %.2f lamps %X profile %s", kPhysics},
		{"body dent: %s hit ref %08X raw %.1f depth %.2f center %.1f/%.1f/%.1f inward %.2f/%.2f/%.2f", kPhysics},
		{"body dent: limited vertex %u jacobian %.3f total %.2f bound %.2f/%.2f", kPhysics},
		{"body dent: limited triangle %u", kPhysics},
		{"body dent: rejected %s part %s attempt %u", kPhysics},
		{"body dent: refused ref %08X amount %.3f", kPhysics},
		{"body dent: displacement limit ref %08X part %s", kPhysics},
		{"carhandoff: ref %08X window %u %s -> %s samples %u (bones pelvis/Lfoot/Rfoot/Lhand/Rhand)", kCamera},
		{"carhandoff: frame %u %s %s state %u t %.3f/%.3f weight %.3f bones %.3f/%.3f/%.3f/%.3f/%.3f queued %s", kCamera},
		{"ref delete: %s %08X at %p base %08X (%p) cell %08X (%p) by %s%s", kRetirement},
		{"ref delete: %s %08X at %p template %08X (%p) by %s%s", kRetirement},
		{"ref delete: cleared retired link %08X -> %08X (%p)", kRetirement},
		{"hk contact owner: tick %u side %u body %p layer %u group %04X ref %08X base %08X type %u flags %08X pos %.1f/%.1f/%.1f", kPhysics},
		{"hk impact: tick %u pair %08X/%08X body %p/%p type %u closing %.2f point %.1f/%.1f/%.1f normal %.3f/%.3f/%.3f separation gu %.3f", kPhysics},
		{"car sight: %s watch %08X hull %08X rays %u clear %u hull-hit %u other-hit %u budget %u last target/hit %08X/%08X", kCombat},
		{"audio-start: +%ums gain key %08X %.3f -> %.3f queued", kAudio},
		{"audio-start: +%ums acquire %s key %08X gain %.3f path %s", kAudio},
		{"audio-start: +%ums %s key %08X observed %u gain %.3f age %ums", kAudio},
		{"audio-start: +%ums %s key %08X age %ums gain %.3f", kAudio},
		{"audio-start: +%ums context driving %u menu-mode %u pip-boy %u mount %u engine %u ignition %.3f", kAudio},
		{"sim: vehicle sound %s placed %d dist %.0f gain %.2f ai %d", kAudio},
		{"impact: %s %s mat %d key %08X spd %.1f kJ %.1f gain %.2f %s", kAudio},
		{"impact: vehicle crash layer gain %.2f %s", kAudio},
		{"impact: vehicle knock layer gain %.2f %s", kAudio},
		{"sim: spd %.0f gear %u surf %u slip %.2f spin %.2f hb %d air %d vz %.0f freq %.2f trav [%.0f %.0f %.0f %.0f] tilt (%.2f %.2f) bounce %.1f head %.2f corners [FL %.0f FR %.0f RL %.0f RR %.0f]", kPhysics},
		{"fsim: vX %.1f vY %.1f hv %.1f steer %.0f/%.1f env %.2f/%.2f rate %.1f alpha %.2f yawV %.2f moto %.3f/%.3f/%.3f/%+.3f ctl %.3f/%.3f beta %.3f yaw %.3f/%.3f tc %.2f spring [%.0f %.0f %.0f %.0f] whl [%.0f %.0f %.0f %.0f] gnd %d%d%d%d zOff %.0f vertV %.1f pApply %.1f rApply %.1f ffP %.1f ffR %.1f drift %.0f wall %u actor %u ramp %u asst %u", kPhysics},
		{"sim: audio rpm %.0f thr %.2f g%u idle %.1f low %.1f high %.1f road %.1f wind %.1f sq %.1f dirt %.1f drift %.0f mps %.1f boost %.0f fuel %.1f tyre cuts %u", kAudio}};

	static constexpr uint32_t kEnabled = uint32_t(1) << 31;
	static constexpr uint32_t kCountMask = kEnabled - 1;
	static constexpr float kReportSeconds = 5.0f;
	static std::atomic<bool> s_active{false};
	static std::atomic<uint32_t> s_counts[kCategories]{};
	static float s_elapsed = 0;

	static_assert(std::atomic<uint32_t>::is_always_lock_free);

	static void Flush(bool active)
	{
		uint32_t counts[kCategories];
		uint32_t any = 0;
		for (uint32_t i = 0; i < kCategories; ++i) {
			counts[i] = s_counts[i].fetch_and(active ? kEnabled : 0, std::memory_order_relaxed) & kCountMask;
			any |= counts[i];
		}
		if (any) {
			Log("horde diagnostics: suppressed lines sweep %u runover %u pedestrian %u audio %u retirement %u physics %u camera %u combat %u",
				counts[kSweep], counts[kRunover], counts[kPedestrian], counts[kAudio], counts[kRetirement], counts[kPhysics], counts[kCamera], counts[kCombat]);
		}
	}

	void SetActive(bool active)
	{
		if (s_active.load(std::memory_order_relaxed) == active) return;
		s_elapsed = 0;
		if (active) {
			for (auto& count : s_counts) count.store(kEnabled, std::memory_order_relaxed);
			s_active.store(true, std::memory_order_release);
		} else {
			s_active.store(false, std::memory_order_release);
			Flush(false);
		}
	}

	bool Suppress(const char* format)
	{
		if (!format || !s_active.load(std::memory_order_acquire)) return false;
		for (const auto& entry : kFormats) {
			if (std::strcmp(format, entry.text)) continue;
			auto& count = s_counts[entry.category];
			uint32_t state = count.load(std::memory_order_relaxed);
			//the enable bit makes shutdown and counting one atomic decision
			while ((state & kEnabled) && (state & kCountMask) != kCountMask) {
				if (count.compare_exchange_weak(state, state + 1, std::memory_order_relaxed)) return true;
			}
			return false;
		}
		return false;
	}

	void Update(float dt)
	{
		if (!s_active.load(std::memory_order_relaxed) || !std::isfinite(dt) || dt <= 0) return;
		s_elapsed += dt;
		if (s_elapsed < kReportSeconds) return;
		s_elapsed = 0;
		Flush(true);
	}

	void Reset()
	{
		SetActive(false);
		s_elapsed = 0;
	}
}
