"""The production ride stop runtime for the ai ride replays: its source without includes, set inside the fixture's own
Drivables namespace, and the stubs it reads past what a living-mount bank fixture already has."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def runtime():
	source = (ROOT / 'drivables/RideStopRuntime.cpp').read_text(encoding='utf-8')
	body = '\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
	assert body.count('namespace Drivables::RideStopRuntime {') == 1
	return body.replace('namespace Drivables::RideStopRuntime {', 'namespace RideStopRuntime {')


#the bank, config and form members the runtime reads
BANK = ('UInt8 aiDismountStage=0; float aiDismountTimer=0; RideStop::Plan aiStop; bool airborne=false; '
	'struct { bool rollover=false; } rolloverPose; struct { bool active=false; } hkRollover; '
	'struct { bool rear=false; } mountTemperament;')
CONFIG = ('unsigned fixedWing=0, boat=0, hoverBike=0, hopper=0, bicycle=0, motorcycle=0, deckPropulsion=0, tracked=0, '
	'differentialSteering=0; bool vtol=false;')
CONFIDENCE = 'struct { float GetActorValue(unsigned) { return 2; } } avOwner;'

SHIMS = r'''
enum { kAVCode_Confidence = 9 };
//a horse bank carries nobody past its rider and has no vehicle exit clip
namespace RideExit {
	unsigned Aboard() { return 0; }
	bool PassengerOut(const RideStop::Plan&, float) { return false; }
	float BeginDriverClip(const RideStop::Plan&) { return 0; }
	bool DriverClipPlaying() { return false; }
}
namespace Trailer { unsigned TrailerOf(unsigned) { return 0; } }
TESObjectREFR* ResolveVehicleRef(unsigned id) { return (TESObjectREFR*)LookupForm(id); }
bool HasExposedRider(const Config& c) { return c.livingMount; }
#define s_airborne (s_cur->airborne)
#define s_rollover (s_cur->rolloverPose.rollover)
#define s_hkRollover (s_cur->hkRollover)
'''
