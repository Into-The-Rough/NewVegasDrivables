"""Run the fleet feature passes over the three army jeep shells."""
import json
import os
import subprocess
import sys
from pathlib import Path

if os.environ.get('PYTHONHASHSEED') != '0':
    os.execve(sys.executable, [sys.executable] + sys.argv, dict(os.environ, PYTHONHASHSEED='0'))

import add_vehicle_headlights as lights
import add_vehicle_headlamp_lenses as lenses
import fit_vehicle_lamp_lights as lamp_fit
import build_fleet_punctures as tyres
import build_fleet_dust as dust
import add_tow_hitches as hitches
import build_dynamic_wrecks as wrecks
from build_jeep_army import VARIANTS, BEAD

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'assets/work/jeep_army'
KEYS = tuple(VARIANTS.values())
DUSTED = ('JeepArmyBody', 'JeepArmyBonnetPanel', 'JeepArmyRearBumperPanel')
#ball 20 units behind the rear bumper face, at chassis rail height
HITCH = (-174.0, 33.0)


def model(key):
    return f'mod/meshes/drivables/{key}/{key}_onebody.nif'


def main():
    os.chdir(ROOT)
    report = json.loads((WORK / 'build_report.json').read_text())['live']
    upper, lower = report['lamps']
    tyres.SPECS.update({key: ('{wheel}_Tire', BEAD) for key in KEYS})
    punctures = {key: tyres.process(key) for key in KEYS}
    lights.LAMPS = {model(key): ((upper[0], upper[1]), (-upper[0], upper[1])) for key in KEYS}
    lenses.DISC_RADIUS = {key: round(upper[2], 1) for key in KEYS}
    lenses.CONE_SCALE.update({key: 0.8 for key in KEYS})
    sys.argv = sys.argv[:1]
    lights.main()
    lenses.main()
    dust.CARS.update({key: DUSTED for key in KEYS})
    sys.argv = [sys.argv[0], *KEYS, '--no-textures']
    dust.main()
    #the lamp fit casts against the finished shells
    lamp_fit.LAMPS.update({key: {'L': [tuple(upper), tuple(lower)]} for key in KEYS})
    for key in KEYS:
        lamp_fit.fit(key)
    subprocess.run([sys.executable, str(ROOT / 'tools/author_tyre_sparks.py'), *(str(ROOT / model(key)) for key in KEYS)],
                   check=True)
    for key in KEYS:
        hitches.apply(key, *HITCH, False)
    wrecks.rebuild('jeep_army', False)
    models = [model(key)[4:].replace('/', '\\') for key in KEYS] + ['meshes\\drivables\\jeep_army\\jeep_army_hulk.nif']
    subprocess.run([sys.executable, str(ROOT / 'tools/build_car_crush_assets.py'), *models], check=True)
    (WORK / 'punctures.json').write_text(json.dumps(punctures, indent=2) + '\n')


if __name__ == '__main__':
    main()
