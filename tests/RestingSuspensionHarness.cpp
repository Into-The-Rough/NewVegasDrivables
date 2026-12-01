#include "../dynamics/RestingSuspension.h"
#include <cassert>
#include <cstdio>
#include <limits>
#include <initializer_list>

int main()
{
	using namespace RestingSuspension;
	assert(HavokBody::WheelChassisLift(0,-10.46f,12,1/60.f,true)==10.46f);
	assert(HavokBody::WheelChassisLift(0,-20,50,1/60.f,true)==12);
	assert(HavokBody::WheelChassisLift(0,-20,6,1/60.f,true)==6);
	float lift=8;
	for(int i=0;i<600;i++) lift=HavokBody::WheelChassisLift(lift,0,12,1/60.f,true);
	assert(lift==8);
	assert(HavokBody::WheelChassisLift(8,3,12,1/60.f,true)>7.8f);
	assert(HavokBody::WheelChassisLift(8,3,12,1/60.f,true)<=8);
	for(int i=0;i<120;i++) lift=HavokBody::WheelChassisLift(lift,10,12,1/60.f,true);
	assert(lift==0);
	int solved = 0;
	for (float mass : { 650.f, 1500.f, 3500.f, 9000.f })
		for (float front : { 70.f, 120.f, 210.f })
			for (float rear : { 60.f, 115.f, 190.f })
				for (float comX : { -12.f, 0.f, 18.f })
					for (float comY : { -6.f, 0.f, 6.f })
						for (float trim : { -0.5f, 0.f, 0.5f })
							for (float slope : { -0.25f, 0.f, 0.25f }) {
		Corner corners[4];
		for (int w = 0; w < 4; w++) {
			float old = mass * (w < 2 ? rear + comX : front - comX) / (front + rear) * 0.5f;
			float shift = mass * 0.5f * trim * 0.02f;
			if (trim != 0) old += w < 2 ? shift : -shift;
			if (old < mass * 0.1f) old = mass * 0.1f;
			assert(old == CornerMass(mass, front, rear, comX, trim, w < 2));
			corners[w] = {w < 2 ? front : -rear, (w & 1) ? -55.f : 55.f,
				0, old, 18};
			corners[w].ground = 4347 + slope * corners[w].x - 0.1f * corners[w].y;
		}
		Pose pose;
		assert(Solve(corners, mass, comX, comY, 1.8f, 2.2f, pose));
		if (comY == 0 && trim == 0 && (rear + comX) / (front + rear) >= 0.2f
			&& (front - comX) / (front + rear) >= 0.2f) {
			assert(std::fabs(pose.z - 4347) < 0.001f);
			assert(std::fabs(pose.forwardZ - slope) < 0.00001f);
		}
		for (float heading : { 0.f, 1.f, 2.f, 4.f, 6.f }) {
			float m[9]; assert(Matrix(heading, pose, m));
			for (int a = 0; a < 3; a++) for (int b = 0; b < 3; b++) {
				float dot = 0;
				for (int r = 0; r < 3; r++) dot += m[r * 3 + a] * m[r * 3 + b];
				assert(std::fabs(dot - (a == b ? 1.f : 0.f)) < 0.00001f);
			}
			assert(m[8] > 0.8f);
			assert(std::fabs(m[6] - pose.forwardZ) < 0.00001f);
			assert(std::fabs(m[7] - pose.leftZ) < 0.00001f);
		}
		solved++;
	}
	Corner bad[4] = {{100,50,0,300,14},{100,-50,0,300,14},
		{-100,50,0,300,14},{-100,-50,0,300,14}};
	Corner uneven[4];
	for (int w=0;w<4;w++) uneven[w] = {w<2?100.f:-100.f,(w&1)?-50.f:50.f,
		w==3?-100.f:0.f,CornerMass(1200,100,100,30,0,w<2),14};
	Pose supported; Diagnostic diagnostic;
	assert(Solve(uneven,1200,30,15,1.8f,2.2f,supported,&diagnostic));
	assert(supported.force[3]==0 && diagnostic.reason==kOk);
	float total=0, pitch=0, roll=0;
	for(int w=0;w<4;w++) { total+=supported.force[w]; pitch+=supported.force[w]*(uneven[w].x-30);
		roll+=supported.force[w]*(uneven[w].y-15); }
	assert(std::fabs(total-1200*9.81f)<.1f && std::fabs(pitch)<10 && std::fabs(roll)<10);
	std::puts("three loaded corners balance force and moments with an unloaded fourth");
	for (int w=0;w<4;w++) uneven[w] = {w<2?100.f:-100.f,(w&1)?-50.f:50.f,
		w==0?20.f:0.f,300,14};
	assert(Solve(uneven,1200,15,7.5f,1.8f,1.3f,supported,&diagnostic));
	assert(std::fabs(supported.force[0]-300*9.81f*1.3f)<.1f);
	total=0; pitch=0; roll=0;
	for(int w=0;w<4;w++) { total+=supported.force[w]; pitch+=supported.force[w]*(uneven[w].x-15);
		roll+=supported.force[w]*(uneven[w].y-7.5f); }
	assert(std::fabs(total-1200*9.81f)<.1f && std::fabs(pitch)<10 && std::fabs(roll)<10);
	Pose sentinel; sentinel.z = 123;
	bad[3].ground = 900;
	assert(!Solve(bad, 1200, 0, 0, 1.8f, 2.2f, sentinel) && sentinel.z == 123);
	bad[3].ground = std::numeric_limits<float>::quiet_NaN();
	assert(!Solve(bad, 1200, 0, 0, 1.8f, 2.2f, sentinel) && sentinel.z == 123);
	for (auto& c : bad) { c.ground = 0; c.y = 0; }
	assert(!Solve(bad, 1200, 0, 0, 1.8f, 2.2f, sentinel));
	std::printf("%d static force/moment cases passed; unchanged corner masses, matrix and failure contracts passed\n", solved);
}
