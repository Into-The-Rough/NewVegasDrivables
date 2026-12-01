#include "PlaneFlightSim.h"
#include "../camera/PlaneAimView.h"
#include <limits>

int main()
{
	using namespace DrivingDynamics;
	for (auto preset : {kHandlingSim, kHandlingBalanced, kHandlingArcade}) {
		float down = preset == kHandlingArcade ? 80 : preset == kHandlingBalanced ? 35
																				  : 0;
		float across = preset == kHandlingArcade ? 60 : preset == kHandlingBalanced ? 15
																					: 0;
		for (float yaw : {-3.0f, -1.0f, 0.0f, 1.0f, 3.0f})
			for (float pitch : {-1.5f, -.2f, 0.0f, .5f, 1.5f}) {
				Vec target{std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch)};
				Vec ray = PlaneAim::Direction(target, preset);
				assert(std::fabs(Dot(ray, ray) - 1) < .00001f);
				assert(std::fabs(std::atan2(ray.y, ray.x)) <= across * kPi / 180 + .00001f);
				assert(std::asin(ray.z) >= -down * kPi / 180 - .00001f);
				if (preset != kHandlingSim && std::fabs(yaw) < across * kPi / 180 && pitch >= -down * kPi / 180 && pitch <= .1f)
					assert(Dot(ray, target) > .99999f);
			}
	}
	assert(PlaneAim::Direction({0, 0, 0}, kHandlingArcade).x == 1);
	assert(PlaneAim::Direction({NAN, 0, 0}, kHandlingArcade).x == 1);
	for (const auto* spec : {&PlaneSpec::kSmallPlane, &PlaneSpec::kBiplane, &PlaneSpec::kFighterJet, &PlaneSpec::kB29}) {
		for (auto preset : {kHandlingBalanced, kHandlingArcade})
			for (int hz : {30, 60, 120}) {
				Sim sim;
				sim.spec = spec;
				sim.handling = preset;
				sim.rate = spec->ManualRate();
				sim.position.z = 300;
				sim.velocity.x = spec->cruiseMin * 1.4f;
				sim.s.grounded = false;
				sim.s.gearDown = false;
				sim.s.gear = 0;
				sim.s.throttle = sim.s.spool = 1;
				sim.aiming = true;
				float worst = 0;
				for (int frame = 0; frame < 60 * hz; ++frame) {
					if (frame == 20 * hz) {
						sim.omega = {.08f, .04f, .04f};
						sim.velocity.z -= 2;
					}
					sim.Step(1.0f / hz, float(frame) / hz, .5f, -.5f, true, 0, 0);
					if (!sim.aimHold.course.active) std::printf("DROP profile %u t %.2f speed %.2f bank %.3f nose %.3f height %.2f throttle %.3f\n", spec->profile, float(frame) / hz, sim.Local(sim.velocity).x, std::atan2(sim.l.z, sim.u.z), std::asin(sim.f.z), sim.position.z, sim.s.throttle);
					assert(sim.aimHold.course.active);
					worst = (std::max)(worst, std::fabs(sim.position.z - 300));
				}
				std::printf("aim hold %u mode %u %d Hz height %.2f worst %.2f heading %.4f\n", spec->profile, preset, hz, sim.position.z, worst, std::atan2(sim.f.y, sim.f.x));
				assert(worst < 12 && std::fabs(sim.position.z - 300) < 2 && std::fabs(std::atan2(sim.f.y, sim.f.x)) < .02f);
			}
	}
	for (unsigned fault = 0; fault < 12; ++fault) {
		PlaneAim::Hold hold;
		Pilot pilot{.3f, .4f};
		PlaneDynamics::State state;
		state.grounded = false;
		state.throttle = 1;
		Input input;
		input.powered = true;
		input.velocity.x = 60;
		PlaneNavigation::Flight flight{100, 0, 0, 100, false};
		PlaneAim::Controls(hold, pilot, true, false, false);
		assert(PlaneAim::Advance(hold, kHandlingBalanced, PlaneSpec::kSmallPlane, state, input, flight, true, .016f));
		if (fault == 0) input.crashed = true;
		if (fault == 1) input.powered = false;
		if (fault == 2) input.velocity.x = 1;
		if (fault == 3) input.wing[0] = .1f;
		if (fault == 4) input.engine[0] = .1f;
		if (fault == 5) flight.clearance = -1;
		if (fault == 6) flight.contact = true;
		if (fault == 7) input.bank = 1;
		if (fault == 8) input.ceiling = true;
		if (fault == 9) PlaneAim::Controls(hold, pilot, true, true, false);
		assert(!PlaneAim::Advance(hold, fault == 10 ? kHandlingSim : kHandlingBalanced, PlaneSpec::kSmallPlane, state, input, flight, fault != 11, .016f));
		assert(!hold.course.active && hold.blocked);
		PlaneAim::Controls(hold, pilot, false, false, false);
		assert(!hold.held && !hold.blocked && pilot.pitch == .3f);
	}
	for (int hz : {30, 60, 144}) {
		PlaneAimView::State view;
		float yaw = 2, pitch = 1;
		assert(!PlaneAimView::Advance(view, true, false, 1.0f / hz, yaw, pitch));
		assert(yaw == 2 && pitch == 1);
		float previous = std::hypot(yaw, pitch);
		for (int i = 0; i < 5 * hz; ++i) {
			PlaneAimView::Advance(view, false, false, 1.0f / hz, yaw, pitch);
			float angle = std::hypot(yaw, pitch);
			assert(angle <= previous && previous - angle <= 120 * LookRecentrePolicy::kDegrees / hz + .00001f);
			previous = angle;
		}
		assert(yaw == 0 && pitch == 0 && !view.returning);
		yaw = -2;
		PlaneAimView::Advance(view, true, false, .016f, yaw, pitch);
		PlaneAimView::Advance(view, false, false, .016f, yaw, pitch);
		float saved = yaw;
		assert(!PlaneAimView::Advance(view, true, false, .016f, yaw, pitch));
		assert(yaw == saved && !view.returning);
	}
	puts("PASS aim arcs, 24 steady-flight simulations, authority loss, manual takeover, smooth view handoff");
}
