#include "SteeringRuntime.h"
#include "RoadWetness.h"
#include "../dynamics/FlatTyre.h"
#include "../dynamics/MotorcycleDab.h"
#include "../dynamics/RaceCycle.h"

namespace Drivables
{
	float Approach(float current, float target, float rate, float dt);
}

namespace Drivables::SteeringRuntime
{
	Frame Advance(State& state, const Config& c, Motion motion,
		Request request, Support support)
	{
		float dt = request.dt, steerInput = request.steering;
		float response = request.response > 0.05f ? request.response : 0.05f;
		if (c.motorcycle || c.balanceSteering)
			steerInput = DrivingDynamics::Clamp((steerInput + request.pull) * response + request.wobble, -1.0f, 1.0f);
		float throttle = request.throttle, handbrake = request.handbrake;
		float velX = motion.forward, velY = motion.left;
		float headingVel = DrivingDynamics::SteeringReferenceSpeed(velX, velY);
		float wheelbase = (c.dynamicsFrontDistance + c.dynamicsRearDistance) / 70.0f;
		float gripScale = DrivingDynamics::Clamp(c.lateralGripScale, 0.5f, 1.5f) * RoadWetness::SteeringGrip(UsesTyreContact(c));
		DrivingDynamics::SteeringEnvelope steeringEnvelope =
			DrivingDynamics::ResolveSteeringEnvelope(headingVel,
				c.steerLateralG * gripScale, c.steerHighSpeedG * gripScale,
				c.steerBlendStart, c.steerBlendEnd, c.steerHighSpeedRate);
		steeringEnvelope.lateralG = FlatTyre::SteeringLimit(steeringEnvelope.lateralG, request.flatAxleGrip);
		if (c.motorcycle) steeringEnvelope.lateralG *= MotorcycleDab::GripScale(c.dabGrip, request.legOut);
		state.steerEnvelopeG = steeringEnvelope.lateralG;
		steeringEnvelope.inputRateScale *= response;
		float steerMaxAngle = DrivingDynamics::SpeedSensitiveSteeringLimit(headingVel,
			wheelbase, steeringEnvelope.lateralG, c.steerMax, c.steerMin);
		bool balanceSteering = c.motorcycle || c.balanceSteering;
		DrivingDynamics::StabilityInput stabilityInput;
		stabilityInput.dt = dt;
		stabilityInput.forward = velX;
		stabilityInput.left = velY;
		stabilityInput.yawRate = -motion.headingRate;
		stabilityInput.steering = balanceSteering
			? motion.frontSteer
			: -steerInput * steerMaxAngle * 0.0174532925f;
		stabilityInput.playerSteering = -steerInput;
		stabilityInput.wheelbase = wheelbase;
		stabilityInput.throttle = fabsf(throttle);
		stabilityInput.handbrake = handbrake;
		stabilityInput.singleTrack = c.bicycle != 0;
		float stabilitySupport = support.amount[0] < support.amount[2]
			? support.amount[0] : support.amount[2];
		if (!stabilityInput.singleTrack) {
			if (support.amount[1] < stabilitySupport) stabilitySupport = support.amount[1];
			if (support.amount[3] < stabilitySupport) stabilitySupport = support.amount[3];
		}
		stabilityInput.grounded = support.grounded[0] && support.grounded[2]
			&& (stabilityInput.singleTrack || (support.grounded[1] && support.grounded[3]))
			&& stabilitySupport >= 0.65f;
		stabilityInput.inhibited = request.inhibited;
		bool differentialMode = c.differentialSteering && !c.bicycle && !c.motorcycle;
		if (differentialMode)
			state.stability = DrivingDynamics::StabilityState();
		else
			DrivingDynamics::UpdateStabilityController(state.stability,
				DrivingDynamics::ResolveStabilityPreset(request.handlingPreset), stabilityInput);
		float solverSteerInput = DrivingDynamics::Clamp(-steerInput
			+ (balanceSteering ? 0 : state.stability.steeringAssist), -1.0f, 1.0f);
		steerInput = -solverSteerInput;
		float steer = 0;
		float differentialCommand = 0;
		float rackInputRate = c.rackInputRate * steeringEnvelope.inputRateScale;
		float motorcycleRiderCommand = 0;
		if (c.deckPropulsion && c.balanceSteering) {
			state.motorcycleIntent = state.motorcycleControl = steerInput;
			motorcycleRiderCommand = -steerInput;
			steer = -motion.frontSteer;
			state.fSteerDeg = steer * 57.2957795f;
		} else if (balanceSteering) {
			DrivingDynamics::MotorcycleControlPreset riderPreset =
				DrivingDynamics::ResolveMotorcycleControlPreset(request.handlingPreset, c.motorcycle != 0);
			if (request.plannedBicycle && c.bicycle && !c.motorcycle) {
				DrivingDynamics::State raceMotion;
				raceMotion.forward=velX; raceMotion.left=velY; raceMotion.yawRate=-motion.headingRate;
				DrivingDynamics::Parameters steeringParams;
				steeringParams.balanceSteering=true;
				steeringParams.frontDistance=EffectiveDynamicsFrontDistance(c)/70;
				steeringParams.rearDistance=EffectiveDynamicsRearDistance(c)/70;
				steeringParams.motorcycleBalanceSpeed=c.balanceSpeed;
				steeringParams.motorcycleBalanceFloor=c.balanceFloor;
				steerInput=-RaceCycle::SteeringIntent(raceMotion,steeringParams,
					-steerInput*steerMaxAngle*0.0174532925f,steeringEnvelope.lateralG,
					stabilityInput.grounded,riderPreset);
			}
			state.motorcycleIntent = DrivingDynamics::Clamp(steerInput, -1.0f, 1.0f);
			riderPreset.lowSpeedSteerDegrees = MotorcycleDab::CrawlLock(
				riderPreset.lowSpeedSteerDegrees, c.steerMax, request.footDown);
			state.motorcycleControl = DrivingDynamics::ShapeMotorcycleRiderIntent(
				state.motorcycleIntent, riderPreset);
			steer = DrivingDynamics::MotorcycleLowSpeedSteering(
				state.motorcycleIntent, riderPreset);
			state.fSteerDeg = steer * 57.2957795f;
			motorcycleRiderCommand = -state.motorcycleControl;
		} else if (differentialMode) {
			differentialCommand = DrivingDynamics::Clamp(solverSteerInput - request.pull, -1.0f, 1.0f) * response;
			if (!request.analogue)
				state.fSteerDeg = DrivingDynamics::AdvanceDigitalSteering(state.fSteerDeg,
					steerInput, c.rackInputRate, c.rackCenterRate, dt, c.steerMax);
			else
				state.fSteerDeg = Approach(state.fSteerDeg, steerInput * c.steerMax, 12.0f, dt);
			if (state.fSteerDeg > c.steerMax) state.fSteerDeg = c.steerMax;
			else if (state.fSteerDeg < -c.steerMax) state.fSteerDeg = -c.steerMax;
			state.steerCapDeg = state.steerBaseCap = c.steerMax;
			state.steerAlignAngle = 0;
		} else {
			float stabilityLimit = steerMaxAngle
				+ state.stability.steeringLimit * 57.2957795f;
			if (stabilityLimit > c.steerMax) stabilityLimit = c.steerMax;
			if (stabilityLimit > steerMaxAngle) steerMaxAngle = stabilityLimit;
			//the speed limiter caps how much turn the driver can ask for, but a
			//correction that points the front wheels down their own velocity asks for
			//no grip at all, it buys grip back. catching a slide needs about twice the
			//lock the limiter allows at speed, and the esc only opens it up past 13
			//degrees of sideslip, so without this a slide is simply uncatchable.
			//self limiting: alignAngle only exceeds the cap once the car is sideways,
			//and steering further into a corner is never the correcting direction
			float capHigh = steerMaxAngle, capLow = -steerMaxAngle;
			state.steerBaseCap = steerMaxAngle;
			state.steerAlignAngle = 0;
			if (state.stability.counterSteering) {
				float ref = fabsf(velX) > 1.0f ? fabsf(velX) : 1.0f;
				float frontLeft = velY - motion.headingRate * (c.dynamicsFrontDistance / 70.0f);
				//StepPatchDynamics negates, so the rack sign is the wheel angle flipped
				float align = -atan2f(frontLeft, ref) * 57.2957795f;
				if (align > c.steerMax) align = c.steerMax;
				else if (align < -c.steerMax) align = -c.steerMax;
				state.steerAlignAngle = fabsf(align);
				//one sided. the rack angle that zeroes front slip shares the sign of
				//the sideslip, and at that angle the front makes no lateral force at
				//all, so opening this side can never buy more cornering than the tyre
				//already has. the other side keeps the speed limit or the allowance
				//would just be extra lock to turn in harder with
				if (align > capHigh) capHigh = align;
				else if (align < capLow) capLow = align;
			}
			steeringEnvelope.inputRateScale *= state.stability.steeringRate;
			rackInputRate = c.rackInputRate * steeringEnvelope.inputRateScale;
			if (!request.analogue)
				state.fSteerDeg = DrivingDynamics::AdvanceDigitalSteering(state.fSteerDeg,
					steerInput, rackInputRate, c.rackCenterRate, dt, steerInput >= 0 ? capHigh : -capLow);
			if (request.analogue)
				state.fSteerDeg = Approach(state.fSteerDeg,
					steerInput * (steerInput >= 0 ? capHigh : -capLow),
					12.0f * state.stability.steeringRate * response, dt);
			if (state.fSteerDeg > capHigh) state.fSteerDeg = capHigh;
			else if (state.fSteerDeg < capLow) state.fSteerDeg = capLow;
			//a held key already asks the rack for its whole lock, so the pull rides on the wheel angle
			float pulled = state.fSteerDeg + request.pull * (request.pull >= 0 ? capHigh : -capLow);
			steer = DrivingDynamics::Clamp(pulled, capLow, capHigh) * 0.01745329f;
			if (steer > 1.0f) steer = 1.0f;
			else if (steer < -1.0f) steer = -1.0f;
			state.steerCapDeg = state.fSteerDeg >= 0 ? capHigh : -capLow;
		}

		return { steerInput, steer, differentialCommand, motorcycleRiderCommand,
			headingVel, wheelbase, steerMaxAngle, rackInputRate, steeringEnvelope };
	}
}
