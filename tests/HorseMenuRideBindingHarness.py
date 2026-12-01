"""A menu that leaves the world running keeps the horse ride bound, so the rider stays in the saddle."""
from pathlib import Path

root = Path(__file__).resolve().parents[1]
core = (root / 'Drivables.cpp').read_text()

start = core.index('bool horsePlaying =')
gate = core[start:core.index(';', start)]
assert 'ConfigMenu::IsOpen' not in gate, 'the f10 menu leaves the world running'
assert 'HorseCommandMenu::IsOpen' not in gate, 'the horse command menu leaves the world running'
for paused in ('currentMode == 1', '!ui->pipBoyMode', '!ConsoleIsOpen()', 'dt > 0', 'dt <= 0.1f'):
    assert paused in gate, paused
bind = core[start:start + 600]
assert 'HorseTravel::Bind(horsePlaying ? s_playerSession.vehRefID : 0)' in bind

update_start = core.index('static void UpdateLivingMount(')
update = core[update_start:core.index('MountSeat::Place(', update_start)]
assert 'HorseTravel::CurrentBinding(mountID, travelGeneration)' in update, \
    'the ride update and seat step run only while the ride is bound'

print('PASS horse menu ride binding')
