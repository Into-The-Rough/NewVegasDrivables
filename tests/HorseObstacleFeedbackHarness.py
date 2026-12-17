#!/usr/bin/env python3
"""Exercise presentation-only blocked feedback and the native voice continuation boundary."""
from pathlib import Path
import os
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'Drivables.cpp').read_text()
a = source.index('\t\tLivingMount::Input presentationCommand = command;')
b = source.index('\t\tfloat sweepYaw = MountSolo::Update', a)
presentation = source[a:b]
a = source.index('\t\tif (obstruction.notify)')
b = source.index('\t\tMountMotion::Plan plan', a)
voice = source[a:b]
a = source.index('\t\tif (obstruction.presentationStopped && s_cfg.animSpeedBase > 0')
b = source.index('\t\tif (s_cur->mountSolo.livingMountSoloSweepReleased)', a)
blocked_shed = source[a:b]
assert 'MountMotion::Read(s_cur->mountMotion, s_cur->planarMotion.speed, s_heading), presentationCommand,' in source
assert 'MountMotion::Advance(s_cur->mountMotion, plan, command,' in source
assert 'HorseApproach' not in source and 'approachCap' not in source
assert 'HorseApproach' not in (root / 'DrivablesNVSE.vcxproj').read_text()

fixture = r'''
#include "drivables/LivingMount.h"
#include "drivables/HorseObstacle.h"
#include <cassert>
#include <cstdio>
using namespace Drivables;
using UInt8 = unsigned char;
static unsigned voices = 0, continued = 0, mode = 0;
static bool alive = true;
static UInt8 controllerStorage, otherController;
static UInt8* activeController = &controllerStorage;
struct Actor { unsigned refID = 7; };
static bool currentMount() { return alive; }
static UInt8* GetCharCtrl(Actor*) { assert(alive); return activeController; }
static void Log(const char*, ...) {}
namespace HorseVoice {
 enum Priority { Recovery };
 static void Play(unsigned id, const char*, float gain, Priority, float seconds) {
  assert(id == 7 && gain < .5f && seconds < 1);
  ++voices;
  if(mode == 1) alive = false;
  if(mode == 2) activeController = &otherController;
 }
}
static void Cue(Actor* mount, HorseObstacle::Decision obstruction)
{
 auto* controller = &controllerStorage;
''' + voice + r'''
 ++continued;
}
static LivingMount::Input Presentation(LivingMount::Input& command, HorseObstacle::Decision obstruction)
{
''' + presentation + r'''
 return presentationCommand;
}
static void ShedBlockedSpeed(LivingMount::State& state, float& planarSpeed, float walkSpeed, float accel, HorseObstacle::Decision obstruction, float dt)
{
 struct { float animSpeedBase, mountAccel; } s_cfg{walkSpeed, accel};
 struct { struct { float speed; } planarMotion; } bank{{planarSpeed}}, *s_cur=&bank;
''' + blocked_shed + r'''
 planarSpeed = s_cur->planarMotion.speed;
}
int main()
{
 for(int blocked=0; blocked<2; ++blocked) {
  for(int steering=-1; steering<=1; ++steering) {
   LivingMount::Input command{1,0,0,static_cast<float>(steering),true,false,0,150};
   auto shown = Presentation(command,{blocked != 0});
   assert(command.forward == 1 && command.brake == 0 && command.sprint);
   assert(command.steer == steering && command.cap == 150);
   assert(shown.steer == command.steer && shown.reverse == command.reverse);
   assert(shown.forward == (blocked ? 0 : 1));
   assert(shown.brake == (blocked ? 1 : 0));
   assert(shown.sprint == !blocked);
   LivingMount::State state{};
   LivingMount::Params params{};
   params.topSpeed=200;params.acceleration=100;params.reverseSpeed=50;
   LivingMount::Step(state, params, command, 100, .05f);
   assert(state.speed > 0);
  }
 }
 Actor horse;
 for(mode=0; mode<3; ++mode) {
  alive=true;activeController=&controllerStorage;voices=continued=0;
  Cue(&horse,{true,true});
  assert(voices == 1 && continued == (mode == 0));
 }
 alive=true;activeController=&controllerStorage;voices=continued=0;
 Cue(&horse,{});
 assert(voices == 0 && continued == 1);
 //5-second stationary-wall simulation: blocked must enter once and never oscillate while forward is held
 {
  HorseObstacle::State obstacleState{};
  LivingMount::Params params{};
  params.topSpeed=708.75f;params.reverseSpeed=91.875f;params.acceleration=183.75f;
  params.turnRateDegrees=45.0f;params.runAnimationSpeed=216.7685f;params.runThreshold=140.0f;
  params.sprintAnimationSpeed=708.75f;params.sprintThreshold=420.0f;params.canterAnimationSpeed=336.0f;
  params.canterThreshold=260.0f;params.pivotRateDegrees=84.375f;
  LivingMount::State motion{};
  motion.speed=420.0f;motion.running=true;motion.cantering=true;motion.galloping=true;
  LivingMount::Input cmd{};
  cmd.forward=1;
  const float dt = 1.0f / 60.0f;
  const float walkSpeed = 91.875f;
  unsigned entries = 0, clears = 0;
  bool wasBlocked = false;
  HorseObstacle::Decision dec{};
  for (unsigned step = 1; step <= 300; ++step) {
   HorseTravel::Observation obs{};
   obs.generation = 1; obs.continuity = 1; obs.serial = step; obs.age = 0;
   obs.before.valid = obs.after.valid = true;
   obs.before.supported = obs.after.supported = true;
   obs.before.normal = {0, 0, 1};
   obs.before.dt = dt;
   obs.before.forwardSpeed = motion.speed;
   obs.before.commandDelta = {0, motion.speed * dt, 0};
   obs.before.position = {0, 0, 0};
   obs.after.position = {0, 0, 0};
   HorseObstacle::Input in{};
   in.generation = 1; in.continuity = 1; in.dt = dt; in.walkSpeed = walkSpeed;
   in.blockedSeconds = 0.25f; in.cooldownSeconds = 2.0f;
   in.enabled = true; in.forward = true; in.supported = true;
   dec = HorseObstacle::Step(obstacleState, in, &obs);
   bool nowBlocked = dec.phase == HorseObstacle::Phase::Blocked;
   if (nowBlocked && !wasBlocked) ++entries;
   if (!nowBlocked && wasBlocked) ++clears;
   wasBlocked = nowBlocked;
   float speed = motion.speed;
   ShedBlockedSpeed(motion, speed, walkSpeed, params.acceleration, dec, dt);
   LivingMount::Step(motion, params, cmd, walkSpeed, dt);
  }
  assert(entries == 1 && clears == 0 && wasBlocked);
  assert(motion.speed >= walkSpeed && motion.speed < walkSpeed + 10.0f);
  //once the rider steers off the wall and travel resumes, blocked clears cleanly
  {
   HorseTravel::Observation obs{};
   obs.generation = 1; obs.continuity = 1; obs.serial = 301; obs.age = 0;
   obs.before.valid = obs.after.valid = true;
   obs.before.supported = obs.after.supported = true;
   obs.before.normal = {0, 0, 1};
   obs.before.dt = dt;
   obs.before.forwardSpeed = motion.speed;
   obs.before.commandDelta = {0, motion.speed * dt, 0};
   obs.before.position = {0, 0, 0};
   obs.after.position = {0, motion.speed * dt, 0};
   HorseObstacle::Input in{};
   in.generation = 1; in.continuity = 1; in.dt = dt; in.walkSpeed = walkSpeed;
   in.blockedSeconds = 0.25f; in.cooldownSeconds = 2.0f;
   in.enabled = true; in.forward = true; in.supported = true;
   dec = HorseObstacle::Step(obstacleState, in, &obs);
   assert(dec.phase == HorseObstacle::Phase::Clear && !dec.presentationStopped);
  }
 }
 std::puts("HorseObstacleFeedback: player commands preserved, animation-only response, voice deletion/replacement gates and stationary-wall stability passed");
}
'''
with tempfile.TemporaryDirectory(prefix='horse-obstacle-feedback-') as directory:
    cpp = Path(directory) / 'feedback.cpp'
    executable = Path(directory) / 'feedback'
    cpp.write_text(fixture)
    subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie',
                    '-Wall', '-Wextra', '-Werror', '-I', str(root), str(cpp),
                    str(root / 'drivables/HorseObstacle.cpp'),
                    '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
