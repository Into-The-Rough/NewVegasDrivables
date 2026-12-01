#!/usr/bin/env python3
"""Exercise the production main-thread drain adapter and flight policy together."""
import os
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def move_fixture():
    text = (root / "Drivables.cpp").read_text()
    start = text.index("\t\tuint32_t horseID = static_cast<uint32_t>(travelTicket.binding);")
    end = text.index("\t\tif (activeMove) HkBisectSample", start)
    body = text[start:end]
    return r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
using UInt8 = uint8_t;
struct bhkCharacterController {};
static bhkCharacterController original, replacement;
static int mode = 0, completed = 0, actorReads = 0, controllerReads = 0, restored = 0;
static uint32_t generation = 1;
struct Actor {
	bool deleted = false;
	bhkCharacterController* controller = &original;
	bool IsDeleted() { ++actorReads; return deleted; }
};
static UInt8* GetCharCtrl(Actor* actor) { ++controllerReads; return (UInt8*)actor->controller; }
namespace HorseTravel {
	struct Ticket {uint64_t binding = (uint64_t{1} << 32) | 7; bool active = true;};
	static bool CurrentBinding(uint32_t id, uint32_t epoch) { return id == 7 && epoch == generation; }
	static void CompleteStep(Ticket, bool) { ++completed; }
}
namespace HorseFall {struct Sample {};}
namespace HorseFalls {
	static void AfterMove(Actor* actor, bhkCharacterController* moved, HorseFall::Sample, float, bool)
	{
		assert(!actor->deleted && actor->controller == moved);
		++restored;
	}
}
namespace VehicleHooks {
	static bhkCharacterController* Move(Actor* actor, float, void*, uint32_t)
	{
		if (mode == 1) ++generation;
		if (mode == 2) actor->deleted = true;
		if (mode == 3) actor->controller = &replacement;
		if (mode == 4) actor->controller = nullptr;
		return mode == 5 ? nullptr : &original;
	}
}
static bhkCharacterController* Run(Actor* actor, HorseTravel::Ticket travelTicket)
{
	bool horseMove = true, hopperLaunch = false;
	float dt = 0.016f, s_hopperLaunchMS = 0, s_jumpGrace = 0;
	uint32_t flags = 0;
	void* delta = nullptr;
	HorseFall::Sample horseBefore;
''' + body + r'''
	return moved;
}
int main()
{
	for (mode = 0; mode <= 5; ++mode) {
		generation = 1;
		completed = actorReads = controllerReads = restored = 0;
		Actor actor;
		Run(&actor, {});
		assert(completed == 1 && restored == (mode == 0));
		if (mode == 1) assert(actorReads == 0 && controllerReads == 0);
		if (mode == 2) assert(controllerReads == 0);
	}
	mode = 0;
	generation = 1;
	completed = actorReads = controllerReads = restored = 0;
	Actor actor;
	HorseTravel::Ticket inactive;
	inactive.active = false;
	Run(&actor, inactive);
	assert(completed == 1 && actorReads == 0 && controllerReads == 0 && restored == 0);
	std::puts("HorseRideFeedback: production move completion, generation, deletion and controller lifetime gates passed");
}
'''


def launch_fixture():
    text = (root / "drivables/ControllerSupport.cpp").read_text()
    start = text.index("\tbool BeginLaunch(")
    end = text.index("{", start) + 1
    depth = 1
    while depth:
        depth += (text[end] == "{") - (text[end] == "}")
        end += 1
    function = text[start:end]
    return r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
struct bhkCharacterController {
	struct {uint32_t hkState = 0;} chrContext;
	uint32_t wantState = 11;
	float jumpHeight = 0;
};
namespace hkpCharacterState {enum {kState_OnGround = 0};}
static int mode = 0, captures = 0, writes = 0, sounds = 0, launches = 0, jumps = 0;
static uint32_t generation = 1;
static bool actorCurrent = true, playerCurrent = true;
static float* pendingLaunch = nullptr;
static bhkCharacterController original, replacement;
struct Actor {
	uint32_t refID = 7;
	bhkCharacterController* controller = &original;
	void Jump()
	{
		++jumps;
		controller->wantState = 1;
		if (mode == 1) actorCurrent = false;
		if (mode == 2) playerCurrent = false;
		if (mode == 3) controller = &replacement;
		if (mode == 4) controller->wantState = 11;
		if (mode == 5) ++generation;
		if (mode == 6) { ++generation; *pendingLaunch = 9; }
	}
};
static auto GetCharCtrl(Actor* actor) { return actor->controller; }
template<class... Args> static void Log(const char*, Args...) {}
template<class T> static T CdeclCall(uint32_t address, float value)
{
	assert(address == 0x4A3E90);
	return value;
}
template<class T> static void ThisCall(uint32_t address, bhkCharacterController* controller)
{
	assert(address == 0xC6CBA0);
	++writes;
	controller->chrContext.hkState = controller->wantState;
	controller->wantState = 11;
}
namespace Drivables {
	struct Config {bool livingMount = true, mountSurfaceJumpSounds = true, dynamicsTrace = false; const char* sndJump = "jump";};
	static void PlayAttachedVehicleSound(const char*, float) { ++sounds; }
	namespace HopperDynamics {static float JumpHeight(float speed) { return speed * speed / 20; }}
	namespace HavokBody {constexpr float kMetresToGame = 70, kVelScale = 0.07f;}
	namespace RideContinuation {
		struct Token {}; struct PlayerToken {};
		static Token Capture(Actor*) { ++captures; return {}; }
		static PlayerToken CapturePlayer(Actor*) { ++captures; return {}; }
		static bool Current(Token) { return actorCurrent; }
		static bool CurrentPlayer(PlayerToken) { return playerCurrent; }
	}
	namespace HorseTravel {
		static uint32_t CurrentGeneration() { return generation; }
		[[maybe_unused]] static bool CurrentBinding(uint32_t id, uint32_t epoch) { return id == 7 && epoch == generation; }
	}
	namespace HorseImpactAudio {
		static void Launch(uint32_t id, uint32_t epoch) { assert(id == 7 && epoch == generation); ++launches; }
	}
	namespace ControllerSupport {
		struct State {float launchMS = 0;};
''' + function + r'''
	}
}

int main()
{
	using namespace Drivables;
	Config config;
	for (mode = 0; mode <= 5; ++mode) {
		original = replacement = {};
		actorCurrent = playerCurrent = true;
		generation = 1;
		captures = writes = sounds = launches = jumps = 0;
		Actor actor;
		ControllerSupport::State state{5};
		pendingLaunch = &state.launchMS;
		bool accepted = ControllerSupport::BeginLaunch(state, &actor, &original, config, true);
		assert(accepted == (mode == 0));
		assert(captures == 2 && sounds == 0);
		assert(writes == (mode == 0) && launches == (mode == 0));
		assert(state.launchMS == 0 && jumps == 1);
		if (mode) assert(original.jumpHeight == 0);
		assert(!ControllerSupport::BeginLaunch(state, &actor, actor.controller, config, true));
		assert(jumps == 1);
	}
	mode = 0;
	original = {};
	actorCurrent = playerCurrent = true;
	generation = 1;
	captures = writes = sounds = launches = 0;
	Actor actor;
	ControllerSupport::State state{5};
	assert(ControllerSupport::BeginLaunch(state, &actor, &original, config, false));
	assert(captures == 0 && writes == 1 && sounds == 1 && launches == 0);
	mode = 4;
	original = {};
	state.launchMS = 5;
	assert(!ControllerSupport::BeginLaunch(state, &actor, &original, config, false));
	assert(state.launchMS == 5);
	mode = 6;
	original = {};
	pendingLaunch = &state.launchMS;
	assert(!ControllerSupport::BeginLaunch(state, &actor, &original, config, true));
	assert(state.launchMS == 9);
	mode = 0;
	original = {};
	original.chrContext.hkState = 2;
	state.launchMS = 5;
	jumps = 0;
	assert(!ControllerSupport::BeginLaunch(state, &actor, &original, config, true));
	assert(state.launchMS == 0 && jumps == 0);
	state.launchMS = 5;
	assert(!ControllerSupport::BeginLaunch(state, &actor, &original, config, false));
	assert(state.launchMS == 5 && jumps == 0);
	std::puts("HorseRideFeedback: production launch continuation, generation, replacement and AI ownership contracts passed");
}
'''


