"""Activate skips the grid fly-by, named on the banner as it is bound, and nobody leaves a held race ride with it."""
from pathlib import Path
import re
ROOT=Path(__file__).resolve().parents[1]
flat=lambda path:re.sub(r'\s+','',(ROOT/path).read_text())
show=flat('drivables/RacePresentation.cpp')
assert 'staticboolSkipHeld(){returnRideControls::ControlHeld(RideControls::kActivate);}' in show
assert 'Hints::KeyLabel(RideControls::Action::Exit,key,pad);snprintf(note,sizeof(note),pad?"(%s)TOSKIP":"%sTOSKIP",key);Showtime::Banner(course,detail,Showtime::Tone::Neutral,note);' in show
#activate is the exit key too, and the grid is held from the fly-by to GO: that is how long the seat is kept
main=flat('Drivables.cpp')
assert 'if(exitKey&&!s_prevExitKey&&!s_mountPhase&&!Racing::Hold(mount->refID)){' in main
assert 'if(exitKey&&!s_prevExitKey&&!s_mountPhase&&!Racing::Hold(veh->refID)){' in main
assert main.count('RideControls::Held(RideControls::Action::Exit)')==2
racing=flat('drivables/Racing.cpp')
assert 'boolHold(UInt32vehicle){if(s_phase!=Preparing&&s_phase!=Countdown)returnfalse;for(constauto&r:s_racers)if(r.vehicle==vehicle&&vehicle)returntrue;returnfalse;}' in racing
print('PASS race fly-by skip: activate alone, bound key on the banner, the seat kept until GO')
