//phase 0: does the saturation cliff cost the car its ability to self correct?
//moment arm in a steady corner is meant to be near zero, so the quantity that
//matters is yaw stiffness N_beta = dMz/dbeta. positive is stabilising here: a nose
//left of the velocity vector gets a moment that rotates it back.
//
//N_beta is a partial derivative of the force field, so it needs no equilibrium.
//sweeping sideslip directly avoids settling, which an oversteering car cannot do
//open loop past the limit anyway.
#include "../dynamics/DynamicsCore.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>

using namespace DrivingDynamics;

static Parameters Buggy()
{
	Parameters p;
	p.mass = 1200.0f;
	p.frontDistance = 127.75f / 70.0f;
	p.rearDistance = 80.0f / 70.0f;
	p.halfTrack = 73.0f / 70.0f;
	p.cgHeight = 42.0f / 70.0f;
	p.inertiaScale = 1.45f;
	p.loadSensitivity = 0.82f;
	p.lateralGripScale = 0.93f;
	p.cornerStiffnessF = 46300.0f;
	p.cornerStiffnessR = 66900.0f;
	p.friction = 1.265f;
	p.wheelRadiusF = 35.216f / 70.0f;
	p.wheelRadiusR = 36.848f / 70.0f;
	return p;
}

static void SetSupport(FrameInput& input)
{
	for (int w = 0; w < kPatchCount; w++) {
		input.hit[w] = true;
		input.supported[w] = true;
		input.support[w] = 1.0f;
		input.freeRolling[w] = true;
		input.longitudinalEnabled[w] = false;
	}
}

struct Probe
{
	float latG, util, mz, fyF, fyR, slipF, slipR;
};

//hold the state fixed, let the tyre relaxation settle, read the force field
static Probe Evaluate(const Parameters& p, float speed, float beta, float yawRate,
	float steer, float loadLat, float frontMuScale = 1.0f)
{
	State state;
	Reset(state, p);
	state.forward = speed * std::cos(beta);
	state.left = speed * std::sin(beta);
	state.yawRate = yawRate;
	FrameInput input;
	input.prescribedLongitudinal = true;
	input.integrate = false;			//velocities stay put, only the forces respond
	SetSupport(input);
	input.dt = 1.0f / 60.0f;
	input.steering = steer;
	input.loadTargetLong = 0;
	input.loadTargetLat = loadLat;
	for (int w = 0; w < kPatchCount; w++)
		input.surfaceFriction[w] = p.friction * (w < 2 ? frontMuScale : 1.0f);
	for (int i = 0; i < 600; i++) StepFrame(state, p, input);
	Probe r;
	float load = 0;
	r.util = 0;
	for (int w = 0; w < kPatchCount; w++) {
		load += state.patch[w].normalLoad;
		if (state.patch[w].utilization > r.util) r.util = state.patch[w].utilization;
	}
	r.latG = load > 1.0f ? std::fabs(state.sumLeft) / load : 0;
	r.mz = state.yawMoment;
	r.fyF = state.patch[0].forceLat + state.patch[1].forceLat;
	r.fyR = state.patch[2].forceLat + state.patch[3].forceLat;
	r.slipF = (state.patch[0].slipAngle + state.patch[1].slipAngle) * 0.5f * 57.2957795f;
	r.slipR = (state.patch[2].slipAngle + state.patch[3].slipAngle) * 0.5f * 57.2957795f;
	return r;
}

