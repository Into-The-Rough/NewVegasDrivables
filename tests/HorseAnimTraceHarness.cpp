#include "drivables/HorseAnimTrace.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>

void Log(const char*, ...) {}

int main(int argc, char** argv)
{
	using namespace HorseAnimTrace;
	assert(argc == 2);
	Tick(false, true, 42, .01f);
	assert(!Current());
	Tick(true, true, 42, .01f);
	assert(Current());
	if (!std::strcmp(argv[1], "reload")) {
		Reset("load reset");
		assert(!Current());
		{
			UpdateScope timing;
			Tick(true, true, 42, 1.f / 75);
			assert(Current(42) && !Current(43));
			Current()->laneMs = 4;
			Current()->blockerMs = 3;
			Current()->camera.x = 11;
			Current()->cameraRotation[4] = 1;
			RecordCamera(*Current(), 123);
		}
		{
			UpdateScope timing;
			Tick(true, true, 42, 1.f / 75);
			assert(!Current()->cameraCalls);
		}
		Reset("load reset");
		Tick(true, true, 42, 1.f / 75);
		assert(Current(42));
		End("game exit");
	} else if (!std::strcmp(argv[1], "capacity")) {
		for (unsigned i = 1; i < kCapacity + 7; ++i) Tick(true, true, 42, .01f);
		assert(!Current());
		End("capacity test");
		Tick(true, true, 42, .01f);
		assert(!Current());
	} else {
		Frame* frame = Current();
		frame->visualCalls = 2;
		frame->control = frame->pelvisValid = 1;
		assert(Current(42) == frame && !Current(43) && !Current(0));
		frame->yawRate = -30;
		frame->steering.captured = frame->steering.viewSteer = 1;
		frame->steering.steer = -.5f;
		frame->steering.headingBefore = 3.125f;
		frame->steering.headingAfter = -3.125f;
		frame->steering.viewCone = 35;
		frame->steering.turnCapacity = 60;
		frame->motion.active = 1;
		frame->motion.gait = 2;
		frame->motion.curve = -.25f;
		frame->motion.velocity = -1.5f;
		frame->motion.pendingAction = 7;
		frame->pelvis = { 1, 2, 3 };
		char name[] = "rider,\"gallop\"";
		unsigned id = Clip(RiderIdle, name);
		char copy[sizeof(name)];
		std::memcpy(copy, name, sizeof(name));
		assert(Clip(RiderIdle, copy) == id);
		frame->sequence[RiderIdle].clip = id;
		frame->sequence[RiderIdle].token = 1234;
		frame->sequence[RiderIdle].lastTime = .125f;
		frame->sequence[RiderIdle].destination = .25f;
		frame->sequence[RiderIdle].blendEnd = 3.5f;
		frame->sequence[RiderIdle].partner = 5678;
		frame->lifeWaiting = 1;
		frame->headBlend.token = 2222;
		frame->headBlend.count = 7;
		frame->headBlend.captured = 6;
		frame->headBlend.lookValid = frame->headBlend.lookActive = 1;
		frame->headBlend.items[5] = { 3333, 9, 2, 60, 1, .125f, .25f, 1.5f };
		frame->neckToken[3] = 9012;
		frame->neckRotation[3][0] = frame->neckRotation[3][4] = frame->neckRotation[3][8] = 1;
		frame->reins[1] = {1, {0, 0, 0}, {0, 0, 0}, {5, 0, 4}, {10, 0, 0}, {}, {}, {}, {}};
		frame->reins[1].gripRotate[0] = frame->reins[1].gripRotate[4] = frame->reins[1].gripRotate[8] = 1;
		frame->reins[1].fingers[4] = {-0.801871f * 3, -0.096076f * 3, 0.589722f * 3};
		frame->reins[1].hand = {0, 0, -2};
		frame->neck = {5, 0, 5};
		frame->head = {5, 10, 5};
		frame->rider.apply = InertiaApply::Sway;
		frame->rider.sway = 8;
		frame->rider.gain = .25f;
		frame->rider.beforeValid = 1;
		frame->rider.token[0] = frame->rider.beforeToken[0] = 3456;
		frame->rider.rotation[0][0] = frame->rider.rotation[0][4] = frame->rider.rotation[0][8] = 1;
		frame->rider.before[0][0] = frame->rider.before[0][4] = frame->rider.before[0][8] = 1;
		name[0] = 'X';
		Carry(.2f, .6f);
		Carry(.6f, .7f);
		assert(std::filesystem::is_empty(std::filesystem::current_path()));
		Tick(true, false, 42, 0);
		assert(!Current());
		Carry(0, 9);
		Tick(true, true, 42, .01f);
		assert(Current()->visualCalls == 0);
		assert(Current()->carries == 0);
		Tick(false, true, 42, .01f);
		assert(!Current());
		End("duplicate end");
		Tick(true, true, 43, .01f);
		assert(Current());
		Tick(true, true, 44, .01f);
		assert(Current());
		End("world reset");
		Tick(true, true, 44, .01f);
		assert(!Current());
	}
	std::printf("frame bytes %zu; capacity bytes %zu\n", sizeof(Frame), sizeof(Frame) * kCapacity);
}
