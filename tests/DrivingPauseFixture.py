"""Compile the pause owner inside existing fixtures, retaining their assertions."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def strip(source):
    return '\n'.join(line for line in source.splitlines()
                     if not line.startswith(('#include', '#pragma')))


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def world_clock():
    """The world clock's gates read from the ui each fixture passes to Prepare."""
    return r'''
#include "drivables/WorldClockPolicy.h"
static bool pauseFreeze = false;
static float pauseSeconds = 1.0f / 60, pauseStepped = 0;
namespace Drivables::WorldClock {
 template<class Ui> bool HeldFor(const Ui* ui)
 {
  WorldClockPolicy::Gates gates;
  gates.present = ui != nullptr;
  gates.mode = ui ? ui->currentMode : 0;
  gates.pipBoy = ui ? ui->pipBoyMode : 0;
  gates.freeze = pauseFreeze;
  gates.secondsPassed = pauseSeconds;
  return WorldClockPolicy::GatesHold(gates);
 }
 float Stepped() { return pauseStepped; }
}
'''


def pause_source():
    """DrivingPause.cpp without includes, its world check reading the fixture's ui."""
    body = strip((ROOT / 'drivables/DrivingPause.cpp').read_text())
    assert body.count('WorldClock::Held()') == 1
    return body.replace('WorldClock::Held()', 'WorldClock::HeldFor(ui)')


def owner(core, pause_only=False):
    if 'DrivingPause::Prepare(' not in core:
        return ''
    code = strip((ROOT / 'drivables/DrivingPause.h').read_text())
    code += '\n#include "tests/DrivingPausePhysicsFixture.h"\n' + world_clock()
    if pause_only:
        code += '\nnamespace Drivables { TESObjectREFR* ResolveVehicleRef(UInt32) { return nullptr; } }\n'
    code += '\nnamespace Drivables::NpcEngineAudio { void Pause(unsigned, float) {} }\n'
    body = pause_source()
    if pause_only:
        body = body[:body.index('\n\t\tif (s_paused)')] + '\n return true;\n}\n}\n'
    else:
        code += '\nnamespace Drivables::ArenaLoans { bool MayFollow(unsigned, PlayerCharacter*) { return true; } }\n'
        code += '\nnamespace Drivables {\n' + block(core, 'namespace DrivingPauseAccess\n' if 'namespace DrivingPauseAccess\n' in core else 'namespace DrivingPauseAccess {') + '\n}\n'
        code += '\nnamespace Drivables { TESObjectREFR* ResolveVehicleRef(UInt32) { return ::ResolveVehicleRef(); } }\n'
    code += '\n' + body + '\nusing namespace Drivables;\n'
    return code


def aliases():
    return '''
#define s_menuPaused Drivables::DrivingPause::s_paused
#define s_menuPlayerPos Drivables::DrivingPause::s_playerPosition
#define s_menuPlayerCellID Drivables::DrivingPause::s_playerCellID
#define s_travelResetDelay Drivables::DrivingPause::s_travelDelay
'''
