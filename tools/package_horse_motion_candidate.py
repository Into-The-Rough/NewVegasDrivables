"""Freeze the checked native comparison assets and their measured provenance."""
import hashlib
import json
import shutil
from pathlib import Path

from horse_motion_sources import ROOT,SOURCE,SOURCE_COMMIT


def main():
    work=ROOT/'build/horse-motion-implementation'
    target=ROOT/'assets/game/horse-motion-native-candidate'
    staged=work/'full-staged'
    reports=['roundtrip.json','shared-tack-roundtrip.json','tack-roundtrip.json','reins-native-contract.json',
             'reins-roundtrip.json','reins-blends.json','boot-ring-fit.json','stirrup-fit.json','hoof-support-roundtrip.json',
             'sprint-phase-alignment.json','arm-contract.json','arm-bend.json','arm-blends.json']
    arms=json.loads((work/'arm-bend.json').read_text())
    assert len(arms)==17 and all(v['after_minimum_bend']>-.05 and v['maximum_hand_change']<.05 for v in arms.values())
    assert min(json.loads((work/'arm-blends.json').read_text()).values())>-.05
    arm_contract=json.loads((work/'arm-contract.json').read_text())
    reins=json.loads((work/'reins-roundtrip.json').read_text())
    assert len(reins)==17 and all(r['grip_contact']<.1 and r['body_clearance']>0 and r['handoff_clearance']>0 for r in reins.values())
    boots=json.loads((work/'boot-ring-fit.json').read_text())
    assert boots['native_reimport'] and len(boots['clips'])==17 and len(boots['blends'])==7
    assert min(v['minimum_surface_distance'] for kind in ('clips','blends') for v in boots[kind].values())>-.05
    assert max(v['maximum_tread_gap'] for kind in ('clips','blends') for v in boots[kind].values())<1.25
    files=sorted(p for p in (staged/'meshes').rglob('*') if p.is_file())
    assert len(files)==42 and all(p.suffix in ('.kf','.nif') for p in files)
    manifest={'status':'native canter comparison; user playback acceptance pending','source_commit':SOURCE_COMMIT,'files':[],'evidence':{}}
    for path in files:
        relative=path.relative_to(staged);source=SOURCE/relative;output=target/relative
        if path.stem in arm_contract:
            assert hashlib.sha256(path.read_bytes()).hexdigest()==arm_contract[path.stem]['after_sha256']
        output.parent.mkdir(parents=True,exist_ok=True);shutil.copy2(path,output)
        manifest['files'].append({'path':relative.as_posix(),'sha256':hashlib.sha256(path.read_bytes()).hexdigest(),
                                  'source_sha256':hashlib.sha256(source.read_bytes()).hexdigest() if source.exists() else None})
    for name in reports:
        output=target/'evidence'/name;output.parent.mkdir(parents=True,exist_ok=True)
        output.write_text((work/name).read_text())
        manifest['evidence'][name]=hashlib.sha256(output.read_bytes()).hexdigest()
    (target/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    print('packaged',len(files),'native assets and',len(reports),'evidence reports')


if __name__=='__main__':main()
