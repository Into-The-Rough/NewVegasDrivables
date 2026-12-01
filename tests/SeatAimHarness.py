"""A seated shooter aims: the wanted aim from its gun and its target, the held aim slewing onto it, the trunk turned
about the pivot's up and the line's axis with each bone's parent held, the write idempotent over skipped frames, all
compiled and run against the vanilla chair seat part's own first frame; then the runtime wiring: the turn after the
scene publication, one pitch authority, the arc as the aim's reach, the fire gate and the evidence line."""
import io
import math
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np
from pyffi.formats.nif import NifFormat as N
from scipy.spatial.transform import Rotation

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
import build_seat_armed_clips as tool  # noqa: E402

CHAIN = ('Bip01 Spine', 'Bip01 Spine1', 'Bip01 Spine2', 'Bip01 Neck')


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


def first_rotation(interpolator):
    """The bone's rotation on the clip's first frame, (w, x, y, z), a clamped spline starts on its first control point."""
    if isinstance(interpolator, N.NiBSplineInterpolator):
        rotations = list(interpolator.get_rotations())
        if rotations:
            return tuple(rotations[0])
    elif interpolator.data and interpolator.data.num_rotation_keys and interpolator.data.rotation_type != 4:
        k = interpolator.data.quaternion_keys[0].value
        return (k.w, k.x, k.y, k.z)
    q = interpolator.rotation
    return (q.w, q.x, q.y, q.z)


def matrix(q):
    #standard rotation acting on column vectors, the layout NiMatrix33::cr holds
    return Rotation.from_quat([q[1], q[2], q[3], q[0]]).as_matrix()


def first_translation(interpolator):
    if isinstance(interpolator, N.NiBSplineInterpolator):
        translations = list(interpolator.get_translations())
        if translations:
            return tuple(translations[0])
    elif interpolator.data and interpolator.data.translations.num_keys:
        return tuple(interpolator.data.translations.keys[0].value.as_list())
    return tuple(interpolator.translation.as_list())


ARM = ('Clavicle', 'UpperArm', 'Forearm', 'Hand')
AIM_CLIP = 'characters\\_male\\2hraimis.kf'


def seat_pose(tmp):
    """The chair seat part's root and trunk on its first frame, the clavicles where the skeleton hangs them, and both
    arms and the gun as the two-handed rifle's iron sight aim holds them."""
    part = ROOT / 'mod/meshes' / tool.OUT_DIR / 'DynamicIdle_ChairSit_Seat.kf'
    data = N.Data()
    data.read(io.BytesIO(part.read_bytes()))
    blocks = {b.node_name.decode(): b for b in data.roots[0].controlled_blocks}
    raw, _ = tool.Sources().read('characters\\_male\\skeleton.nif')
    skeleton = N.Data()
    skeleton.read(io.BytesIO(raw))
    rest, parents, rest_rotation = {}, {}, {}

    def walk(node, parent):
        parents[node.name.decode()] = parent
        rest[node.name.decode()] = (node.translation.x, node.translation.y, node.translation.z)
        m = node.rotation
        #the engine holds the transpose of the grid pyffi reads
        rest_rotation[node.name.decode()] = np.array([[m.m_11, m.m_21, m.m_31], [m.m_12, m.m_22, m.m_32], [m.m_13, m.m_23, m.m_33]])
        for child in node.children:
            if isinstance(child, N.NiNode):
                walk(child, node.name.decode())
    walk(skeleton.roots[0], None)
    #the trunk is a chain under the root and the gun's clavicles hang off its last bone
    assert parents['Bip01 Spine'] == 'Bip01 NonAccum'
    assert [parents[b] for b in CHAIN[1:]] == list(CHAIN[:-1])
    assert parents['Bip01 L Clavicle'] == parents['Bip01 R Clavicle'] == CHAIN[-1]

    def floats(m):
        return '{' + ', '.join(f'{float(v):.9e}f' for v in m.flatten()) + '}'
    lines = [f'static const float kSeatRoot[9] = {floats(matrix(first_rotation(blocks["Bip01 NonAccum"].interpolator)))};',
             'static const float kSeatLocals[4][9] = {'
             + ', '.join(floats(matrix(first_rotation(blocks[b].interpolator))) for b in CHAIN) + '};',
             'static const float kLeftClavicle[3] = %s;' % floats(np.array(rest['Bip01 L Clavicle'])),
             'static const float kRightClavicle[3] = %s;' % floats(np.array(rest['Bip01 R Clavicle']))]
    raw, _ = tool.Sources().read(AIM_CLIP)
    aim = N.Data()
    aim.read(io.BytesIO(raw))
    tracks = {b.node_name.decode(): b.interpolator for b in aim.roots[0].controlled_blocks
              if b.controller_type == b'NiTransformController'}

    def local(name):
        it = tracks.get(name)
        q = first_rotation(it) if it else None
        rot = matrix(q) if q and max(abs(c) for c in q) < 1e30 else rest_rotation[name]
        tr = first_translation(it) if it else None
        tr = np.array(tr) if tr and max(abs(c) for c in tr) < 1e30 else np.array(rest[name])
        return floats(np.concatenate([rot.flatten(), tr]))
    for side in 'LR':
        chain = [f'Bip01 {side} {bone}' for bone in ARM]
        assert [parents[b] for b in chain] == [CHAIN[-1]] + chain[:-1], chain
    assert parents['Weapon'] == 'Bip01 R Hand'
    lines.append('static const float kAimArms[2][4][12] = {' + ', '.join(
        '{' + ', '.join(local(f'Bip01 {side} {bone}') for bone in ARM) + '}' for side in 'LR') + '};')
    lines.append(f'static const float kAimWeapon[12] = {local("Weapon")};')
    (Path(tmp) / 'seat_pose.inl').write_text('\n'.join(lines) + '\n')


