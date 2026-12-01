#include "../dynamics/BicyclePitch.h"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <limits>

static void Matrix(float pitch, float yaw, float* m)
{
	float c = std::cos(pitch), s = std::sin(pitch), cy = std::cos(yaw), sy = std::sin(yaw);
	float values[9] = { cy*c, -sy, -cy*s, sy*c, cy, -sy*s, s, 0, c };
	for (int i = 0; i < 9; ++i) m[i] = values[i];
}

static float Energy(const float* a)
{
	return a[0]*a[0] + a[1]*a[1] + a[2]*a[2];
}

int main()
{
	float m[9], angular[3] = {0.3f, -2.0f, 0.7f}, out[3], up[3] = {0, 0, 1};
	Matrix(0.2f, 0, m);
	assert(BicyclePitch::Damp(m, angular, up, 1, 0.01f, out));
	assert(out[1] > angular[1] && out[1] < 0);
	assert(out[0] == angular[0] && out[2] == angular[2]);
	assert(Energy(out) < Energy(angular));
	angular[1] = 2;
	assert(BicyclePitch::Damp(m, angular, up, 1, 0.01f, out));
	assert(out[1] > 0 && out[1] < angular[1]);
	assert(out[0] == angular[0] && out[2] == angular[2]);
	assert(!BicyclePitch::Damp(m, angular, up, 0, 0.01f, out));
	assert(!BicyclePitch::Damp(m, angular, up, 1, 0, out));
	angular[1] = 4.1f;
	assert(!BicyclePitch::Damp(m, angular, up, 1, 0.01f, out));
	angular[1] = 2;
	Matrix(1.1f, 0, m);
	assert(!BicyclePitch::Damp(m, angular, up, 1, 0.01f, out));
	Matrix(0.2f, 0, m);
	assert(BicyclePitch::Damp(m, angular, up, 1, 10, out));
	assert(std::fabs(out[1]-angular[1]) <= 0.60001f);
	m[0] = std::numeric_limits<float>::quiet_NaN();
	assert(!BicyclePitch::Damp(m, angular, up, 1, 0.01f, out));
	Matrix(0.4f, 0, m);
	float stopped[3] = {};
	assert(!BicyclePitch::Damp(m, stopped, up, 1, 0.01f, out));
	//an existing pitch is not a target to flatten, even on a hill
	for (int fps : {30, 60, 144}) {
		float pitch = 0.35f, rate = 2, dt = 1.0f / fps;
		for (int frame = 0; frame < fps; ++frame) {
			Matrix(pitch, 0, m);
			float a[3] = {0, -rate, 0};
			if (BicyclePitch::Damp(m, a, up, 1, dt, out)) rate = -out[1];
			pitch += rate * dt;
		}
		std::printf("%d fps: 20-degree pitch and 2 rad/s kick settle at %.1f degrees, rate %.4f\n",
			fps, pitch * 57.2958f, rate);
		assert(pitch < 0.65f && rate < 0.002f);
		assert(0.35f + 2.0f > 1.0472f);
	}
	for (float yaw : {0.0f, 1.4f, 3.0f}) {
		Matrix(0.2f, yaw, m);
		float cy=std::cos(yaw), sy=std::sin(yaw);
		float a[3] = {0.3f*cy+2*sy, 0.3f*sy-2*cy, 0.7f};
		assert(BicyclePitch::Damp(m, a, up, 1, 0.01f, out));
		assert(std::fabs(out[0]*cy+out[1]*sy-0.3f) < 0.00001f && out[2] == a[2]);
		assert(Energy(out) < Energy(a));
	}
	//rotate the road, body and spin together: pitch damping must rotate with them
	Matrix(0.3f, 0.4f, m);
	float baseline[3];
	assert(BicyclePitch::Damp(m, angular, up, 1, 0.01f, baseline));
	float c=std::cos(0.45f), s=std::sin(0.45f), turned[9];
	for (int col=0; col<3; ++col) {
		turned[col] = m[col];
		turned[3+col] = c*m[3+col]-s*m[6+col];
		turned[6+col] = s*m[3+col]+c*m[6+col];
	}
	float hillUp[3] = {0,-s,c};
	float hillAngular[3] = {angular[0], c*angular[1]-s*angular[2], s*angular[1]+c*angular[2]};
	assert(BicyclePitch::Damp(turned, hillAngular, hillUp, 1, 0.01f, out));
	assert(std::fabs(out[0]-baseline[0]) < 0.00001f);
	assert(std::fabs(out[1]-(c*baseline[1]-s*baseline[2])) < 0.00001f);
	assert(std::fabs(out[2]-(s*baseline[1]+c*baseline[2])) < 0.00001f);
	std::puts("PASS: pitch energy, steering, hills, frame rates, air, crash and invalid-input contracts");
}
