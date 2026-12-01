#include "PlanarMotionRuntime.h"
#include "../dynamics/HoverBikePolish.h"
#include "../dynamics/HoverBikeHandling.h"

namespace Drivables
{
	bool HkActive();
	void HkApplyDriveDeltas(float newFwd, float newLeft, float newYaw,
		float seedFwd, float seedLeft, float seedYaw, float headingDelta);
}

namespace Drivables::PlanarMotionRuntime
{
	Motion Advance(State& state, DrivingDynamics::State& dynamics,
		HopperDynamics::State& hopper, HoverDynamics::State& hover,
		const Config& c, Motion seed, Motion body, Command command)
	{
		float velX = seed.forward, velY = seed.left;
		float bodyForward = body.forward, bodyLeft = body.left;
		float dt = command.dt, throttle = command.throttle;
		float serviceBrake = command.brake, handbrake = command.handbrake;
		float steer = command.steering, wheelbase = command.wheelbase;
		bool boost = command.boost, dynamicsOk = command.valid;
		float seedYaw = -state.fSpeedAlpha;
		//havok supplies the predicted parking gravity after the tyre impulse
		if (dynamicsOk && !c.hopper && !c.hoverBike && !command.flightAuthority)
			HkApplyDriveDeltas(bodyForward - dynamics.externalForward, bodyLeft - dynamics.externalLeft, dynamics.yawRate,
				velX, velY, seedYaw, dynamics.headingDelta);
		if (dynamicsOk) {
			state.fSpeedAlpha = -dynamics.yawRate;
			if (!HkActive() && !c.hopper && !c.hoverBike)
				state.fAlpha -= dynamics.headingDelta;
			state.lastTireFx = dynamics.contactAccelerationLong;
			state.lastTireFy = dynamics.contactAccelerationLat;
		}
		else {
			state.fAlpha += state.fSpeedAlpha * dt;
			state.lastTireFx = state.lastTireFy = 0;
		}
		if (c.hopper && !command.rollover) {
			HopperDynamics::Locomotion hop = {hopper.kick, hopper.touchdown, hopper.contact,
				c.hopLaunchGain, c.hopGroundFriction, c.hopTouchdownGrip};
			hopper.kick = hopper.touchdown = false;
			HopperDynamics::PlanarMotion motion = HopperDynamics::AdvancePlanar(
				hopper, velX, velY, throttle, serviceBrake, handbrake, steer, dt,
				c.topSpeed / 70.0f, c.reverseMax / 70.0f, c.maxForceX,
				c.maxForceY, wheelbase, c.hopYawRate, c.hopYawAccel, &hop);
			bodyForward = motion.forward;
			bodyLeft = motion.left;
			//a small air authority turns the next bounce without ground contact
			if (command.airborne) motion.headingDelta += steer * 1.7f * dt;
			if (!HkActive()) state.fAlpha += motion.headingDelta;
			state.fSpeedAlpha = -motion.yawRate;
			dynamics.forward = bodyForward;
			dynamics.left = bodyLeft;
			dynamics.yawRate = motion.yawRate;
			dynamics.headingDelta = -motion.headingDelta;
			if (dt > 0) {
				dynamics.accelerationLong = (bodyForward - velX) / dt;
				dynamics.accelerationLat = (bodyLeft - velY) / dt;
			}
		}
		else if (c.hopper)
			hopper.yawRate = 0;
		if (c.hoverBike && !command.rollover) {
			float station = HoverDynamics::Clamp(command.station, 0, 1.0f);
			float authority = 1.0f - station * (1.0f - c.tractorBeamHoldAuthority);
			float holdThrottle = throttle * authority, holdSteer = steer * authority;
			float holdRiderSteering = command.riderSteering * authority;
			float holdBrake = std::fabs(holdThrottle) < 0.05f ? (std::max)(serviceBrake, station) : serviceBrake;
			float lateralDamping = c.hoverLateralDamping * (1.0f + 3.0f * station);
			float ratio = HoverBikePolish::BoostRatio(c.power, c.boostPower,
				boost && BoostsInFlight(c), c.boostRatioCap);
			float acceleration = HoverBikePolish::Acceleration(c.maxForceX, ratio);
			float target = holdThrottle >= 0 ? holdThrottle * c.topSpeed / 70.0f * ratio
				: holdThrottle * c.reverseMax / 70.0f;
			if (UsesHoverBikeThrusters(c) && holdBrake <= .01f && handbrake <= .01f
				&& velX * target >= 0 && std::fabs(target) > std::fabs(velX))
				acceleration = HoverBikeHandling::StepAcceleration(velX, c.maxForceX, ratio,
					HoverDynamics::Clamp(dt, 0, .05f));
			HoverDynamics::PlanarMotion motion = UsesHoverBikeThrusters(c)
				&& c.hoverRigidFlight && command.flightAuthority
				? HoverBikeHandling::AdvancePlanar(hover, velX, velY, holdThrottle,
					(std::max)(holdBrake, handbrake), holdRiderSteering, dt,
					{c.topSpeed / 70.0f, c.reverseMax / 70.0f, c.maxForceX,
						lateralDamping, c.hoverYawRateLow, c.hoverYawRateHigh,
						c.hoverYawFadeSpeed, c.hoverYawResponse, ratio})
				: HoverDynamics::AdvancePlanar(
				hover, velX, velY, holdThrottle, holdBrake, handbrake, holdSteer, dt,
				c.topSpeed / 70.0f * ratio, c.reverseMax / 70.0f,
				acceleration,
				lateralDamping, c.hoverYawRateLow, c.hoverYawRateHigh,
				c.hoverYawFadeSpeed, c.hoverYawResponse, c.hoverRigidFlight ? 1.0f : 0.28f);
			bodyForward = motion.forward;
			bodyLeft = motion.left;
			if (!HkActive()) state.fAlpha += motion.headingDelta;
			state.fSpeedAlpha = -motion.yawRate;
			dynamics.forward = bodyForward;
			dynamics.left = bodyLeft;
			dynamics.yawRate = motion.yawRate;
			dynamics.headingDelta = -motion.headingDelta;
			dynamics.accelerationLong = motion.accelerationLong;
			dynamics.accelerationLat = motion.accelerationLat;
			dynamics.contactAccelerationLong = motion.accelerationLong;
			dynamics.contactAccelerationLat = motion.accelerationLat;
			dynamics.loadAccelLong = motion.accelerationLong;
			dynamics.loadAccelLat = motion.accelerationLat;
			state.lastTireFx = motion.accelerationLong;
			state.lastTireFy = motion.accelerationLat;
		}
		else if (c.hoverBike)
			hover.yawRate = 0;
		if (dynamicsOk && HkActive() && (c.hopper || c.hoverBike)
			&& !command.flightAuthority)
			HkApplyDriveDeltas(bodyForward, bodyLeft, dynamics.yawRate,
				velX, velY, seedYaw, dynamics.headingDelta);
		return { bodyForward, bodyLeft };
	}
	Heading Publish(State& state, DrivingDynamics::State& dynamics, Motion body, float dt, Tumble tumble)
	{
		while (state.fAlpha > 6.2831853f) state.fAlpha -= 6.2831853f;
		while (state.fAlpha < 0) state.fAlpha += 6.2831853f;
		float sine = sinf(state.fAlpha), cosine = cosf(state.fAlpha);
		state.fvWX = sine * body.forward - cosine * body.left;
		state.fvWY = cosine * body.forward + sine * body.left;
		if (tumble.active) {
			//contact friction owns the grounded response; this is the remaining tumble drag
			float slide = powf(tumble.grounded ? 0.85f : 0.92f, dt);
			state.fvWX *= slide;
			state.fvWY *= slide;
			if (tumble.recovering) {
				state.fSpeedAlpha *= powf(0.08f, dt);
				dynamics.yawRate = -state.fSpeedAlpha;
			}
		}
		return { sine, cosine };
	}

}