def pure(tmp):
    seat_pose(tmp)
    for mode, flags in [('release', ['-O2']), ('sanitizers', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])]:
        binary = Path(tmp) / f'seat-aim-{mode}'
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(ROOT), '-I', tmp,
                        *flags, str(ROOT / 'tests/SeatAimHarness.cpp'), '-o', str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


#guns of every two-handed and one-handed kind the barrel definition must hold for
GUNS = ('meshes\\weapons\\2handautomatic\\servicerifle.nif', 'meshes\\weapons\\2handrifle\\scattergun.nif',
        'meshes\\weapons\\2handrifle\\huntingshotgun.nif', 'meshes\\weapons\\2handrifle\\caravanshotgun.nif',
        'meshes\\weapons\\2handrifle\\combatshotgun.nif', 'meshes\\weapons\\2handrifle\\leveractionshotgun.nif',
        'meshes\\weapons\\1handpistol\\sawedoffshotgun.nif')


def projection(node, axis, parent=None):
    """The furthest any vertex under node reaches along axis, in the gun root's frame."""
    m = node.rotation
    stored = [[m.m_11, m.m_12, m.m_13], [m.m_21, m.m_22, m.m_23], [m.m_31, m.m_32, m.m_33]]
    rotate = [[stored[c][r] for c in range(3)] for r in range(3)]
    shift = (node.translation.x, node.translation.y, node.translation.z)
    if parent:
        prot, pshift = parent
        rotate = [[sum(prot[r][k] * rotate[k][c] for k in range(3)) for c in range(3)] for r in range(3)]
        shift = tuple(pshift[r] + sum(prot[r][k] * shift[k] for k in range(3)) for r in range(3))
    best = -1e9
    if isinstance(node, (N.NiTriShape, N.NiTriStrips)) and node.data:
        for v in node.data.vertices:
            world = [shift[r] + rotate[r][0] * v.x + rotate[r][1] * v.y + rotate[r][2] * v.z for r in range(3)]
            best = max(best, sum(a * w for a, w in zip(axis, world)))
    if isinstance(node, N.NiNode):
        for child in node.children:
            if child is not None:
                best = max(best, projection(child, axis, (rotate, shift)))
    return best


