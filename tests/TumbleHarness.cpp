#include "../dynamics/TumbleCore.h"

#include <cmath>
#include <cstdio>

using namespace DrivingDynamics;

namespace
{
	//coarse box hull, the real vehicles ship denser point sets but the contact maths only ever
	//looks at the deepest point
	const SupportPoint kBox[] = {
		{ 200.0f, -90.0f, 0.0f }, { 200.0f, 90.0f, 0.0f },
		{ -200.0f, -90.0f, 0.0f }, { -200.0f, 90.0f, 0.0f },
		{ 200.0f, -90.0f, 150.0f }, { 200.0f, 90.0f, 150.0f },
		{ -200.0f, -90.0f, 150.0f }, { -200.0f, 90.0f, 150.0f },
	};
	const int kBoxCount = sizeof(kBox) / sizeof(kBox[0]);

	void Rotation(float pitchDeg, float rollDeg, float yawDeg, float* m)
	{
		const float d = 0.0174532925f;
		float cp = std::cos(pitchDeg * d), sp = std::sin(pitchDeg * d);
		float cr = std::cos(rollDeg * d), sr = std::sin(rollDeg * d);
		float cy = std::cos(yawDeg * d), sy = std::sin(yawDeg * d);
		//yaw * pitch * roll
		m[0] = cy * cp;
		m[1] = cy * sp * sr - sy * cr;
		m[2] = cy * sp * cr + sy * sr;
		m[3] = sy * cp;
		m[4] = sy * sp * sr + cy * cr;
		m[5] = sy * sp * cr - cy * sr;
		m[6] = -sp;
		m[7] = cp * sr;
		m[8] = cp * cr;
	}

	SupportPose PoseAt(const TumbleAttitude& a, float z, float groundZ, float slopeX, float slopeY)
	{
		SupportPose pose;
		Rotation(a.pitch, a.roll, a.yaw, pose.rotation);
		pose.scale = 1.0f;
		pose.worldX = 0;
		pose.worldY = 0;
		pose.worldZ = z;
		pose.vehicleX = 0;
		pose.vehicleY = 0;
		pose.groundZ = groundZ;
		pose.groundSlopeX = slopeX;
		pose.groundSlopeY = slopeY;
		return pose;
	}

	struct SimResult
	{
		float seconds = 0;
		float peakEnergy = 0;
		float finalEnergy = 0;
		float maxPenetration = 0;
		float rollTravel = 0;
		float restRoll = 0;
		float slideDistance = 0;
		float finalSpeed = 0;
		float restPitch = 0;
		float restYawRate = 0;
		bool settled = false;
		bool finite = true;
	};

	//minimal rigid body: gravity, one contact per step, free rotation between contacts
	SimResult Simulate(TumbleAttitude a, float velX, float velZ, float limitSeconds,
		float slopeX = 0, float slopeY = 0)
	{
		SimResult r;
		float z = 200.0f;
		float vx = velX, vy = 0, vz = velZ;
		float travelled = 0;
		float rest = 0;
		float startRoll = a.roll;
		const float dt = 1.0f / 60.0f;
		for (float t = 0; t < limitSeconds; t += dt) {
			vz -= 900.0f * dt;
			z += vz * dt;
			SupportPose pose = PoseAt(a, z, 0, slopeX, slopeY);
			TumbleContact contacts[8];
			int hits = ResolveTumbleContacts(kBox, kBoxCount, pose, contacts, 8);
			float push = 0;
			for (int i = 0; i < hits; i++) {
				if (contacts[i].penetration > r.maxPenetration)
					r.maxPenetration = contacts[i].penetration;
				TumbleContactInput in;
				in.dt = dt;
				in.mass = 6000.0f;
				in.wheelbase = 3.6f;
				in.track = 1.8f;
				in.inertiaScale = 2.4f;
				in.velX = vx; in.velY = vy; in.velZ = vz;
				in.supportShare = 1.0f / (float)hits;
				TumbleResponse out = ResolveTumbleResponse(a, contacts[i], in);
				vx += out.velXDelta; vy += out.velYDelta; vz += out.velZDelta;
				a.pitchRate += out.pitchRateDelta;
				a.rollRate += out.rollRateDelta;
				a.yawRate += out.yawRateDelta;
				if (out.pushOut > push) push = out.pushOut;
			}
			z += push;
			if (hits > 0) {
				rest += dt;
				TumbleSettleToFace(a, dt, 1600.0f, 10.0f, 200.0f);
			}
			else rest = 0;
			travelled += std::sqrt(vx * vx + vy * vy) * dt;
			if (!AdvanceTumble(a, dt, 0.35f)) { r.finite = false; break; }
			float energy = TumbleEnergy(a);
			if (energy > r.peakEnergy) r.peakEnergy = energy;
			float speed = std::sqrt(vx * vx + vy * vy + vz * vz);
			if (TumbleSettled(a, speed, rest, 0.60f, 12.0f, 40.0f)) {
				r.settled = true;
				r.seconds = t;
				break;
			}
			if (!Finite(z) || !Finite(vx) || !Finite(vz)) { r.finite = false; break; }
		}
		r.finalEnergy = TumbleEnergy(a);
		r.slideDistance = travelled;
		r.finalSpeed = std::sqrt(vx * vx + vy * vy);
		r.restRoll = a.roll;
		r.restPitch = a.pitch;
		r.restYawRate = a.yawRate;
		r.rollTravel = std::fabs(a.roll - startRoll);
		if (!r.settled) r.seconds = limitSeconds;
		return r;
	}

