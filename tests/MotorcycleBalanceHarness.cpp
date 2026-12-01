#include "../dynamics/HavokBody.h"
#include "../dynamics/DynamicsCore.h"
#include <cstdio>
#include <initializer_list>
#include <limits>

static int failures = 0;
static void Check(bool ok, const char* name)
{
	std::printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) ++failures;
}

static void Matrix(float roll, float yaw, float* m)
{
	float c = std::cos(roll), s = std::sin(roll), cy = std::cos(yaw), sy = std::sin(yaw);
	float values[9] = { cy, -sy*c, sy*s, sy, cy*c, -cy*s, 0, s, c };
	for (int i = 0; i < 9; ++i) m[i] = values[i];
}

int main()
{
	float m[9], a[3] = {}, out[3] = {};
	Matrix(0.35f, 0, m);
	Check(HavokBody::MotorcycleBalance(m, a, 1, 0.01f, out) && out[0] < 0,
		"left-axis-up tilt receives restoring roll velocity");
	Matrix(-0.35f, 0, m);
	Check(HavokBody::MotorcycleBalance(m, a, 1, 0.01f, out) && out[0] > 0,
		"opposite tilt receives opposite recovery");
	Matrix(0.35f, 1.1f, m);
	a[0] = -std::sin(1.1f)*0.4f;
	a[1] = std::cos(1.1f)*0.4f;
	a[2] = 0.7f;
	Check(HavokBody::MotorcycleBalance(m, a, 1, 0.01f, out)
		&& std::fabs(-std::sin(1.1f)*out[0]+std::cos(1.1f)*out[1]-0.4f)<0.00001f
		&& out[2] == a[2], "balance preserves pitch rate and yaw at arbitrary heading");
	Check(!HavokBody::MotorcycleBalance(m, a, 0, 0.01f, out), "no balance force without tyre support");
	Check(!HavokBody::MotorcycleBalance(m, a, 1, 0, out), "paused simulation receives no correction");
	Matrix(1.2f, 0, m);
	Check(!HavokBody::MotorcycleBalance(m, a, 1, 0.01f, out), "toppled hull is not rescued while riding");
	Matrix(0.35f, 0, m); a[0] = 5;
	Check(!HavokBody::MotorcycleBalance(m, a, 1, 0.01f, out), "violent impact spin remains physical");
	a[0] = 0;
	Check(HavokBody::MotorcycleBalance(m, a, 1, 1, out) && std::fabs(out[0]) <= 0.5f,
		"long frames cannot apply an unbounded roll correction");
	m[0] = std::numeric_limits<float>::quiet_NaN();
	Check(!HavokBody::MotorcycleBalance(m, a, 1, 0.01f, out), "invalid engine orientation is rejected");
	for (int fps : {30, 60, 144}) {
		float roll = 0.45f, rate = 0, peak = roll;
		for (int frame = 0; frame < fps*3; ++frame) {
			Matrix(roll, 0, m); a[0] = rate; a[1] = a[2] = 0;
			if (HavokBody::MotorcycleBalance(m, a, 1, 1.0f/fps, out)) rate = out[0];
			roll += rate/fps;
			if (std::fabs(roll)>peak) peak=std::fabs(roll);
		}
		std::printf("balance %d fps: roll %.6f rate %.6f peak %.3f\n",fps,roll,rate,peak);
		Check(std::fabs(roll)<0.002f && std::fabs(rate)<0.005f && peak<=0.451f,
			"moderate disturbance settles without growing or oscillating");
	}
	{
		//the same tilted bike carried round a loop: the whole scene turned about the across axis
		float level[9], levelAngular[3] = { 0.3f, -0.2f, 0.5f }, levelOut[3];
		Matrix(0.3f, 0.4f, level);
		Check(HavokBody::MotorcycleBalance(level, levelAngular, 1, 0.01f, levelOut),
			"level reference balance runs");
		for (float turn : { 1.2f, 2.6f, 3.14159265f }) {
			float c = std::cos(turn), s = std::sin(turn);
			float q[9] = { 1, 0, 0, 0, c, -s, 0, s, c };
			auto apply = [&](const float* v, float* out) {
				for (int r = 0; r < 3; ++r) out[r] = q[r*3]*v[0] + q[r*3+1]*v[1] + q[r*3+2]*v[2];
			};
			float turned[9];
			for (int r = 0; r < 3; ++r)
				for (int col = 0; col < 3; ++col)
					turned[r*3+col] = q[r*3]*level[col] + q[r*3+1]*level[3+col] + q[r*3+2]*level[6+col];
			float z[3] = { 0, 0, 1 }, up[3], angular[3], expected[3], out[3];
			apply(z, up);
			apply(levelAngular, angular);
			apply(levelOut, expected);
			bool ok = HavokBody::MotorcycleBalance(turned, angular, 1, 0.01f, up, out);
			for (int i = 0; i < 3; ++i) ok = ok && std::fabs(out[i] - expected[i]) < 0.00001f;
			Check(ok, "balance against the surface up matches level riding on a wall or upside down");
		}
	}
	for (int fps : {30, 60, 144}) {
		float peaks[3] = {};
		int index = 0;
		for (float strength : {1.f, 2.f, 2.5f}) {
			float roll = .25f, rate = 2.f;
			float up[3] = {0, 0, 1};
			for (int frame = 0; frame < fps * 3; ++frame) {
				Matrix(roll, 0, m); a[0] = rate; a[1] = a[2] = 0;
				if (HavokBody::MotorcycleBalance(m, a, 1, 1.f / fps, up, out, strength)) rate = out[0];
				roll += rate / fps;
				if (std::fabs(roll) > peaks[index]) peaks[index] = std::fabs(roll);
			}
			Check(std::fabs(roll) < .002f && std::fabs(rate) < .005f, "stronger road balance settles at each frame rate");
			++index;
		}
		Check(peaks[2] < peaks[1] && peaks[1] < peaks[0], "arcade and balanced catch an outward roll earlier");
	}
	using namespace DrivingDynamics;
	Parameters p; p.motorcycle = true; p.frontDistance = 1.0f; p.rearDistance = 0.7f;
	State state; state.forward = 20; state.left = 6; state.yawRate = -0.1f;
	auto oldPreset = ResolveMotorcycleControlPreset(kHandlingBalanced);
	auto bikePreset = ResolveMotorcycleControlPreset(kHandlingBalanced, true);
	auto old = MotorcycleRiderControl(state,p,0,0,0.6f,true,oldPreset);
	auto bike = MotorcycleRiderControl(state,p,0,0,0.6f,true,bikePreset);
	Check(bike.correction>old.correction && bike.correction<=bikePreset.feedbackLimit,
		"motorcycle counters a slide more strongly within the steering limit");
	auto air = MotorcycleRiderControl(state,p,0,0,0.6f,false,bikePreset);
	Check(air.correction==0, "slide correction requires wheel contact");
	auto sim = ResolveMotorcycleControlPreset(kHandlingSim,true);
	auto simOld = ResolveMotorcycleControlPreset(kHandlingSim);
	Check(sim.feedbackLimit==simOld.feedbackLimit && sim.sideslipFeedback==simOld.sideslipFeedback,
		"simulation preset retains its original feedback");
	return failures ? 1 : 0;
}
