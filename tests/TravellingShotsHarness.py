"""Travelling rounds on a hull: shot line, routing table, bone records and listener slot wiring."""
import os
import re
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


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


def run_policy():
    with tempfile.TemporaryDirectory(prefix='travelling-shots-') as tmp:
        for name, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined',
                                                                  '-fno-sanitize-recover=all', '-fno-omit-frame-pointer'])]:
            binary = Path(tmp) / name
            subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra',
                '-include', str(ROOT / 'tests/msvc_compat.h'), '-I', str(ROOT), *flags,
                str(ROOT / 'tests/TravellingShotsHarness.cpp'), '-o', str(binary)], check=True)
            subprocess.run([str(binary)], check=True)


def check_wiring():
    shots = (ROOT / 'drivables/TravellingShots.cpp').read_text()
    assert constant(shots, 'kListenerImpactMaterial') == 0x24
    assert constant(shots, 'kVtblAddImpact') == 0x32C
    assert constant(shots, 'kProjectileController') == 0x9306D0
    assert constant(shots, 'kControllerFilter') == 0x70C440
    for gone in ('kListenerSlot', 'ContactHook', 'SafeWrite32', 'ShotTrace'):
        assert gone not in shots, gone

    flat = squash(shots)
    init = squash(function(shots, 'void InitHooks(UInt32)'))
    installed = init.index('HullShots::Installed()')
    assert init.count('ReplaceCall') == 1 and 'WriteRelJump' not in init and 'WriteRelCall' not in init

    assert constant(shots, 'kImpactPassSite') == 0x86F719
    assert constant(shots, 'kImpactList') == 0x88
    assert constant(shots, 'kHasImpacted') == 0x90
    assert constant(shots, 'kMissileHitMode') == 0x150
    assert constant(shots, 'kFreeImpact') == 0x9B3490
    assert constant(shots, 'kPopImpact') == 0x63F7B0
    assert 'usingImpactPassFn=void(__thiscall*)(void*,float);' in flat
    assert installed < init.index('InitializeCriticalSection(&s_lock);') < init.index('impactPass.ReplaceCall(kImpactPassSite,(UInt32)ImpactPassHook)')
    assert init.index('impactPass.ReplaceCall(kImpactPassSite') < init.index('s_lockReady=true;')

    refresh = squash(function(shots, 'void Refresh()'))
    assert refresh.index('VehicleInspectionAccess::DrivenVehicles(') < refresh.index('OneBody::IsHull(rides[i])')
    note = squash(function(shots, 'void NoteImpact('))
    assert note.startswith('voidNoteImpact(') and 'if(!s_lockReady||s_settling||' in note and '!Driven(ref->refID))return;' in note
    assert note.index('EnterCriticalSection(&s_lock);') < note.index('s_pending[s_pendingCount++]=entry;') < note.index('LeaveCriticalSection(&s_lock);')
    assert 's_frame.load(std::memory_order_acquire)' in note and '*(void*const*)(bytes+kImpactList)' in note

    current = squash(function(shots, 'static Projectile* Current('))
    for check in ['if(form!=(TESForm*)entry.projectile)returnnullptr;',
                  'if(projectile->IsDeleted()||entry.projectile[kHasImpacted])returnnullptr;',
                  'if(*(constvoid*const*)(entry.projectile+kImpactList)!=entry.record)returnnullptr;']:
        assert check in current, check

    settle = squash(function(shots, 'static void Settle('))
    assert settle.index('Current(entry)') < settle.index('RunProbe(projectile,hull,entry.position,probe)')
    assert 'Decide(true,true,own,probe.budgetExceeded,probe.solid,probe.bone)' in settle
    swap = settle[settle.index('caseRoute::Occupant:'):settle.index('caseRoute::Pass:')]
    order = ['ThisCall<void>(kFreeImpact,entry.record,1);', 'ThisCall<void>(kPopImpact,(UInt8*)projectile+kImpactList);',
             '*(UInt32*)((UInt8*)projectile+kMissileHitMode)=entry.hitMode;', 'if(Redirect(projectile,hull,probe))return;',
             'addImpact(projectile,hull,&entry.position,&entry.normal,entry.collidable,entry.key,entry.material);']
    assert all(step in swap for step in order), swap
    assert [swap.index(step) for step in order] == sorted(swap.index(step) for step in order)
    assert 'Redirect(' not in settle[settle.index('caseRoute::Pass:'):]

    pass_hook = squash(function(shots, 'static void __fastcall ImpactPassHook('))
    assert pass_hook.index('EnterCriticalSection(&s_lock);') < pass_hook.index('s_pendingCount=s_overflow=0;') < pass_hook.index('LeaveCriticalSection(&s_lock);')
    assert pass_hook.index('s_settling=true;') < pass_hook.index('if(batch[i].frame==frame)Settle(batch[i]);') < pass_hook.index('s_settling=false;')
    assert pass_hook.index('s_frame.store(frame+1') < pass_hook.index('s_impactPass(manager,seconds);')
    assert pass_hook.endswith('s_impactPass(manager,seconds);}')

    impacts = squash((ROOT / 'drivables/ProjectileImpactHooks.cpp').read_text())
    hit_mode = 'ifconstexpr(I==4)hitModeBefore=*(constUInt32*)((constUInt8*)proj+kMissileHitMode);'
    original = 'boolr=s_origAddImpact[I](proj,ref,pos,normal,collidable,unk,mat);'
    queued = 'ifconstexpr(I==4)if(r)TravellingShots::NoteImpact(proj,ref,pos,normal,collidable,unk,mat,hitModeBefore);'
    assert impacts.index(hit_mode) < impacts.index(original) < impacts.index(queued)
    assert 'constexprUInt32kMissileHitMode=0x150;' in impacts

    redirect = squash(function(shots, 'static bool Redirect('))
    assert '*(AddImpactFn*)(*(UInt8**)projectile+kVtblAddImpact)' in redirect
    assert 'kListenerImpactMaterial)' in redirect and 'probe.collidable,(UInt32)probe.shapeKey,kListenerImpactMaterial' in redirect
    assert 'usingAddImpactFn=bool(__thiscall*)(Projectile*,TESObjectREFR*,constNiVector3*,constNiVector3*,constvoid*,UInt32,UInt32);' in flat

    probe = squash(function(shots, 'static void RunProbe('))
    assert probe.index('VehicleDriver(') < probe.index('kCastPick')
    assert probe.index('MakeShotLine(') < probe.index('kCastPick') < probe.index('pick.budgetExceeded')
    assert probe.index('pick.budgetExceeded') < probe.index('SealedCab::RayContact(')
    assert probe.index('SealedCab::RayContact(') < probe.index('HullShots::BoneHit(')
    assert 'SealedCab::RayContact(projectile,hull,from,contactOnLine,hits,fraction,&probe.occupantID)' in probe
    assert 'LastShapeKey(hit)' in probe and 'HitRoot(hit)' in probe

    core = squash((ROOT / 'Drivables.cpp').read_text())
    sealed = core.index('SealedCab::InitHooks(s_mainThreadId);')
    hull = core.index('HullShots::InitHooks(s_mainThreadId);')
    travelling = core.index('TravellingShots::InitHooks(s_mainThreadId);')
    assert sealed < hull < travelling
    assert core.index('WorldClock::Begin();TravellingShots::Refresh();') < core.index('HordePerformance::UpdateTrace')
    assert '#include"drivables/TravellingShots.h"' in core

    hull_shots = (ROOT / 'drivables/HullShots.cpp').read_text()
    hull_init = squash(function(hull_shots, 'void InitHooks(UInt32 mainThreadId)'))
    assert hull_init.index('WriteRelCall(kResultFilterSite') < hull_init.index('s_installed=true;')
    assert 'BoneHit(hits,refID,afterFraction)' in squash(function(hull_shots, 'float BoneHitDistance('))
    assert 'NearestBoneHit(' in squash(function(hull_shots, 'const UInt8* BoneHit('))

    cab = squash(function((ROOT / 'drivables/SealedCab.cpp').read_text(), 'bool RayContact('))
    assert cab.count('*occupantOut=') == 2
    assert cab.index('boolopen=CabOpen(solid,bone);') < cab.rindex('*occupantOut=')

    project = (ROOT / 'DrivablesNVSE.vcxproj').read_text()
    for name in ('drivables\\TravellingShots.cpp', 'drivables\\TravellingShots.h', 'drivables\\TravellingShotPolicy.h'):
        assert name in project, name


def main():
    run_policy()
    check_wiring()
    print('PASS travelling shot line, routing table, bone records, worker hull impacts queued and settled before the impact pass')


if __name__ == '__main__':
    main()