def frame(node, parent):
    """A node's rotation and origin in its gun root's frame, as the engine holds them: the transpose of the grid pyffi reads,
    whose column 1 is then the fire axis 0xA59400 extracts."""
    m = node.rotation
    stored = [[m.m_11, m.m_12, m.m_13], [m.m_21, m.m_22, m.m_23], [m.m_31, m.m_32, m.m_33]]
    rotate = [[stored[c][r] for c in range(3)] for r in range(3)]
    shift = (node.translation.x, node.translation.y, node.translation.z)
    prot, pshift = parent
    return ([[sum(prot[r][k] * rotate[k][c] for k in range(3)) for c in range(3)] for r in range(3)],
            tuple(pshift[r] + sum(prot[r][k] * shift[k] for k in range(3)) for r in range(3)))


def find(node, name, parent, above):
    """The named node's frame and its parent's origin, searched through the gun's moving parts."""
    here = frame(node, parent)
    if node.name == name:
        return here, above
    for child in node.children if isinstance(node, N.NiNode) else ():
        if child is not None:
            hit = find(child, name, here, here[1])
            if hit:
                return hit
    return None


def barrels():
    """Each gun's projectile node: its fire axis, column 1 as WeaponFire writes it, runs along the gun from the node's
    parent to the node at the gun's far end, so the axis and that line agree within kBarrelTrust."""
    archive = tool.Sources()
    trust = float(re.search(r'kBarrelTrust = ([0-9.]+)f', read('drivables/SeatAimPolicy.h')).group(1))
    identity = ([[1, 0, 0], [0, 1, 0], [0, 0, 1]], (0.0, 0.0, 0.0))
    found = []
    for path in GUNS:
        raw, _ = archive.read(path[len('meshes\\'):])
        data = N.Data()
        data.read(io.BytesIO(raw))
        root = data.roots[0]
        hit = None
        for child in root.children:
            hit = hit or (child is not None and find(child, b'ProjectileNode', identity, (0.0, 0.0, 0.0)))
        assert hit, path
        (rotate, tip), base = hit
        axis = [rotate[r][1] for r in range(3)]
        line = [tip[r] - base[r] for r in range(3)]
        length = math.sqrt(sum(c * c for c in line))
        angle = math.degrees(math.acos(max(-1.0, min(1.0, sum(a * c for a, c in zip(axis, line)) / length))))
        assert angle < trust, (path, angle)
        #the node stands at the gun's far end along that axis, the muzzle
        reach = max(projection(child, axis) for child in root.children if child is not None)
        assert sum(a * c for a, c in zip(axis, tip)) >= 0.9 * reach, (path, reach)
        found.append((path.split('\\')[-1], round(angle, 1), round(sum(a * c for a, c in zip(axis, tip)), 1)))
    return found


