"""Recover immutable stance inputs from the accepted Git package."""
import hashlib
import json
from pathlib import Path
import subprocess

ROOT=Path(__file__).resolve().parents[1]
REVISION='0d59f435'


def main():
    work=ROOT/'build/horse-stance-inertia'
    rows=[]
    for package in ('horse-motion-native-candidate','horse-life'):
        base='assets/game/'+package+'/'
        manifest=json.loads(subprocess.check_output(['git','show',REVISION+':'+base+'manifest.json'],cwd=ROOT))
        for row in manifest['files']:
            path=work/'baseline'/row['path']
            if not path.exists():
                content=subprocess.check_output(['git','show',REVISION+':'+base+row['path']],cwd=ROOT)
                assert hashlib.sha256(content).hexdigest()==row['sha256']
                path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(content)
            assert hashlib.sha256(path.read_bytes()).hexdigest()==row['sha256']
            rows.append({'path':row['path'],'sha256':row['sha256']})
    (work/'baseline/manifest.json').write_text(json.dumps({'revision':REVISION,'files':rows},indent=2)+'\n')
    selection=ROOT/'docs/horse-stance-inertia/stance-selection.json'
    (work/'stance-selection.json').write_bytes(selection.read_bytes())
    from expand_horse_motion_imports import expand
    for row in rows:
        if row['path'].endswith('.kf'):expand(work/'baseline'/row['path'])
    print('preserved',len(rows),'accepted files from',REVISION)


if __name__=='__main__':main()
