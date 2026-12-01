"""Native doubles and state observations for the complete production flight owner."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def block(source, marker):
    start = source.index(marker)
    opening = source.index('{', start)
    end, depth = opening + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def append_fov(fixture, core):
    if 'DrivingFov::WeaponImpulse()' not in core:
        return fixture
    owner = (ROOT / 'camera/DrivingFov.cpp').read_text()
    fixture += '\n#include "camera/DrivingFov.h"\nnamespace Drivables::DrivingFov { static State s_state;\n'
    fixture += block(owner, 'void WeaponImpulse()') + '\n}\n'
    fixture += '#define s_fovPunch Drivables::DrivingFov::s_state.punch\n'
    return fixture


def append_owner(fixture, core):
    replacements = {
        'MissileFlight s_missileFlights[ShipWeapons::kFlightCount];': '',
        'float s_missileTimer=0,s_mslCueTimer=0,s_missileRippleTimer=0,s_heading=0;':
            'float s_missileTimer=0,s_mslCueTimer=0,s_heading=0;',
        'float s_gunAim[3]={0,1,0},s_missileRippleDir[3]={};': 'float s_gunAim[3]={0,1,0};',
        'unsigned s_mountPhase=0,s_missileRippleCount=0,s_missileRippleShot=0;': 'unsigned s_mountPhase=0;',
        'UInt32 s_vehRefID=77,s_missileRippleHull=0,s_missileRippleWeapon=0,s_missileRippleTarget=0;':
            'UInt32 s_vehRefID=77;',
        'VertibirdHardpoints::Payload s_missileRipplePayload=VertibirdHardpoints::kGuided;': '',
        'kBackblastLow=1234': 'kBackblastLow=0xB60',
    }
    for old, new in replacements.items():
        assert fixture.count(old) == 1, old
        fixture = fixture.replace(old, new, 1)
    fixture += r'''
using UInt8=unsigned char;
#include "drivables/MissileFlightRuntime.h"
#include "drivables/MissileRideAccess.h"
struct NiAVObject {struct {NiVector3 translate;} m_transformWorld;};
UInt8* GetVehicleNode(TESObjectREFR* vehicle){static NiAVObject node;node.m_transformWorld.translate=vehicle->position;return (UInt8*)&node;}
UInt8* ObjectByName(UInt8* node,const char*){return node;}
const uintptr_t kAddr_GetObjectByName=(uintptr_t)&ObjectByName;
namespace SoundPlayback {
void SetPosition(SoundHandle& h,const NiVector3& p){SoundPosition(&h,p.x,p.y,p.z);}
void SetVolume(SoundHandle& h,float v){SoundVolume(&h,v);}
}
'''
    fixture = append_fov(fixture, core)
    fixture += 'namespace Drivables {\n' + block(core, '\tnamespace MissileRideAccess') + '\n}\n'
    owner = (ROOT / 'drivables/MissileFlightRuntime.cpp').read_text()
    fixture += '\n'.join(line for line in owner.splitlines() if not line.startswith('#include')) + '\n'
    fixture += 'namespace MissileFlightRuntime = Drivables::MissileFlightRuntime;\n'
    for legacy, owned in {
        's_missileFlights': 's_flights',
        's_missileRippleTimer': 's_rippleTimer',
        's_missileRippleDir': 's_rippleDir',
        's_missileRippleTarget': 's_rippleTarget',
        's_missileRippleHull': 's_rippleHull',
        's_missileRippleWeapon': 's_rippleWeapon',
        's_missileRippleCount': 's_rippleCount',
        's_missileRippleShot': 's_rippleShot',
        's_missileRipplePayload': 's_ripplePayload',
    }.items():
        fixture += 'auto& ' + legacy + '=Drivables::MissileFlightRuntime::' + owned + ';\n'
    fixture += block(core, '\tstatic void StopMissileFlights()\n\t{') + '\n'
    fixture += r'''
bool UpdateMissileFlights(TESObjectREFR*& vehicle,PlayerCharacter*& player,float dt){
 return MissileFlightRuntime::Update(vehicle,player,dt,CurrentShipPayload(),s_gunStowed,s_mountPhase!=0);
}
'''
    return fixture