def wiring():
    policy = read('drivables/SeatAimPolicy.h')
    start = policy.index('kChain[kBones]')
    chain = re.findall(r'\{"(Bip01 [^"]+)",', policy[start:policy.index('};', start)])
    assert tuple(chain) == CHAIN, chain
    assert 'Pelvis' not in policy[policy.index('kChain[kBones]'):policy.index('struct Angles')]
    for name, value in (('kRestTurn', 40.0), ('kSlewRate', 200.0), ('kFireTolerance', 8.0), ('kCorrectionLimit', 40.0),
                        ('kCorrectionTime', 0.5), ('kBarrelTrust', 20.0)):
        assert float(re.search(name + r' = ([-0-9.]+)f', policy).group(1)) == value, name
    assert 'kTrimYaw' not in policy and 'kTrimPitch' not in policy, 'the fixed trim is replaced by the correction'
    #the trunk never leans: no pitch share and no pitch term in its turn
    assert re.search(r'struct Bone \{\s*const char\* name;\s*float yaw;\s*\};', policy)
    turn = squash(block(policy, 'inline void Turn('))
    assert 'pitch' not in turn and 'M3turn=AxisAngle(0,0,1,yaw);' in turn
    assert 'Angles goal=barrel?Angles{applied.yaw-barrel->yaw,applied.pitch-barrel->pitch}:correction;'.replace(' ', '') in squash(block(policy, 'inline Angles Correct('))
    assert 'EngineAngle' not in policy and 'Limits' not in policy, 'the engine pitch feed is gone'
    #the arms and gun swing as one body about the clavicles' midpoint on the lateral axis, up to the named limits
    assert float(re.search(r'kArmRaise = ([0-9.]+)f', policy).group(1)) == 50.0
    assert float(re.search(r'kArmLower = ([0-9.]+)f', policy).group(1)) == 60.0
    assert re.search(r'kClavicles\[kArms\] = \{"Bip01 L Clavicle", "Bip01 R Clavicle"\};', policy)
    swing = squash(block(policy, 'inline void Swing('))
    assert 'M3swing=AxisAngle(std::cos(heading),std::sin(heading),0,pitchDegrees);M3local=Mul(Mul(Transpose(neck),swing),neck);' in swing
    #0x5F2630 tests base groups 17 to 22 for the aim family, 0x8B2B60 adds 3 for the iron sight form
    assert re.search(r'kGroupAim = 17, kGroupAimISDown = 22, kGroupAimIS = 20;', policy)
    fire_policy = read('drivables/SeatFirePolicy.h')
    assert float(re.search(r'kAimReach = ([0-9.]+)f', fire_policy).group(1)) == 100.0
    arc = squash(block(fire_policy, 'inline Arc InArc('))
    assert 'returnout>=-kInboardReach&&out<=kAimReach?Arc::Inside:Arc::Inboard;' in arc
    assert 'if(!ViewSide(lateral,yawDegrees))returnstd::fabs(out)<=kCentreHalfArc?Arc::Inside:Arc::Inboard;' in arc

    aim = read('drivables/SeatAim.cpp')
    #0x86EC9B calls 0x86FC60, which runs the actors' animation (0x974420/0x9746C0) and the scene's world pass (0xC50610)
    assert 's_publish.ReplaceCall(0x86EC9B,reinterpret_cast<UInt32>(AfterPublication));' in squash(aim)
    after = squash(block(aim, 'static int __fastcall AfterPublication('))
    assert after.index('s_publish.GetOverwrittenAddr())(main);') < after.index('SeatOccupancy::AfterAnimation();')
    apply = squash(block(aim, 'void Apply(State& state, NiNode* pivot, int view, NiAVObject* muzzle, bool stance, bool armed)'))
    assert 'if(!pivot||!Find(nodes,pivot))return;' in apply and 'if(trunk.skeleton!=pivot)trunk=Trunk();' in apply
    #the barrel is read once the turn is in the world transforms, never before
    assert 'floatleft=LeftTurn(view,state.applied.yaw),pitch=armed?state.applied.pitch:0.0f;' in apply
    assert 'Compose(trunk.written,nodes.rotations,&nodes.nonAccum->m_transformLocal.rotate.cr[0][0],left);' in apply
    #the arms swing about the neck as the trunk's turn leaves it, then the world transforms, then the barrel
    assert apply.index('Compose(trunk.written') < apply.index('Swing(trunk.arms,nodes.armRotations,nodes.armOffsets,NeckWorld(')
    assert apply.endswith('if(moved)UpdateSceneObject((UInt8*)nodes.bones[0]);state.source=ReadBarrel(pivot,muzzle,view,state.barrel);}')
    find = squash(block(aim, 'static bool Find(Nodes& nodes, NiNode* pivot)'))
    assert 'nodes.arms=clavicle&&clavicle->m_parent==nodes.bones[kBones-1]&&nodes.arms;' in find
    barrel = squash(block(aim, 'static Barrel ReadBarrel('))
    assert 'floataxis[3]={m.cr[0][1],m.cr[1][1],m.cr[2][1]}' in barrel and 'NiAVObject*gun=muzzle?muzzle->m_parent:nullptr;' in barrel
    assert 'local[c]=p.cr[0][c]*line[0]+p.cr[1][c]*line[1]+p.cr[2][c]*line[2];' in barrel
    step = squash(block(aim, 'void Step(State& state'))
    assert 'if(state.lineAge>kLineHold)state.lined=false;' in step and 'state.held=Slew(state.held,state.wanted,dt);' in step
    assert 'if(!gunUp||stance!=state.stanceKey)state.correction={};' in step
    assert 'boolread=gunUp&&state.stance&&state.source!=Barrel::None;state.correction=Correct(state.correction,state.applied,read?&state.barrel:nullptr,dt);' in step
    assert 'state.applied=Slew(state.applied,laid,dt);' in step
    assert 'Angleslaid{state.held.yaw+state.correction.yaw,ArmPitch(state.held.pitch+state.correction.pitch)};' in step
    assert '0x11E048C' not in aim and 'EngineLimits' not in aim
    assert 'if(pivot&&pivot==state.trunk.skeleton&&Find(nodes,pivot)&&Restore(state.trunk,nodes))UpdateSceneObject((UInt8*)nodes.bones[0]);' in squash(block(aim, 'void Clear('))
    assert 'boolarms=nodes.arms&&Unswing(trunk.arms,nodes.armRotations,nodes.armOffsets);' in squash(block(aim, 'static bool Restore('))
    assert 'Drivables::SeatAim::InitHooks();' in read('main.cpp')

    sights = read('drivables/SeatSights.cpp')
    #0x8BB650 Actor::SetIronSights, thiscall, three byte arguments, retn 0Ch
    assert 'ThisCall<void>(0x8BB650,actor,(UInt8)on,(UInt8)0,(UInt8)0);' in squash(sights)
    keep = squash(block(sights, 'void Keep(State& state, Actor* actor, bool settled, bool away, bool target, float dt)'))
    #only a settled body has its sights set, a draw or holster leaves the engine's flag alone, a gun put away clears it once
    assert 'if(settled){state.cleared=false;if(process->GetIsAiming()==target)return;SetIronSights(actor,target);' in keep
    assert 'if(!away||state.cleared)return;state.cleared=true;state.wanted=false;if(!process->GetIsAiming())return;SetIronSights(actor,false);' in keep
    assert 'BlendSequence' not in sights, 'the finished draw prod is gone'
    assert 'if(process&&!actor->GetDead()&&process->GetIsAiming())SetIronSights(actor,false);' in squash(block(sights, 'void Release('))

    body = read('drivables/SeatedBody.cpp')
    update = squash(block(body, 'void Update(Pose& pose, Actor* actor, TESObjectREFR* vehicle'))
    assert 'boolsettled=Shown(pose)&&pose.arms==(UInt8)SeatFirePolicy::Arms::Ready&&actor->lifeState==Actor::kLifeState_Restrained;' in update
    assert 'SeatAim::Step(pose.aim,pose.armsManaged&&pose.armsWanted&&Shown(pose),ViewOf(pose),StanceOf(actor),dt);SeatSights::Keep(pose.sights,actor,settled,pose.arms==(UInt8)SeatFirePolicy::Arms::Away,pose.aim.lined,dt);' in update
    #the engine's own aim pitch, 0x9295C0 from rotation.x, stays at the plain aim: its up and down clips pitch only the
    #spine the seat part owns, so the seat keeps rotation.x at 0 through 0x575700 and the arms swing instead
    assert 'SetAngleZ(actor,0,0,session.heading);' in update and '0x9295C0' not in body
    apply_aim = squash(block(body, 'void ApplyAim(Pose& pose, Actor* actor)'))
    assert 'if(!actor||!Shown(pose)||actor->GetDead()||actor->lifeState==Actor::kLifeState_Unconscious)return;' in apply_aim
    assert 'boolstance=animData&&process->IsWeaponOut()&&process->GetCurrentAction()==kAnimAction_None&&SeatAimPolicy::AimGroup(animData->animGroupIDs[AnimData::kSequence_Weapon]);' in apply_aim
    assert 'boolarmed=(pose.player||(pose.armsManaged&&pose.armsWanted))&&process&&process->IsWeaponOut();SeatAim::Apply(pose.aim,LivePivot(pose,actor),ViewOf(pose),actor->GetProjectileNode(),stance,armed);' in apply_aim
    disarm = squash(block(body, 'void Disarm(Pose& pose, Actor* actor)'))
    reading = squash(block(body, 'SeatAimPolicy::Reading Aim(Pose& pose, const SeatAimPolicy::Angles* line)'))
    assert 'reading.onLine=SeatAimPolicy::OnLine(reading.source!=SeatAimPolicy::Barrel::None?reading.barrel:reading.held,reading.wanted);' in reading
    assert 'SeatAim::Clear(pose.aim,LivePivot(pose,actor));' in disarm and 'SeatSights::Release(pose.sights,nullptr);' in disarm
    end = squash(block(body, 'void End(Pose& pose, Actor* actor, bool living'))
    assert 'SeatAim::Clear(pose.aim,LivePivot(pose,actor));' in end and 'SeatSights::Release(pose.sights,living?actor:nullptr);' in end
    assert 'if(arms==Arms::Ready)ArmSequenceTrace::Log(actor,"attheendofitsdraw");' in squash(block(body, 'static void HoldArms(Pose& pose'))
    assert 'returnSeatFirePolicy::ViewSide(pose.seatLocal.y,pose.yaw);' in squash(body)
    seats = squash(read('drivables/SeatOccupancy.cpp'))
    after = squash(block(read('drivables/SeatOccupancy.cpp'), 'void AfterAnimation()'))
    assert 'if(SaveLoadWindowOpen())return;' in after and 'seat->corpse||seat->suspended' in after
    assert 'SeatedBody::ApplyAim(body,body.guard.Resolve());' in after
    assert 'reading=SeatedBody::Aim(BodyOf(state),line);' in seats

    fire = read('drivables/SeatFire.cpp')
    seat = squash(block(fire, 'static bool UpdateSeat('))
    assert 'SeatOccupancy::Aim(ride.vehicleID,seat-1,nullptr,reading);' in seat
    assert 'boollined=TargetLine(ride,*s,info,eye,line);' in seat
    #the gate reads the barrel, the chest only when the barrel was not read
    assert 'if(!lined||!reading.onLine)returntrue;returnShoot(ride,*s,actor,weap,info,eye,reading,token);' in seat
    #the aim is logged once a second while a target is held, whether or not a round leaves
    assert 'if(lined&&(s->aimClock-=dt)<=0){s->aimClock=kAimLogEvery;LogAim(ride,*s,actor,reading,false);}' in seat
    assert 'ArmSequenceTrace::Log(actor,"asecondafteritsfirstshot");' in seat
    line = squash(block(fire, 'static bool TargetLine('))
    assert 'line={Outboard(info.seatY,info.seatYaw,dir),Elevation(dir)};' in line
    log = squash(block(fire, 'static void LogAim('))
    assert 'floatafter=read?Between(r.barrel,r.wanted):-1;' in log and 'floatbefore=read?Between(raw,r.wanted):-1;' in log
    assert 'if(shot){if(s.aimLogTarget==s.targetID&&std::fabs(after-s.aimLogError)<kLogStep)return;' in log
    shoot = squash(block(fire, 'static bool Shoot('))
    assert 'LogAim(ride,s,shooter,reading,true);if(s.traceTarget!=targetID){s.traceTarget=targetID;s.traceTimer=1.0f;ArmSequenceTrace::Log(shooter,"atitsfirstshot");}' in shoot
    trace = squash(read('drivables/ArmSequenceTrace.cpp'))
    assert 'NiTArray<NiControllerSequence*>&sequences=manager->sequences;' in trace and 'seq->state==NiControllerSequence::kState_Inactive' in trace
    project = read('DrivablesNVSE.vcxproj')
    for item in ('<ClCompile Include="drivables\\SeatAim.cpp" />', '<ClInclude Include="drivables\\SeatAim.h" />',
                 '<ClInclude Include="drivables\\SeatAimPolicy.h" />', '<ClCompile Include="drivables\\SeatSights.cpp" />',
                 '<ClInclude Include="drivables\\SeatSights.h" />', '<ClCompile Include="drivables\\ArmSequenceTrace.cpp" />',
                 '<ClInclude Include="drivables\\ArmSequenceTrace.h" />'):
        assert item in project, item


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        pure(tmp)
    wiring()
    print('seat aim: runtime wiring passed')
    for name, angle, tip in barrels():
        print(f'seat aim: {name} projectile node {tip} along the gun, fire axis {angle} degrees off the line from its parent node')
    print('seat aim: PASS')
