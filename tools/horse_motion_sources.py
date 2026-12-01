"""Frozen input paths; running an exporter must never consume its deployed output."""
from pathlib import Path

ROOT=Path(__file__).resolve().parents[1]
SOURCE=ROOT/'build/horse-motion-implementation/baseline/source'
SOURCE_COMMIT='62525d01cc744d304ccfb7c06f3f1b43a9061dd7'


def prepare():
    import hashlib
    import json
    import subprocess
    import zipfile
    baseline=SOURCE.parent
    manifest_path=baseline/'manifest.json'
    if not manifest_path.exists():manifest_path=ROOT/'assets/game/horse-motion-canter-candidate/baseline-manifest.json'
    manifest=json.loads(manifest_path.read_text())
    archive=zipfile.ZipFile(baseline/'installed.zip') if (baseline/'installed.zip').exists() else None
    try:
        for entry in manifest['files']:
            relative=Path(entry['path'])
            if relative.parts[0]!='meshes':continue
            contents=archive.read(relative.as_posix()) if archive else subprocess.check_output(
                ['git','show',SOURCE_COMMIT+':mod/'+relative.as_posix()],cwd=ROOT)
            assert hashlib.sha256(contents).hexdigest()==entry['sha256']
            output=SOURCE/relative
            output.parent.mkdir(parents=True,exist_ok=True)
            if not output.exists() or output.read_bytes()!=contents:output.write_bytes(contents)
    finally:
        if archive:archive.close()
    print('prepared frozen horse inputs',SOURCE)


if __name__=='__main__':prepare()
