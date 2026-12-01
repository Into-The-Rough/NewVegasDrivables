"""Build isolated trot/canter care sources and private KF candidates."""
import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT/'assets/work/horse-moving-care-production'
FROZEN = ROOT/'assets/work/horse-moving-care'
GAITS = {'Trot': ('mtfastforward', .8), 'Canter': ('mtdodgeforward', 2/3)}


def sources(gait):
    return {
        'horse': ROOT/f'mod/meshes/drivables/hap_horse/locomotion/{GAITS[gait][0]}.kf',
        'rider': ROOT/f'mod/meshes/characters/_male/idleanims/drivables/horse_pack/SpecialIdle_DrvHorse_Rider_{gait}.kf'}


def identity(path):
    return {'path': path.relative_to(ROOT).as_posix(), 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}


def author(gait):
    import bpy
    from mathutils import Matrix, Quaternion
    import author_horse_moving_care as source
    folder = WORK/gait
    paths = sources(gait)
    source.WORK, source.FITTED = folder, FROZEN/'source-fitted.blend'
    source.HORSE_KF, source.RIDER_KF = paths['horse'], paths['rider']
    source.STRIDE, source.DURATION = GAITS[gait][1], 4.0
    source.FPS = 240 if gait == 'Canter' else 60
    class ProductionStudy(source.Study):
        def candidate(self, time):
            row = super().candidate(time)
            if gait == 'Canter':
                bone = self.rider.pose.bones['Bip01 Finger12.R']
                p, q, s = bone.matrix_basis.decompose()
                bone.matrix_basis = Matrix.LocRotScale(p, q.slerp(Quaternion((1, 0, 0, 0)), .5*row['weight']), s)
                bpy.context.view_layer.update()
                row['rider'] = source.snapshot(self.rider)
            return row

    study = ProductionStudy()
    study.build()
    report_path = folder/'authoring.json'
    report = json.loads(report_path.read_text())
    for name, old in list(report['actions'].items()):
        new = old.replace('Trot', gait)
        bpy.data.actions[old].name = new
        report['actions'][name] = new
    report.update(gait=gait, completion=3.2, neutral_by=3.04,
        scope=f'Paired {gait} care candidate with upper-spine lean, left-arm grip compensation and right-rein companion tracks; independent native admission and release gates.',
        tail='Advancing matching base from 3.04 through 4.0 seconds; completion at 3.2, native ease-out 0.2 seconds only over the same compatible base.',
        release_budget={'same_gait_left_wrist': .05, 'same_gait_left_hand_skin': .5,
                        'protected_seat_feet': .002},
        incompatible_release='Immediate paired detach for base identity, gait, curve, owner or safety change; no cross-gait fade.')
    report['gait_adjustment'] = 'Distal right index opens95% at full contact, retaining the proximal pinch, to clear native same-gait release.' if gait == 'Canter' else 'Approved Trot gesture unchanged; advancing base tail only.'
    for item in report['input_provenance']:
        if item['path'].endswith('/source-fitted.blend'):
            item.update(identity(FROZEN/'source-fitted.blend'))
    report['input_provenance'] += [identity(Path(__file__)), identity(ROOT/'mod/meshes/drivables/hap_horse/mtidle.kf')]
    report['limitations'] = [
        'One vanilla male outfit, straight level gait, phase-zero admission. Other bodies, curves and slopes require separate proof.',
        'Native paired ownership, layered phase clocks, admission and cancellation require runtime verification.',
        'Completed contact and same-gait release require independent actual-mesh checks before deployment.']
    report_path.write_text(json.dumps(report, separators=(',', ':'))+'\n')
    scene = bpy.context.scene
    scene.name = 'MovingCare'+gait
    scene['moving_care_scope'] = report['scope']
    scene.frame_set(round(1.5*source.FPS)+1)
    output = folder/f'MovingCare_{gait}.blend'
    bpy.ops.wm.save_as_mainfile(filepath=str(output))
    if gait == 'Canter': bpy.ops.render.render(write_still=True)
    for name in ('moving-care-trot.blend', 'moving-care-trot.blend1', 'source-fitted.blend'):
        path = folder/name
        if path.exists(): path.unlink()
    print('MOVING_CARE_PRODUCTION', gait, json.dumps(identity(output)), flush=True)


def export(gait):
    import io
    from pyffi.formats.nif import NifFormat as N
    import export_horse_moving_care as writer
    folder = WORK/gait
    document = json.loads((folder/'authoring.json').read_text())
    writer.TEMPLATES = sources(gait)
    output = folder/'exports'
    output.mkdir(exist_ok=True)
    report = {'scope': 'Staged production candidates; independent geometry/release gate required before copying to mod.',
              'source': identity(folder/f'MovingCare_{gait}.blend'),
              'authoring': identity(folder/'authoring.json'), 'builder': identity(Path(__file__)),
              'writer': identity(Path(writer.__file__)), 'completion': 3.2, 'duration': 4.0, 'clips': {}}
    for kind, label in (('horse', 'Reins'), ('rider', 'Rider')):
        blob, entry = writer.build(kind, document)
        data = N.Data()
        data.read(io.BytesIO(blob))
        data.roots[0].name = f'DrvHorseMovingCare_{label}_{gait}'.encode()
        buffer = io.BytesIO()
        data.write(buffer)
        path = output/f'{label}_{gait}.kf'
        path.write_bytes(buffer.getvalue())
        entry.update(identity(path))
        report['clips'][kind] = entry
    (output/'export-report.json').write_text(json.dumps(report, indent=2)+'\n')
    print('MOVING_CARE_EXPORTED', gait, json.dumps(report['clips']), flush=True)


if __name__ == '__main__':
    sys.path.insert(0, str(ROOT/'tools'))
    parser = argparse.ArgumentParser()
    parser.add_argument('--gait', choices=tuple(GAITS), action='append')
    parser.add_argument('--export', action='store_true')
    args = parser.parse_args(sys.argv[sys.argv.index('--')+1:] if '--' in sys.argv else sys.argv[1:])
    for gait in args.gait or GAITS:
        (export if args.export else author)(gait)