	bool ContactGate()
	{
		TumbleAttitude flat;
		SupportPose high = PoseAt(flat, 60.0f, 0, 0, 0);
		TumbleContact clear = ResolveTumbleContact(kBox, kBoxCount, high);
		SupportPose sunk = PoseAt(flat, -25.0f, 0, 0, 0);
		TumbleContact deep = ResolveTumbleContact(kBox, kBoxCount, sunk);
		TumbleAttitude inverted; inverted.roll = 180.0f;
		SupportPose over = PoseAt(inverted, 40.0f, 0, 0, 0);
		TumbleContact roof = ResolveTumbleContact(kBox, kBoxCount, over);
		bool pass = !clear.valid && deep.valid && std::fabs(deep.penetration - 25.0f) < 0.5f
			&& roof.valid && roof.up > 100.0f;
		std::printf("contact        clear %u deep %.1f roofPoint up %.0f  %s\n",
			clear.valid ? 1u : 0u, deep.penetration, roof.up, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool SeparatingGate()
	{
		TumbleAttitude a; a.roll = 20.0f;
		SupportPose pose = PoseAt(a, -5.0f, 0, 0, 0);
		TumbleContact contact = ResolveTumbleContact(kBox, kBoxCount, pose);
		TumbleContactInput in;
		in.dt = 1.0f / 60.0f;
		in.velZ = 300.0f;	//moving up and away
		TumbleResponse out = ResolveTumbleResponse(a, contact, in);
		bool pass = contact.valid && out.valid && out.normalImpulse == 0
			&& out.pitchRateDelta == 0 && out.rollRateDelta == 0
			&& out.pushOut > 0;
		std::printf("separating     impulse %.2f eject %.1f  %s\n",
			out.normalImpulse, out.pushOut, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool CornerStrikeGate()
	{
		//a corner contact must produce pitch and yaw, not roll alone. This is the whole point of
		//the change, the old rollover path could only rotate about one axis.
		TumbleAttitude a; a.pitch = 22.0f; a.roll = 26.0f;
		SupportPose pose = PoseAt(a, -8.0f, 0, 0, 0);
		TumbleContact contact = ResolveTumbleContact(kBox, kBoxCount, pose);
		TumbleContactInput in;
		in.dt = 1.0f / 60.0f;
		in.mass = 6000.0f; in.wheelbase = 3.6f; in.track = 1.8f; in.inertiaScale = 2.4f;
		in.velX = 900.0f; in.velZ = -600.0f;
		TumbleResponse out = ResolveTumbleResponse(a, contact, in);
		bool pass = out.valid && std::fabs(out.pitchRateDelta) > 0.5f
			&& std::fabs(out.yawRateDelta) > 0.5f && std::fabs(out.rollRateDelta) > 0.5f;
		std::printf("corner strike  rate p %.1f r %.1f y %.1f  %s\n",
			out.pitchRateDelta, out.rollRateDelta, out.yawRateDelta, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool EnergyGate()
	{
		//rotational energy must never be higher at rest than at its peak
		SimResult r = Simulate({ 0, 15.0f, 0, 40.0f, 260.0f, 30.0f }, 800.0f, -400.0f, 20.0f);
		bool pass = r.finite && r.finalEnergy <= r.peakEnergy && r.finalEnergy < r.peakEnergy * 0.25f;
		std::printf("energy         peak %.0f final %.0f ratio %.3f  %s\n",
			r.peakEnergy, r.finalEnergy, r.peakEnergy > 0 ? r.finalEnergy / r.peakEnergy : 0.0f,
			pass ? "PASS" : "FAIL");
		return pass;
	}

	bool SettleGate()
	{
		bool pass = true;
		float worst = 0;
		for (int i = 0; i < 6; i++) {
			TumbleAttitude a;
			a.roll = 20.0f * i;
			a.pitch = 9.0f * i;
			a.rollRate = 200.0f + 90.0f * i;
			a.pitchRate = 40.0f - 14.0f * i;
			a.yawRate = 25.0f * i;
			SimResult r = Simulate(a, 600.0f - 60.0f * i, -300.0f, 30.0f);
			if (!r.settled || !r.finite) pass = false;
			if (r.seconds > worst) worst = r.seconds;
		}
		std::printf("settle         6 launches all came to rest, slowest %.1fs  %s\n",
			worst, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool EjectGate()
	{
		//penetration must never be left unresolved
		SimResult r = Simulate({ 0, 40.0f, 0, 60.0f, 300.0f, 80.0f }, 1200.0f, -900.0f, 20.0f);
		bool pass = r.finite && r.maxPenetration < 160.0f;
		std::printf("eject          deepest penetration %.1f  %s\n",
			r.maxPenetration, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool UnboundedGate()
	{
		//no synthetic rotation cap, a violent trip must be able to turn past a full revolution
		TumbleAttitude a; a.rollRate = 700.0f;
		float travelled = 0;
		for (int i = 0; i < 120; i++) {
			float before = a.roll;
			AdvanceTumble(a, 1.0f / 60.0f, 0.02f);
			travelled += std::fabs(a.roll - before);
		}
		bool pass = travelled > 720.0f;
		std::printf("unbounded      travelled %.0f deg in 2s  %s\n",
			travelled, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool SlopeGate()
	{
		//on a slope the contact normal must tilt, otherwise a hillside roll behaves like flat ground
		TumbleAttitude a;
		SupportPose pose = PoseAt(a, -10.0f, 0, 0.30f, 0);
		TumbleContact contact = ResolveTumbleContact(kBox, kBoxCount, pose);
		bool pass = contact.valid && contact.normalX < -0.20f && contact.normalZ > 0.90f
			&& std::fabs(std::sqrt(contact.normalX * contact.normalX
				+ contact.normalY * contact.normalY
				+ contact.normalZ * contact.normalZ) - 1.0f) < 1e-3f;
		std::printf("slope          normal %.2f/%.2f/%.2f  %s\n",
			contact.normalX, contact.normalY, contact.normalZ, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool RestPoseGate()
	{
		//the whole point of the support torque: a settled body must lie on a face, not stay
		//balanced at whatever angle the spin happened to stop at
		bool pass = true;
		float worst = 0;
		int unsettled = 0;
		for (int i = 0; i < 6; i++) {
			TumbleAttitude a;
			//pitch matters as much as roll, a tumble that stops nose-up reads as badly as one
			//that stops on an edge
			a.pitch = -160.0f + 52.0f * i;
			a.roll = 25.0f + 31.0f * i;
			a.pitchRate = 120.0f - 40.0f * i;
			a.rollRate = 60.0f + 40.0f * i;
			SimResult r = Simulate(a, 200.0f, -200.0f, 30.0f);
			float faceRoll = std::fabs(std::fmod(std::fabs(r.restRoll) + 45.0f, 90.0f) - 45.0f);
			float facePitch = std::fabs(std::fmod(std::fabs(r.restPitch) + 45.0f, 90.0f) - 45.0f);
			float face = faceRoll > facePitch ? faceRoll : facePitch;
			if (!r.settled || face > 12.0f) pass = false;
			if (!r.settled) unsettled++;
			if (face > worst) worst = face;
		}
		std::printf("rest pose      worst offset from a flat face %.1f deg, unsettled %d  %s\n",
			worst, unsettled, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool NearFaceGate()
	{
		//a body already almost flat must fall back onto that face, not walk over the balance
		//point and flip. This is the low-energy case that read as absurd in game.
		bool pass = true;
		float worst = 0;
		for (int i = 0; i < 6; i++) {
			TumbleAttitude a;
			a.roll = -12.0f + 4.8f * i;		//within a dozen degrees of flat
			a.rollRate = -8.0f + 3.2f * i;
			SimResult r = Simulate(a, 30.0f, -40.0f, 20.0f);
			float drift = std::fabs(r.restRoll);
			if (!r.settled || drift > 20.0f) pass = false;
			if (drift > worst) worst = drift;
		}
		std::printf("near face      worst drift from the starting face %.1f deg  %s\n",
			worst, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool SlideGate()
	{
		//contact friction has to be what stops a slide. Without the linear coupling a tumbling
		//body keeps its horizontal speed and slides until something else takes it away.
		SimResult fast = Simulate({ 0, 20.0f, 0, 30.0f, 240.0f, 20.0f }, 1400.0f, -500.0f, 30.0f);
		SimResult slow = Simulate({ 0, 20.0f, 0, 30.0f, 240.0f, 20.0f }, 300.0f, -500.0f, 30.0f);
		bool pass = fast.settled && slow.settled && fast.finalSpeed < 40.0f
			&& slow.finalSpeed < 40.0f && fast.slideDistance > slow.slideDistance;
		std::printf("slide          1400 -> %.0f over %.0fu, 300 -> %.0f over %.0fu  %s\n",
			fast.finalSpeed, fast.slideDistance, slow.finalSpeed, slow.slideDistance,
			pass ? "PASS" : "FAIL");
		return pass;
	}

	bool YawScrubGate()
	{
		//a body resting on a face while spinning about the vertical must be slowed by where it
		//touches the ground, not left turning forever
		TumbleAttitude a;
		a.roll = 90.0f;			//on its side
		a.yawRate = 220.0f;
		SimResult r = Simulate(a, 0, -100.0f, 20.0f);
		bool pass = r.settled && std::fabs(r.restYawRate) < 12.0f;
		std::printf("yaw scrub      220 deg/s -> %.1f in %.1fs  %s\n",
			r.restYawRate, r.seconds, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool NoseStandGate()
	{
		//a vehicle is far longer than it is tall, so it cannot rest on its nose or tail. Landing
		//there must topple onto a real face rather than balancing.
		bool pass = true;
		float worst = 0;
		for (int i = 0; i < 4; i++) {
			TumbleAttitude a;
			a.pitch = (i < 2 ? 88.0f : -88.0f) + (i % 2 ? 4.0f : 0.0f);
			a.pitchRate = i % 2 ? 6.0f : -6.0f;
			SimResult r = Simulate(a, 60.0f, -150.0f, 30.0f);
			//must end level in pitch, not standing on an end
			float off = std::fabs(std::fmod(std::fabs(r.restPitch) + 90.0f, 180.0f) - 90.0f);
			if (!r.settled || off > 15.0f) pass = false;
			if (off > worst) worst = off;
		}
		std::printf("nose stand     worst pitch off level %.1f deg  %s\n",
			worst, pass ? "PASS" : "FAIL");
		return pass;
	}

	bool FiniteGate()
	{
		float bad = std::numeric_limits<float>::quiet_NaN();
		SupportPose pose;
		pose.worldZ = bad;
		TumbleContact contact = ResolveTumbleContact(kBox, kBoxCount, pose);
		TumbleAttitude a;
		TumbleContactInput in; in.dt = bad;
		TumbleResponse out = ResolveTumbleResponse(a, contact, in);
		TumbleAttitude spin; spin.rollRate = bad;
		bool advanced = AdvanceTumble(spin, 1.0f / 60.0f, 0.3f);
		bool pass = !contact.valid && !out.valid && !advanced;
		std::printf("finite         contact %u response %u advance %u  %s\n",
			contact.valid ? 1u : 0u, out.valid ? 1u : 0u, advanced ? 1u : 0u,
			pass ? "PASS" : "FAIL");
		return pass;
	}
}

int main()
{
	bool pass = true;
	if (!ContactGate()) pass = false;
	if (!SeparatingGate()) pass = false;
	if (!CornerStrikeGate()) pass = false;
	if (!SlopeGate()) pass = false;
	if (!EnergyGate()) pass = false;
	if (!SettleGate()) pass = false;
	if (!EjectGate()) pass = false;
	if (!UnboundedGate()) pass = false;
	if (!RestPoseGate()) pass = false;
	if (!NearFaceGate()) pass = false;
	if (!SlideGate()) pass = false;
	if (!YawScrubGate()) pass = false;
	if (!NoseStandGate()) pass = false;
	if (!FiniteGate()) pass = false;
	std::printf("%s\n", pass ? "ALL PASS" : "FAILURES");
	return pass ? 0 : 1;
}
