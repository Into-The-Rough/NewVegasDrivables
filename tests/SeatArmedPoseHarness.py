"""Seat parts: every seat clip a body sits on has its seat and arms parts or a recorded refusal, each part read back
(bones, priority, keys unchanged, engine nodes absent, no turn clip left), every male clip the engine can play on the
seat's bones and on the arm bones below the parts' priority, the pure rules compiled and run, and the runtime wiring."""
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import build_seat_armed_clips as tool  # noqa: E402
from bsa_archive import BSAReader  # noqa: E402

#what an arms part is made of, and what the seat part never keys
ARM_WORDS = ('Clavicle', 'UpperArm', 'Forearm', 'Hand', 'Finger', 'Thumb', 'Twist', 'Pauldron')
PARTS = ('Seat', 'Arms')


def squash(text):
    return re.sub(r'\s+', '', text)


def read(path):
    return (ROOT / path).read_text(encoding='utf-8-sig')


def block(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def sequence_of(raw):
    data = N.Data()
    data.read(io.BytesIO(raw))
    assert len(data.roots) == 1 and isinstance(data.roots[0], N.NiControllerSequence)
    return data.roots[0]


def track(interpolator):
    """Every rotation and translation a track holds, as stored: its static values, its keys or its control points."""
    r = interpolator.rotation
    out = {'static': (r.w, r.x, r.y, r.z), 'translation': tuple(interpolator.translation.as_list())}
    if isinstance(interpolator, N.NiBSplineInterpolator):
        out['kind'] = 'spline'
        out['rotations'] = [tuple(q) for q in interpolator.get_rotations()]
        out['translations'] = [tuple(t) for t in interpolator.get_translations()]
        out['times'] = (interpolator.start_time, interpolator.stop_time)
        out['tolerance'] = 2.0 * getattr(interpolator, 'rotation_multiplier', 0.0) / 32767 + 1e-6
        return out
    out['kind'] = 'keys'
    data = interpolator.data
    out['rotations'], out['translations'], out['tolerance'] = [], [], 1e-6
    if data and data.num_rotation_keys:
        out['type'] = data.rotation_type
        out['rotations'] = [(k.time, (k.value.w, k.value.x, k.value.y, k.value.z)) for k in data.quaternion_keys]
    if data and data.translations.num_keys:
        out['translations'] = [(k.time, k.value.as_list()) for k in data.translations.keys]
    return out


def rotations_of(t):
    return [r[1] for r in t['rotations']] if t['kind'] == 'keys' else t['rotations']


def same_quat(a, b, tolerance):
    a, b = np.array(a), np.array(b)
    return min(abs(a - b).max(), abs(a + b).max()) <= tolerance


def survey(arm_bones):
    """The highest priority any male clip outside the idles keys on the seat's bones and on the arms part's bones,
    every archive searched."""
    best = {'seat': (-1, None), 'arms': (-1, None)}
    for path in sorted(tool.DATA.glob('*.bsa')):
        if any(word in path.name for word in ('Sound', 'Voices', 'Textures')):
            continue
        archive = BSAReader(str(path))
        for name in archive.files:
            if not name.endswith('.kf') or not name.startswith('meshes\\characters\\_male\\') or '\\idleanims\\' in name:
                continue
            data = N.Data()
            data.read(io.BytesIO(archive.extract(name)))
            for root in data.roots:
                if not isinstance(root, N.NiControllerSequence):
                    continue
                for b in root.controlled_blocks:
                    bone = b.node_name.decode()
                    group = 'seat' if bone in tool.BONES else 'arms' if bone in arm_bones else None
                    if group and b.priority > best[group][0]:
                        best[group] = (b.priority, (name, bone))
    assert best['seat'][1] and best['arms'][1], 'no weapon clip read'
    return best


def check_track(path, name, got, was):
    """A part's track holds the source's values unchanged."""
    assert got['translations'] == was['translations'] and got['translation'] == was['translation'], (path, name)
    a, s = rotations_of(got), rotations_of(was)
    assert len(a) == len(s), (path, name)
    if got['kind'] == 'keys':
        assert [t for t, _ in got['rotations']] == [t for t, _ in was['rotations']]
        assert got.get('type') == was.get('type')
    assert all(same_quat(x, y, 1e-6) for x, y in zip(a, s)), (path, name, 'changed')
    assert same_quat(got['static'], was['static'], 1e-6) or max(abs(c) for c in was['static']) > 1e30, (path, name)


def assets():
    manifest = json.loads(tool.MANIFEST.read_text())
    assert manifest['seat_priority'] == tool.SEAT_PRIORITY and 'turn_priority' not in manifest
    assert manifest['bones'] == list(tool.BONES) and manifest['engine_nodes'] == list(tool.ENGINE_NODES)
    sources = tool.Sources()

    #every seat a body sits on is covered
    seats = tool.body_seats()
    assert seats, 'no body seat found in the config'
    covered = {row['source'].lower(): row for row in manifest['pairs'] + manifest['refused']}
    for seat in seats:
        model, _ = sources.model(seat['idle'])
        row = covered.get(model.lower())
        assert row, f'{seat} sits on {model}, which has no seat parts or refusal'
        assert f"{seat['idle']:08X}" in row['idles'] and f"{seat['vehicle']} seat {seat['seat']}" in row['seats'], seat
    assert manifest['pairs'], 'no seat parts'
    for row in manifest['refused']:
        sequence = sequence_of(sources.read(row['source'])[0])
        nonaccum = [b for b in sequence.controlled_blocks if b.node_name == b'Bip01 NonAccum']
        if 'NonAccum' in row['reason']:
            assert not nonaccum or nonaccum[0].priority <= 0, row['source']

    out = ROOT / 'mod/meshes' / tool.OUT_DIR
    listed = {ROOT / 'mod' / clip['path'] for row in manifest['pairs'] for clip in row['clips'].values()}
    assert set(out.glob('*.kf')) == listed, 'a part on disk is not in the manifest or the other way round'
    assert not [p for p in out.glob('*.kf') if p.stem.endswith(('_Left', '_Right', '_Centre'))], 'a turn clip is left'
    checked, arm_bones = 0, set()
    for row in manifest['pairs']:
        raw, _ = sources.read(row['source'])
        assert hashlib.sha256(raw).hexdigest() == row['source_sha256'], f"{row['source']} changed, rebuild its parts"
        source = sequence_of(raw)
        source_tracks = {b.node_name.decode(): b for b in source.controlled_blocks
                         if b.controller_type == b'NiTransformController'}
        body_bones = [name for name in tool.BONES if name in source_tracks]
        arms = [name for name in source_tracks if name not in tool.BONES and name not in tool.ENGINE_NODES]
        arm_bones |= set(arms)
        assert 'Bip01 NonAccum' in body_bones and source_tracks['Bip01 NonAccum'].priority > 0
        assert arms and all(any(w in n for w in ARM_WORDS) for n in arms), arms
        stem = Path(row['source'].replace('\\', '/')).stem
        assert set(row['clips']) == set(PARTS), row['clips'].keys()
        for part, clip in row['clips'].items():
            path = ROOT / 'mod' / clip['path']
            assert path.parent == out and path.name == f'{stem}_{part}.kf', path
            body = path.read_bytes()
            assert hashlib.sha256(body).hexdigest() == clip['sha256'], path
            seq = sequence_of(body)
            assert seq.name.decode() == f'DrvSeatArmed_{stem}_{part}'
            assert seq.cycle_type == source.cycle_type == N.CycleType.CYCLELOOP
            assert seq.start_time == 0 and seq.frequency == 1 and seq.stop_time == source.stop_time
            assert not seq.text_keys or seq.text_keys.num_text_keys == 0
            names = [b.node_name.decode() for b in seq.controlled_blocks]
            expected = arms if part == 'Arms' else body_bones
            assert names == expected == clip['tracks'], (path, names)
            assert not set(names) & set(tool.ENGINE_NODES)
            if part != 'Arms':
                assert not [n for n in names if any(word in n for word in ARM_WORDS)], (path, names)
            for b in seq.controlled_blocks:
                assert b.priority == tool.SEAT_PRIORITY and b.controller_type == b'NiTransformController', (path, b.node_name)
                assert isinstance(b.interpolator, type(source_tracks[b.node_name.decode()].interpolator))
                name = b.node_name.decode()
                check_track(path, name, track(b.interpolator), track(source_tracks[name].interpolator))
            checked += 1
    return checked, len(manifest['refused']), arm_bones


def priorities(arm_bones):
    best = survey(arm_bones)
    assert best['seat'][0] < tool.SEAT_PRIORITY <= 127, best
    assert best['arms'][0] < tool.SEAT_PRIORITY, best
    return best


def pure(tmp):
    for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        binary = Path(tmp) / f'seat-armed-{mode}'
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), *flags,
                        str(ROOT / 'tests/SeatArmedPoseHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


def wiring():
    header = read('drivables/SeatArmedPose.h')
    assert int(re.search(r'constexpr uint8_t kSeatPriority = (\d+);', header).group(1)) == tool.SEAT_PRIORITY
    assert 'kTurnPriority' not in header and 'Part::Left' not in header and 'TurnOf' not in header
    source = read('drivables/SeatArmedPose.cpp')

    def listed(name):
        start = source.index(name + '[] = {')
        return re.findall(r'"([^"]+)"', source[start:source.index('};', start)])
    assert listed('kBones') == list(tool.BONES) and listed('kEngineNodes') == list(tool.ENGINE_NODES)
    fmt = re.search(r'sprintf_s\(clip\.path, "([^"]+)"', source).group(1).replace('\\\\', '/')
    assert fmt.lower() == ('meshes/' + tool.OUT_DIR + '/%s_%s.kf').lower(), fmt
    assert 'sprintf_s(name, "DrvSeatArmed_%s_%s", clip.stem, Name(clip.part));' in source
    load = squash(block(source, 'static bool Load(Clip& clip)'))
    assert 'seq->controlledBlocks[i].priority==kSeatPriority' in load and '!strcmp(type,"NiTransformController")' in load
    assert 'seq->cycleType==NiControllerSequence::kCycle_Loop' in load
    assert 'Allowed(seq->idTags[i].m_kAVObjectName.Get(),clip.part)' in load
    update = squash(block(source, 'Change Update(Layer& layer'))
    assert 'seq->Deactivate(easeOut,false);layer.fading=true;returnChange::Lifted;' in update
    assert 'seq->Activate(kSeatPriority,true,1,easeIn)' in update and 'AddSequence(clone,s_clips[index].name,true)' in update
    assert 'if(layer.laid&&!Current(layer,actor))Forget(layer);' in update, 'a rebuilt skeleton drops the part state'
    assert update.index('Forget(layer);seq=nullptr;}') < update.index('if(!want)'), 'the wanted state is acted on after the forget pass'

    body = read('drivables/SeatedBody.cpp')
    update = squash(block(body, 'void Update(Pose& pose, Actor* actor, TESObjectREFR* vehicle'))
    assert 'MaintainIdle(pose,actor,HasExposedRider(session.cfg),dt);if(!RideContinuation::Current(continuation))return;KeepSeatParts(pose,actor);' in update
    keep = squash(block(body, 'static void KeepSeatParts(Pose& pose, Actor* actor)'))
    assert 'boolgun=(pose.armsManaged&&pose.armsWanted)||(pose.player&&process->GetWantsWeaponOut())||process->IsWeaponOut();' in keep
    assert 'Wantedwant=Want(pose.rootHeld&&!pose.refused,gun);' in keep
    assert 'boolfirst=KeepPart(pose,actor,pose.seatPart,Part::Seat,want.seat,0,kReleaseEase,idleClock,nullptr)==Change::Laid;' in keep
    assert 'NiControllerSequence*clock=Playing(pose.seatPart,actor);if(!clock)clock=idleClock;' in keep
    assert 'KeepPart(pose,actor,pose.armsPart,Part::Arms,want.arms,first?0:kEaseIn,kEaseOut,clock,clock);' in keep
    assert 'turnPart' not in body and 'turnPart' not in read('drivables/SeatedBody.h')
    part = squash(block(body, 'static SeatArmedPose::Change KeepPart('))
    assert 'LogBody(pose,actor,what);' in part and 'hasno%spart' in part
    drop = squash(block(body, 'static void DropParts(Pose& pose, Actor* actor, float ease)'))
    assert all(f'SeatArmedPose::Drop(pose.{p},actor,ease);' in drop for p in ('seatPart', 'armsPart'))
    end = squash(block(body, 'void End(Pose& pose, Actor* actor, bool living'))
    assert end.index('DropParts(pose,actor,living?SeatArmedPose::kReleaseEase:0);') < end.index('IdleCleanup::StopOwned')
    assert 'DropParts(pose,actor,0);' in squash(block(body, 'void Disarm(Pose& pose, Actor* actor)'))
    #once the seat part holds the body the seat clip waits out the whole time the gun is wanted or out
    idle = squash(block(body, 'static void MaintainIdle(Pose& pose'))
    assert 'boolgun=process->GetWantsWeaponOut()||process->IsWeaponOut();' in idle
    assert 'if(!exposedRider&&(pose.seatPart.laid?gun||pose.player:changing)){IdleCleanup::StopOwned(animData,pose.idleFormID);' in idle
    assert 'readyLogged' not in body and 'armed, seat clip playing' not in body
    seats = squash(read('drivables/SeatOccupancy.cpp'))
    assert 'if(!state.corpse){state.corpse=true;SeatedBody::Disarm(BodyOf(state),actor);' in seats
    assert 'SeatArmedPose::LayerseatPart,armsPart;' in squash(read('drivables/SeatedBody.h'))
    #a driver on a vanilla seat clip keeps both parts for as long as a gun is out under the posed right arm
    rider = read('drivables/RiderAnim.cpp')
    keep = squash(block(rider, 'static void KeepDriverSeatParts(Actor* pc, AnimData* animData)'))
    assert ('boolwant=IsPlayerRider(pc)&&s_seatedRiderIdleEverActive&&!CarAnim::Active(s_carAnim)'
            '&&HorseGunPose::RightArmRider();') in keep
    assert 'KeepDriverPart(pc,s_driverSeatPart,Part::Seat,want,idleClock,nullptr);' in keep
    assert 'NiControllerSequence*clock=Playing(s_driverSeatPart,pc);if(!clock)clock=idleClock;' in keep
    assert 'KeepDriverPart(pc,s_driverArmsPart,Part::Arms,want,clock,clock);' in keep
    part = squash(block(rider, 'static SeatArmedPose::Change KeepDriverPart('))
    assert 'SeatArmedPose::Update(layer,pc,s_seatedRiderIdleFormID,part,want,kEaseIn,kEaseOut,seed,follow,clip);' in part
    maintain = squash(block(rider, 'void MaintainSeatedRider(Actor* pc, float dt)'))
    assert maintain.index('KeepDriverSeatParts(pc,animData);') < maintain.index('SelectSteerIdle(pc,dt);')
    end = squash(block(rider, 'static void EndSeatedRider(Actor* pc, Actor* animated, bool restoreWeapon)'))
    assert end.index('if(s_cur==&s_playerSession)DropDriverSeatParts(pc);') < end.index('IdleCleanup::StopOwned')
    gun = squash(read('drivables/HorseGunPose.cpp'))
    assert 'boolRightArmRider(){returnUsesRightArmClips(s_mode)&&s_weaponID!=0;}' in gun
    project = read('DrivablesNVSE.vcxproj')
    assert '<ClCompile Include="drivables\\SeatArmedPose.cpp" />' in project
    assert '<ClInclude Include="drivables\\SeatArmedPose.h" />' in project


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        pure(tmp)
    wiring()
    print('seat parts: runtime wiring and constants passed')
    clips, refused, arm_bones = assets()
    print(f'seat parts: {clips} part clips read back against their sources, {refused} seat clips refused')
    best = priorities(arm_bones)
    for group, label in (('seat', 'the seat bones'), ('arms', 'the arm bones')):
        priority, (clip, bone) = best[group]
        print(f'seat parts: every male clip outside the idles keys {label} at {priority} or below ({clip} {bone}), '
              f'the parts at {tool.SEAT_PRIORITY}')
    print('seat parts: PASS')
