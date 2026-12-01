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
 std::puts("HorseObstacleFeedback: player commands preserved, animation-only response, voice deletion/replacement gates passed");
}
'''
with tempfile.TemporaryDirectory(prefix='horse-obstacle-feedback-') as directory:
    cpp = Path(directory) / 'feedback.cpp'
    executable = Path(directory) / 'feedback'
    cpp.write_text(fixture)
    subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-O1', '-g',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie',
                    '-Wall', '-Wextra', '-Werror', '-I', str(root), str(cpp),
                    '-o', str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
