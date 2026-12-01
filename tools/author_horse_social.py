"""Author stationary attention/return on the actual horse and stowed tack."""
import hashlib
import json
import sys
from pathlib import Path
import bpy
from mathutils import Matrix

sys.path.insert(0, str(Path(__file__).resolve().parent))
from horse_affinity_scene import setup, smooth, rotate_world, snapshot, comp, ROOT, HORSE
from horse_motion_asset_fit import local_transforms
from render_horse_motion_studies import bake

WORK = ROOT / 'assets/work/horse-social'
MASK = ('Bip01 Ear L', 'Bip01 Ear R', 'Bip01 Neck2', 'Bip01 Head')


def main():
    WORK.mkdir(parents=True, exist_ok=True)
    horse, player, horse_meshes, player_meshes, base, _ = setup()
    for obj in [player, *player_meshes]:
        obj.hide_render = True
        obj.hide_set(True)
    idle = comp.import_kf(horse, str(HORSE/'life/horse_Idle_Neutral.kf'), sample_fps=960)
    base.update(comp.sample_basis(horse, idle, comp.frame_range(idle)[0]))
    stowed = comp.import_kf(horse, str(HORSE/'reins_stowed.kf'), sample_fps=960)
    base.update({n: p for n, p in comp.sample_basis(horse, stowed, comp.frame_range(stowed)[0]).items()
                 if n.startswith(('Reins_', 'DrvHorseRein'))})
    horse.animation_data.action = None
    clips = {}
    for family, seconds, degrees in [('Attend', 2.2, 12), ('Return', 3.2, 18)]:
        for side, direction in [('L', 1), ('R', -1)]:
            samples, poses = [], []
            for i in range(round(seconds*60)+1):
                t = i/60
                comp.apply_basis(horse, base)
                turn = smooth((t-.25)/.65)*(1-smooth((t-(seconds-.95))/.95))
                for bone, part in [('Bip01 Neck2', .68), ('Bip01 Head', .32)]:
                    rotate_world(horse, bone, direction*degrees*part*turn, 'Z')
                    rotate_world(horse, bone, -.8*part*turn, 'X')
                for ear, delay, amount in [('Bip01 Ear '+side, 0, -9),
                                         ('Bip01 Ear '+('R' if side=='L' else 'L'), .13, 5)]:
                    weight = smooth((t-delay)/.45)*(1-smooth((t-(seconds-.9))/.9))
                    rotate_world(horse, ear, direction*amount*weight, 'Y')
                transforms = local_transforms(horse)
                samples.append({'time': t, 'horse': {n: transforms[n] for n in MASK}})
                poses.append((t*30, Matrix.Identity(4), snapshot(horse)))
            name = family+'_'+side
            action = bake(horse, name+' authoring', poses)
            clips[name] = {'duration': seconds, 'mask': MASK, 'side': side,
                           'samples': samples, 'action': action.name}
    inputs = [HORSE/'skeleton.nif', HORSE/'horse_creature.nif',
              HORSE/'life/horse_Idle_Neutral.kf', HORSE/'reins_stowed.kf',
              Path(__file__), ROOT/'tools/horse_affinity_scene.py']
    report = {'units': 'one Blender unit per game unit', 'sample_hz': 60,
              'blender_version': bpy.app.version_string, 'clips': clips,
              'inputs': [{'path': str(p.relative_to(ROOT)), 'sha256': hashlib.sha256(p.read_bytes()).hexdigest()}
                         for p in inputs]}
    (WORK/'authoring.json').write_text(json.dumps(report, separators=(',', ':'))+'\n')
    horse.animation_data.action = bpy.data.actions['Return_L authoring']
    bpy.context.scene.frame_start, bpy.context.scene.frame_end = 0, 96
    bpy.context.scene.render.fps = 30
    bpy.context.scene.frame_set(36)
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK/'social.blend'))
    print('authored four stationary clips, four tracks each; no root/limb ownership')


if __name__ == '__main__':
    main()
