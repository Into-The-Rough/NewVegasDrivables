#include "BodyHeaveRuntime.h"
#include <cmath>
namespace Drivables::BodyHeaveRuntime
{
	Diagnostics diagnostics;
	void Advance(State& state, const Config& c, const Support& support, Landing landing, float dt)
	{
		//supported motion filters the moving spring datum instead of transmitting its
		//one-frame velocity into the chassis; partial support and flight retain the carrier
		if (c.rigidDeck) {
			//thin rider platforms follow the character controller; car heave amplifies axle misses
			state.bodyOff = 0;
			state.fVertVel2 = 0;
			state.fVertAcc = 0;
			state.iStuck = false;
			diagnostics.target = 0;
		}
		else {
			float xgrav = (support.airborne && state.fVertVel2 > 0) ? -40.0f : -15.0f;
			float fnet = (support.force[0] + support.force[1] + support.force[2] + support.force[3]) * 0.25f + c.mass * xgrav;
			float comboF = (support.penetration[0] + support.penetration[1]) * 0.5f;
			float comboR = (support.penetration[2] + support.penetration[3]) * 0.5f;
			float maxOf = comboF > comboR ? comboF : comboR;
			float plusMax = support.penetration[0];
			for (int w = 1; w < 4; w++) if (support.penetration[w] > plusMax) plusMax = support.penetration[w];
			if (plusMax > diagnostics.penetrationMax) diagnostics.penetrationMax = plusMax;
			if (fabsf(state.fVertVel2) > 9.0f && maxOf > 0) state.iStuck = true;
			else if (maxOf <= 0 && state.iStuck) state.iStuck = false;
			bool hardContact = fabsf(support.incline) > 0.1396f || fabsf(state.fVertVel2) > 9.0f || state.iStuck;
			float liftFloor = hardContact ? maxOf
				: (support.penetration[0] + support.penetration[1] + support.penetration[2] + support.penetration[3]) * 0.25f;
			if (hardContact && liftFloor > 0) {
				//probe penetration is actor-relative; accumulating it cannot close this rig-only loop
				for (int w = 0; w < 4; w++) {
					float mn = (w < 2 ? c.restLenF - c.travelF : c.restLenR - c.travelR);
					if (support.effectiveLength[w] <= mn) support.effectiveLength[w] = mn + 6.0f;
				}
			}
			bool fullSupport = support.grounded[0] && support.grounded[1]
				&& support.grounded[2] && support.grounded[3] && liftFloor <= 0;
			if (support.airborne) {
				float priorVelocity = state.fVertVel2;
				state.fVertVel2 *= expf(-1.8f * dt);
				state.fVertAcc = dt > 0 ? (state.fVertVel2 - priorVelocity) / dt : 0;
				state.bodyOff += state.fVertVel2 * 70.0f * dt;
			}
			else if (fullSupport) {
				float stiffness = c.stiffF * 2.0f + c.stiffR * 2.0f;
				float springDatum = c.stiffF
					* ((c.restLenF - support.length[0]) + (c.restLenF - support.length[1]))
					+ c.stiffR
					* ((c.restLenR - support.length[2]) + (c.restLenR - support.length[3]));
				float target = stiffness > 1.0f
					? (springDatum - c.mass * 60.0f) / stiffness : state.bodyOff;
				if (target > 45.0f) target = 45.0f;
				else if (target < -30.0f) target = -30.0f;
				float averageStiffness = stiffness * 0.25f;
				float omega = sqrtf(70.0f * averageStiffness / c.mass);
				if (omega < 8.0f) omega = 8.0f;
				else if (omega > 16.0f) omega = 16.0f;
				float velocity = state.fVertVel2 * 70.0f;
				float priorVelocity = velocity;
				float error = state.bodyOff - target;
				float shape = velocity + omega * error;
				float decay = expf(-omega * dt);
				state.bodyOff = target + (error + shape * dt) * decay;
				velocity = (velocity - omega * shape * dt) * decay;
				state.fVertVel2 = velocity / 70.0f;
				state.fVertAcc = dt > 0 ? (velocity - priorVelocity) / (70.0f * dt) : 0;
				diagnostics.target = target;
				diagnostics.settled++;
			}
			else {
				state.fVertAcc = fnet / c.mass;
				state.fVertVel2 += state.fVertAcc * dt;
				if (landing.reboundTime <= 0 && (landing.candidate || landing.captureTime > 0))
					state.fVertVel2 *= expf(-8.0f * dt);
				state.bodyOff += state.fVertVel2 * 70.0f * dt;
			}
			if (liftFloor > 0 && state.bodyOff < liftFloor) {
				state.bodyOff = liftFloor;
				if (state.fVertVel2 < 0) state.fVertVel2 = 0;
				if (state.fVertAcc < 0) state.fVertAcc = 0;
				diagnostics.constraints++;
			}
			if (state.bodyOff > 45.0f) { state.bodyOff = 45.0f; if (state.fVertVel2 > 0) state.fVertVel2 = 0; }
			else if (state.bodyOff < -30.0f) { state.bodyOff = -30.0f; if (state.fVertVel2 < 0) state.fVertVel2 = 0; }
		}

	}
}