int main()
{
	Parameters p = Buggy();
	const float speed = 18.0f;
	const float L = p.frontDistance + p.rearDistance;
	printf("buggy, %.0f m/s, gripScale %.2f, loadSens %.2f, a %.3f b %.3f\n",
		speed, p.lateralGripScale, p.loadSensitivity, p.frontDistance, p.rearDistance);
	printf("analytic linear N_beta = 2(b.Cr - a.Cf) = %.0f Nm/rad\n\n",
		2.0f * (p.rearDistance * p.cornerStiffnessR - p.frontDistance * p.cornerStiffnessF));

	//two sweeps. the first isolates directional stiffness with no yaw rate, which
	//forces both axles to the same slip angle. the second adds the yaw rate a real
	//corner of that severity would carry, which separates the axles by (a+b)r/v
	for (int mode = 0; mode < 2; mode++) {
		printf("%s\n", mode == 0
			? "pure sideslip, no yaw rate (both axles at the same slip angle)"
			: "\nwith a fixed 0.40 rad/s yaw rate, the value the logs show in a"
			  " real corner,\nwhich separates the axles by (a+b)r/v = 3.8 deg");
		printf("  beta   latG   util   slipF  slipR   Fyf/Fyr   N_beta(Nm/rad)  vs linear\n");
		float reference = 0;
		for (float bdeg = 1.0f; bdeg <= 20.0f; bdeg += (bdeg < 8.0f ? 1.0f : 2.0f)) {
			float beta = bdeg / 57.2957795f;
			float d = 0.15f / speed;	//central difference on beta
			//yaw rate for the lateral g this state is making, r = a_lat / v
			float yaw = mode == 1 ? 0.40f : 0.0f;
			float steer = 0, loadLat = 0;
			if (mode == 1) {
				Probe s0 = Evaluate(p, speed, beta, yaw, 0, 0);
				loadLat = s0.latG * 9.81f;
			}
			Probe c = Evaluate(p, speed, beta, yaw, steer, loadLat);
			Probe hi = Evaluate(p, speed, beta + d, yaw, steer, loadLat);
			Probe lo = Evaluate(p, speed, beta - d, yaw, steer, loadLat);
			float nbeta = (hi.mz - lo.mz) / (2.0f * d);
			if (bdeg == 1.0f) reference = nbeta;
			float ratio = std::fabs(c.fyR) > 1.0f ? c.fyF / c.fyR : 0;
			printf("  %4.1f  %.2fg  %.2f   %5.1f  %5.1f   %6.3f   %+12.0f    %5.1f%%%s\n",
				bdeg, c.latG, c.util, c.slipF, c.slipR, ratio, nbeta,
				reference != 0 ? 100.0f * nbeta / reference : 0,
				c.util > 0.995f ? "  SATURATED" : "");
		}
	}

	//lever test: does breaking the front/rear capacity lock restore any stiffness,
	//or does it only shift the moment while leaving the force blind to slip?
	printf("\nlever: front mu scaled, measured deep in the slide, yaw rate 0.40\n");
	printf("  beta  frontMu   latG   Fyf/Fyr   arm(m)   N_beta   vs sub-limit(+74397)\n");
	for (float bdeg : { 8.0f, 14.0f, 20.0f }) {
		for (float mu : { 1.0f, 0.8f, 0.6f }) {
			float beta = bdeg / 57.2957795f;
			float d = 0.15f / speed;
			Probe s0 = Evaluate(p, speed, beta, 0.40f, 0, 0, mu);
			float ll = s0.latG * 9.81f;
			Probe c = Evaluate(p, speed, beta, 0.40f, 0, ll, mu);
			Probe hi = Evaluate(p, speed, beta + d, 0.40f, 0, ll, mu);
			Probe lo = Evaluate(p, speed, beta - d, 0.40f, 0, ll, mu);
			float nb = (hi.mz - lo.mz) / (2.0f * d);
			float tot = std::fabs(c.fyF) + std::fabs(c.fyR);
			printf("  %4.1f   %.2f     %.2fg   %6.3f   %6.3f  %+8.0f   %5.1f%%\n",
				bdeg, mu, c.latG, std::fabs(c.fyR) > 1.0f ? c.fyF / c.fyR : 0,
				tot > 1.0f ? std::fabs(c.mz) / tot : 0, nb, 100.0f * nb / 74397.0f);
		}
	}

	//a fully sliding car has force proportional to load at every patch, and the
	//load moments about the cg sum to zero by definition, so zero yaw moment is
	//correct physics rather than a defect. real recovery comes from counter-steer
	//pointing the front wheels down the velocity vector to buy the front grip back
	printf("\ncounter-steer out of a 15 deg slide, yaw rate 0.40\n");
	printf("  steer   slipF   slipR      Fyf       Fyr     Mz(Nm)   arm(m)\n");
	{
		float beta = 15.0f / 57.2957795f;
		for (float sdeg = 0; sdeg <= 25.0f; sdeg += 5.0f) {
			float steer = sdeg / 57.2957795f;
			Probe s0 = Evaluate(p, speed, beta, 0.40f, steer, 0);
			Probe c = Evaluate(p, speed, beta, 0.40f, steer, s0.latG * 9.81f);
			//utilisation per axle needs a re-probe, reuse the force split instead
			float tot = std::fabs(c.fyF) + std::fabs(c.fyR);
			printf("  %5.1f   %5.1f   %5.1f    %7.0fN  %7.0fN  %+8.0f  %6.3f\n",
				sdeg, c.slipF, c.slipR, c.fyF, c.fyR, c.mz,
				tot > 1.0f ? std::fabs(c.mz) / tot : 0);
		}
	}

	printf("\n  b/a = %.3f is the force ratio that gives exactly zero yaw moment\n",
		p.rearDistance / p.frontDistance);
	printf("  N_beta > 0 stabilising, < 0 oversteering, ~0 means sideslip neither\n");
	printf("  grows nor decays and a slide simply persists\n");
	return 0;
}
