"""A rider's rounds pass their own living mount: filter sites, ray chain order, pair publication."""
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]

# every caller of the projectile result filter 0x9C2C80: the five AddImpact overrides and sub_9C0D80
OVERRIDE_SITES = (0x979543, 0x9AB9DE, 0x9B3CEE, 0x9B45AF, 0x9B899D)
RAY_SITE = 0x9C1228


def function(source, signature):
    begin = source.index(signature)
    end = source.index('{', begin) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[begin:end]


def squash(text):
    return re.sub(r'\s+', '', text)


def constant(source, name):
    match = re.search(name + r'\s*=\s*(0x[0-9A-Fa-f]+|\d+)', source)
    assert match, name
    return int(match.group(1), 0)


def check_module():
    shots = (ROOT / 'drivables/MountShots.cpp').read_text()
    assert constant(shots, 'kRaySite') == RAY_SITE
    init = squash(function(shots, 'void InitHooks()'))
    for site in OVERRIDE_SITES:
        assert 'ImpactFilterHook<0x%X>();' % site in init, hex(site)
    assert init.count('ImpactFilterHook<') == len(OVERRIDE_SITES)
    # nothing is patched until every site is still a call
    assert init.index('!=0xE8') < init.index('ImpactFilterHook<')
    # the chained target is published before the ray site is patched
    assert init.index('s_rayNext=kRaySite+5+*(SInt32*)(kRaySite+1);') < init.index('WriteRelCall(kRaySite')
    assert init.index('WriteRelCall(kRaySite') < init.index('s_installed=true;')

    own = squash(function(shots, 'static bool __cdecl OwnMount('))
    assert 's_rides.HorseForRider(shooter->refID)!=ref->refID' in own
    # worker threads reach the filter, the rule reads the lock-free pairs and nothing else
    for main_thread_only in ('LookupForm', 'ActorVehicle', 'VehicleInspectionAccess', 'Log('):
        assert main_thread_only not in own, main_thread_only

    thunk = squash(function(shots, 'static void RayFilterThunk()'))
    assert 'pushdwordptr[esp+0Ch]pushdwordptr[esp+8]callOwnMountaddesp,8' in thunk
    assert 'jmpdwordptr[s_rayNext]' in thunk
    for register in ('ebx', 'ebp'):
        assert register not in thunk, register

    # a round that struck the player's pair makes no pass-by sound, the rule reads the round's own impacts
    assert constant(shots, 'kPassBySite') == 0x9C18D5
    assert constant(shots, 'kImpactList') == 0x88
    struck = squash(function(shots, 'static bool __cdecl StruckPlayerPair('))
    assert 's_rides.HorseForRider(kPlayerRefID)' in struck
    assert 'id&&(id==kPlayerRefID||id==horse)' in struck
    for main_thread_only in ('LookupForm', 'ActorVehicle', 'VehicleInspectionAccess', 'Log('):
        assert main_thread_only not in struck, main_thread_only
    pass_by = squash(function(shots, 'static void PassByThunk()'))
    assert 'pushecxpushdwordptr[ebx+0Ch]callStruckPlayerPairaddesp,4popecx' in pass_by
    assert 'jmpdwordptr[s_passByNext]' in pass_by
    assert 'moveax,[esp+4]movdwordptr[eax],0FFFFFFFFhmovbyteptr[eax+4],0movdwordptr[eax+8],0ret10h' in pass_by
    assert init.index('s_passByNext=kPassBySite+5+*(SInt32*)(kPassBySite+1);') < init.index('WriteRelCall(kPassBySite')

    refresh = squash(function(shots, 'void Refresh()'))
    assert 'ActorRideFor(rider).livingMount' in refresh
    assert refresh.index('s_rides.Bind(') < refresh.index('s_rides.Unbind(')


def check_wiring():
    core = squash((ROOT / 'Drivables.cpp').read_text())
    assert '#include"drivables/MountShots.h"' in core
    # the ray site chains the hull shots thunk, which refuses a site that is not the engine's own call
    assert core.index('HullShots::InitHooks(s_mainThreadId);') < core.index('MountShots::InitHooks();')
    assert core.index('WorldClock::Begin();') < core.index('MountShots::Refresh();') < core.index('HordePerformance::UpdateTrace')
    assert 'MountShots::Reset();' in core
    project = (ROOT / 'DrivablesNVSE.vcxproj').read_text()
    for name in ('drivables\\MountShots.cpp', 'drivables\\MountShots.h'):
        assert name in project, name


def main():
    check_module()
    check_wiring()
    print('PASS own mount rule on all six filter sites, ray site chained behind hull shots, pairs published per frame')


if __name__ == '__main__':
    main()