source = r'''
#include "drivables/HorseTravel.h"
#include "drivables/HorseObstacleRuntime.h"
#include "drivables/HorseImpactPolicy.h"
#include <cassert>
#include <cstdio>
using namespace Drivables;

static HorseTravel::Observation records[64];
static unsigned available = 0, read = 0, observed = 0;
static uint32_t epoch = 1, segment = 1;
static HorseImpactAudio::Policy audio;
namespace Drivables::HorseTravel {
	uint32_t CurrentGeneration() { return epoch; }
	uint32_t Continuity() { return segment; }
	bool TakeObservation(Observation& value)
	{
		if (read == available) return false;
		value = records[read++];
		return true;
	}
}

static HorseTravel::Snapshot Sample(uint32_t state)
{
	HorseTravel::Snapshot value;
	value.refID = 7;
	value.controller = 11;
	value.proxy = 12;
	value.cell = 13;
	value.state = state;
	value.dt = 0.05f;
	value.forwardSpeed = 100;
	value.commandDelta = {5, 0, 0};
	value.normal = {0, 0, 1};
	value.supported = state == HorseTravel::OnGround;
	value.swimming = state == HorseTravel::Swimming;
	value.valid = true;
	return value;
}

static void Queue(uint32_t serial, uint32_t before = HorseTravel::OnGround,
	uint32_t after = HorseTravel::OnGround)
{
	assert(available < 64);
	records[available++] = {Sample(before), Sample(after), epoch, segment, serial, 0};
}

static void Observe(const HorseTravel::Observation& value)
{
	++observed;
	audio.Observe(value);
}

static HorseObstacle::Input Input()
{
	HorseObstacle::Input value;
	value.dt = 0.01f;
	value.walkSpeed = 100;
	value.blockedSeconds = 0.1f;
	value.enabled = value.forward = value.supported = true;
	return value;
}

static void Reset()
{
	available = read = observed = 0;
	HorseObstacleRuntime::Reset();
	audio.Bind(7, epoch, true);
}

static void FinalBatchStateWins()
{
	Reset();
	auto input = Input();
	Queue(1);
	Queue(2);
	Queue(3, HorseTravel::OnGround, HorseTravel::InAir);
	auto result = HorseObstacleRuntime::Update(input, Observe);
	assert(observed == 3 && read == 3);
	assert(result.phase == HorseObstacle::Phase::Clear);
	assert(!result.notify && !result.presentationStopped);

	Reset();
	Queue(1);
	Queue(2);
	result = HorseObstacleRuntime::Update(input, Observe);
	assert(result.notify && result.presentationStopped);
	available = read = 0;
	Queue(3);
	result = HorseObstacleRuntime::Update(input, Observe);
	assert(result.presentationStopped && !result.notify);
}

static void EvidenceResetDropsBlock()
{
	Reset();
	auto input = Input();
	input.blockedSeconds = 0.15f;
	Queue(1);
	auto result = HorseObstacleRuntime::Update(input, Observe);
	assert(result.phase == HorseObstacle::Phase::Suspect);
	available = read = 0;
	Queue(2, HorseTravel::OnGround, HorseTravel::InAir);
	result = HorseObstacleRuntime::Update(input, Observe);
	assert(!result.notify);
	available = read = 0;
	Queue(3);
	Queue(4);
	Queue(5);
	result = HorseObstacleRuntime::Update(input, Observe);
	assert(result.phase == HorseObstacle::Phase::Blocked);
	assert(result.presentationStopped && result.notify);
}

static void AudioIndependentOfObstacle()
{
	Reset();
	auto input = Input();
	input.enabled = false;
	HorseHoofContact::Surface surface;
	surface.refID = 7;
	surface.generation = epoch;
	surface.serial = 1;
	surface.cell = 13;
	surface.known = true;
	surface.material = 2;
	audio.Update(0.01f, {}, 13, &surface);
	audio.Launch();
	Queue(1, HorseTravel::OnGround, HorseTravel::InAir);
	auto result = HorseObstacleRuntime::Update(input, Observe);
	assert(!result.presentationStopped && observed == 1);
	auto cue = audio.Update(0.01f, {}, 13, nullptr);
	assert(cue.kind == HorseImpactAudio::Kind::Takeoff && cue.material == 2);
	available = read = 0;
	input.swimming = true;
	Queue(2, HorseTravel::InAir, HorseTravel::Swimming);
	HorseObstacleRuntime::Reset();
	HorseObstacleRuntime::Update(input, Observe);
	assert(audio.Update(0.01f, {}, 13, nullptr).kind == HorseImpactAudio::Kind::Water);
	assert(audio.Update(0.01f, {}, 13, nullptr).kind == HorseImpactAudio::Kind::None);
	available = read = 0;
	Queue(3, HorseTravel::Swimming, HorseTravel::OnGround);
	HorseObstacleRuntime::Update(input, Observe);
	assert(audio.Update(0.1f, {}, 13, &surface).kind == HorseImpactAudio::Kind::None);
}

static unsigned mutation = 0;
static void Mutate(const HorseTravel::Observation& value)
{
	Observe(value);
	if (mutation == 1) HorseObstacleRuntime::Reset();
	if (mutation == 2) ++epoch;
	if (mutation == 3) ++segment;
	if (mutation == 4) {
		auto nested = HorseObstacleRuntime::Update(Input(), Observe);
		assert(!nested.notify && !nested.presentationStopped);
	}
}

static void CallbackLifetime()
{
	for (mutation = 1; mutation <= 4; ++mutation) {
		Reset();
		Queue(1);
		Queue(2);
		auto result = HorseObstacleRuntime::Update(Input(), Mutate);
		assert(result.notify == (mutation == 4));
		assert(result.presentationStopped == (mutation == 4));
		assert(observed == (mutation == 4 ? 2u : 1u));
	}
}

static void BoundedDrainAndGeneration()
{
	Reset();
	auto input = Input();
	input.enabled = false;
	for (unsigned i = 1; i <= 40; ++i) Queue(i);
	HorseObstacleRuntime::Update(input, Observe);
	assert(read == 32 && observed == 32);
	HorseObstacleRuntime::Update(input, Observe);
	assert(read == 40 && observed == 40);
	Reset();
	Queue(1, HorseTravel::OnGround, HorseTravel::InAir);
	Queue(2, HorseTravel::InAir, HorseTravel::OnGround);
	++epoch;
	audio.Bind(7, epoch, true);
	HorseObstacleRuntime::Update(input, Observe);
	assert(audio.Update(0.1f, {}, 13, nullptr).kind == HorseImpactAudio::Kind::None);
}

int main()
{
	FinalBatchStateWins();
	EvidenceResetDropsBlock();
	AudioIndependentOfObstacle();
	BoundedDrainAndGeneration();
	CallbackLifetime();
	std::puts("HorseRideFeedback: production drain, final-state requests, evidence reset, water ownership and bounded batches passed");
}
'''
with tempfile.TemporaryDirectory(prefix="horse-feedback-") as directory:
    cpp = Path(directory) / "feedback.cpp"
    executable = Path(directory) / "feedback"
    cpp.write_text(source)
    subprocess.run([
        os.environ.get("CXX", "g++"), "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
        "-I", str(root), str(cpp), str(root / "drivables/HorseObstacle.cpp"),
        str(root / "drivables/HorseObstacleRuntime.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
    cpp.write_text(move_fixture())
    subprocess.run([
        os.environ.get("CXX", "g++"), "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
        str(cpp), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
    cpp.write_text(launch_fixture())
    subprocess.run([
        os.environ.get("CXX", "g++"), "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror",
        str(cpp), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
