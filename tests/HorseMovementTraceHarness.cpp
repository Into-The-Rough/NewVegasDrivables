#define HORSE_MOVEMENT_TRACE_TEST
#include <cassert>
#include <cstdio>
#include <cstdint>
#include <limits>
#include "../drivables/HorseMovementTrace.h"

struct Actor;
struct NiControllerSequence {
	const char* sequenceName = "walk\"test.kf";
	unsigned state = 1;
	float frequency = .05f, lastScaledTime = .2f;
};
struct AnimIdle { NiControllerSequence* agSequence = nullptr; };
struct AnimData {
	enum { kSequence_Movement = 1 };
	Actor* actor = nullptr;
	void* nSceneRoot = this;
	void* controllerMngr = this;
	float timePassed = 123, movementSpeedMult = .3f, turboSpeedMult = 1;
	NiControllerSequence* animSequence[8] = {};
	NiControllerSequence* animSeq100 = nullptr;
	AnimIdle* idleAnim = nullptr;
};
static unsigned reads = 0, logs = 0;
static bool resetOnAV = false, resetOnData = false;
struct BaseProcess {
	unsigned processLevel = 0;
	AnimData* data = nullptr;
	AnimData* GetAnimData() {
		++reads;
		if (resetOnData) Drivables::HorseMovementTrace::Reset();
		return data;
	}
};
enum { kAVCode_SpeedMult = 21 };
struct ActorValueOwner {
	float GetActorValue(unsigned code) {
		assert(code == kAVCode_SpeedMult);
		++reads;
		if (resetOnAV) Drivables::HorseMovementTrace::Reset();
		return 100;
	}
};
struct ActorMover {
	unsigned movementFlags1 = 0x101, movementFlags2 = 0x101, forcedMovementFlags = 0;
	unsigned forcedMoveMode = 0, byte72 = 0, bPathingFailed = 0, bWaitingOnPath = 0;
	void* pathHandler = this;
};
struct Cell { unsigned refID = 42; };
struct Actor {
	bool deleted = false, disabled = false;
	bool IsDeleted() { return deleted; }
	bool GetDisabled() { return disabled; }
	ActorValueOwner avOwner;
	struct { float x = 1, y = 2, z = 3; } position;
	unsigned lifeState = 0;
	Cell* parentCell = nullptr;
	ActorMover* actorMover = nullptr;
	BaseProcess* baseProcess = nullptr;
};
static Actor* resolved = nullptr;
namespace Drivables { Actor* ResolveWhistleHorse(unsigned id) { return id == 123 ? resolved : nullptr; } }
void Log(const char*, ...) { ++logs; }
#include "../drivables/HorseMovementTrace.cpp"

int main()
{
	using namespace Drivables::HorseMovementTrace;
	Actor horse;
	Cell cell;
	ActorMover mover;
	NiControllerSequence walk;
	AnimData data;
	BaseProcess process;
	resolved = &horse; horse.parentCell = &cell; horse.actorMover = &mover;
	horse.baseProcess = &process; process.data = &data; data.actor = &horse;
	data.animSequence[1] = data.animSeq100 = &walk;
	Update(.25f, true);
	assert(reads == 0);
	Begin(123);
	assert(s_count == 1 && s_rows[0].event == Event::BeforePet);
	assert(s_rows[0].loaded && s_rows[0].speedAV == 100 && s_rows[0].life == 0);
	assert(s_rows[0].move.frequency == .05f && s_rows[0].movementMult == .3f);
	assert(s_rows[0].published == 0x101 && s_rows[0].path == 1);
	assert(std::strcmp(s_rows[0].move.name, "walk test.kf") == 0);
	for (unsigned i = 0; i < 20; ++i) Update(.01f, true);
	assert(s_count == 1);
	Update(.1f, true);
	assert(s_count == 2);
	assert(walk.frequency == .05f && data.movementSpeedMult == .3f && mover.movementFlags1 == 0x101);
	Update(0, true); Update(-1, true); Update(std::numeric_limits<float>::quiet_NaN(), true);
	assert(s_count == 2);
	Mark(999, Event::FinishedPet);
	assert(s_count == 2);
	Mark(123, Event::FinishedPet);
	assert(s_rows[2].event == Event::FinishedPet);
	Update(.25f, false);
	assert(s_saved == s_count);
	unsigned savedLogs = logs, savedReads = reads;
	for (unsigned i = 0; i < 100; ++i) Update(.25f, false);
	assert(logs == savedLogs && reads == savedReads);
	FILE* file = std::fopen(s_path, "r");
	assert(file);
	char header[1024] = {};
	assert(std::fgets(header, sizeof(header), file));
	assert(std::strcmp(header, "#horse_movement_trace,1\n") == 0);
	std::fclose(file);
	std::remove(s_path);
	process.processLevel = 1;
	Update(.25f, true);
	assert(s_rows[s_count - 1].loaded == 0 && !s_rows[s_count - 1].move.identity);
	process.processLevel = 0;
	resetOnAV = true;
	Update(.25f, true);
	assert(!s_horse && s_count == 0);
	resetOnAV = false;
	resetOnData = true;
	Begin(123);
	assert(!s_horse && s_count == 0);
	resetOnData = false;
	Begin(123);
	resolved = nullptr;
	Update(.25f, true);
	assert(s_count == 2 && !s_rows[1].loaded);
	resolved = &horse;
	while (s_horse) Update(.25f, true);
	assert(s_count == 0 && !s_horse);
	std::remove(s_path);
	Begin(123);
	for (unsigned i = 0; i < kCapacity * 2; ++i) Mark(123, Event::CancelledPet);
	assert(s_count == kCapacity);
	Update(.01f, true);
	assert(!s_count && !s_horse);
	std::remove(s_path);
	Begin(123);
	std::strcpy(s_path, "missing-directory/trace.csv");
	Update(.25f, false);
	assert(s_saved == 0);
	savedLogs = logs;
	for (unsigned i = 0; i < 100; ++i) Update(.25f, false);
	assert(logs == savedLogs);
	Reset();
	std::puts("horse movement trace: capture, no writes, bounded sampling, pause, unavailable actors, reentry and failed output passed");
}
