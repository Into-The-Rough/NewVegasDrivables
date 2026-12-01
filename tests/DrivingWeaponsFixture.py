"""Bind the production weapon control body into the older focused regression fixtures."""
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
from core_inventory import inventory


def function(source, name):
    span = next(f for f in inventory(source)['functions'] if f['short'] == name)
    return '\n'.join(source.splitlines()[span['start'] - 1:span['end']]) + '\n'


def legacy_control_source(source):
    if 'DrivingWeapons::Update(' not in source:
        return source
    owner = (ROOT / 'drivables/DrivingWeapons.cpp').read_text()
    update = function(owner, 'Update')
    body = update[update.index('{') + 1:update.rindex('\n\t\treturn true;')]
    body = body.replace('\n\t\tfloat dt = input.dt;', '')
    for name, binding in [('aiDriving', 's_aiDriving'), ('mountPhase', 's_mountPhase'),
                          ('vehicleID', 's_vehRefID'), ('heading', 's_heading'),
                          ('groundHeight', 's_weaponGroundHeight')]:
        body = body.replace('input.' + name, binding)
    body = re.sub(r'\bconfig\b', 's_cfg', body)
    body = re.sub(r'\bgunLoop\b', 's_cur->audio.sndGunFire', body)
    body = re.sub(r'\brecoil\b', 's_bounceVel', body)
    body = body.replace('Payload(s_cfg)', 'CurrentShipPayload()')
    body = body.replace('ShipPayloadWeapon(veh, s_cfg, payload)', 'ShipPayloadWeapon(veh, payload)')
    stage = function(source, 'UpdateDrivingWeapons')
    start = stage.index('\t\tDrivingWeapons::Input weapons = ')
    end = stage.index('s_cur->audio.sndGunFire, s_bounceVel)) return false;', start)
    end = stage.index('\n', end) + 1
    source = source.replace(stage, stage[:start] + body.lstrip('\n') + '\n' + stage[end:])
    source = source.replace('DrivingWeapons::Stowed()', 's_gunStowed')
    source = source.replace('DrivingWeapons::MissileCooldown()', 's_missileTimer')
    source = source.replace('DrivingWeapons::Payload(s_cfg)', 'CurrentShipPayload()')
    payload = function(owner, 'Payload').replace('Payload(const Config& config)', 'CurrentShipPayload()')
    payload = payload.replace('\tVertibirdHardpoints::Payload ', '\tstatic VertibirdHardpoints::Payload ', 1)
    weapon = function(owner, 'ShipPayloadWeapon').replace('const Config& config,\n\t\t', '')
    stores = function(owner, 'PayloadStores')
    fitted = function(owner, 'PayloadFitted').replace('PayloadFitted(const Config& config)', 'PayloadFitted(const Config&)')
    source += '\n' + re.sub(r'\bconfig\b', 's_cfg', payload + stores + fitted + weapon)
    return source
