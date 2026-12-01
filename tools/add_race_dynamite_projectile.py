"""Give race dynamite its own native timer projectile, independent of impact-dynamite mods."""
import json
from pathlib import Path

from add_combat_target_record import top_groups, records
from export_esp_manifest import record
from make_esp import update_metadata, build_esp, manifest_records

ROOT = Path(__file__).resolve().parents[1]
FORM_ID = '01000C1A'
EDITOR_ID = 'DrvRaceDynamiteProjectile'


def projectile():
    data = Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/FalloutNV.esm').read_bytes()
    group = next(g for g in top_groups(data) if g[2] == b'PROJ')
    offset = next(a for a, _, _, form_id in records(data, *group[:2]) if form_id == 0xE3F03)
    value, _ = record(data, offset)
    assert value['signature'] == 'PROJ' and value['editor_id'] == 'NVDynamiteFragProjectile'
    value['form_id'] = FORM_ID
    value['editor_id'] = EDITOR_ID
    value['revision'] = '00000000'
    for sub in value['subrecords']:
        if sub['type'] == 'EDID':
            sub['text'] = EDITOR_ID + '\0'
    return value


def main():
    path = ROOT / 'tools/esp_manifest.json'
    manifest = json.loads(path.read_text())
    value = projectile()
    old = next((r for r in manifest_records(manifest) if r['form_id'] == FORM_ID), None)
    if old:
        assert old['editor_id'] == EDITOR_ID and old['signature'] == 'PROJ', 'form id collision'
        old.clear()
        old.update(value)
    else:
        group = next(g for g in manifest['groups'] if g['signature'] == 'PROJ')
        group['records'].append(value)
    update_metadata(manifest)
    path.write_text(json.dumps(manifest, indent='\t') + '\n')
    (ROOT / 'dist/New Vegas Drivables.esm').write_bytes(build_esp(manifest))
    print(f'{EDITOR_ID} {FORM_ID}: native dynamite model, timed fuse, explosion and sound')


if __name__ == '__main__':
    main()
