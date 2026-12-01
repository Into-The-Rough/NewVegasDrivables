"""Validate the prepared car banks against the mixer model and installed fleet reference."""
import configparser
import hashlib
import json
from pathlib import Path
import sys
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT/'tools/beamng_audio_import'))
import check_levels as levels
from profile_model import parse_profiles

#the Windows runtime treats the canonical Sound prefix case-insensitively.
levels.deployed_path = lambda value: Path(value.replace('Data\\','',1).replace('\\','/').lower())


def main():
    manifest=json.loads((ROOT/'docs/audio/fleet-choices/runtime_manifest.json').read_text())
    configs=configparser.ConfigParser(interpolation=None);configs.read(ROOT/'config/NewVegasDrivables.ini')
    profiles={p.identifier:p for p in parse_profiles(ROOT/'config/NewVegasDrivablesAudio.ini',runtime=True)}
    for section in configs.sections():
        binding=configs[section].get('sAudioProfile')
        if binding:assert binding in profiles,(section,binding)
    for section,keys in manifest['choices'].items():
        for k,v in keys.items():assert configs[section][k]==v,(section,k)
    assert configs['Vehicle43']['sAudioProfile']=='hotrod'
    assert configs['Vehicle39']['sAudioProfile']=='pershing'
    for relative,expected in manifest['files'].items():
        path=ROOT/'mod'/relative
        assert hashlib.sha256(path.read_bytes()).hexdigest()==expected,path
        with wave.open(str(path)) as f:
            assert (f.getnchannels(),f.getsampwidth(),f.getframerate())==(1,2,44100),path
            samples=np.frombuffer(f.readframes(f.getnframes()),'<i2')
            assert len(samples)>0 and np.max(abs(samples.astype(np.int32)))<32767,path
    cache={};report={}
    for section in ['Vehicle7','Vehicle16','Vehicle34','Vehicle44']:
        v=configs[section];p=profiles[v['sAudioProfile']];exh=v.getboolean('bProfileExhaust',fallback=False)
        trim=p.settings.get('fProfileBusTrimDb',0)
        peak,at=levels.runtime_peak(p,ROOT/'mod',cache,trim,exh)
        assert peak<=-5.99,(p.identifier,peak,at)
        points=[]
        idle=float(v['fEngineIdleRPM']);redline=float(v['fEngineRedlineRPM'])
        for label,rpm,load in [('idle',idle,0),('cruise',2400,.5),('full',redline,1)]:
            voices=levels.runtime_voices(p,rpm,load,trim,exh)
            rms=levels.db(sum((levels.statistics(ROOT/'mod'/levels.deployed_path(path),cache)[1]*g)**2 for path,g in voices)**.5)
            assert rms>-34,(p.identifier,label,rms)
            points.append({'state':label,'rpm':rpm,'load':load,'rms_dbfs':round(rms,2)})
        report[p.identifier]={'peak_ceiling_dbfs':round(peak,3),'peak_at':at,'points':points}
    #compare DeSoto with the actual previous Crown Victoria engine-only profile, not absent legacy WAVs.
    p=profiles['patrol_car'];root=Path('/mnt/d/Modding/VNV/mods/New Vegas Drivables');reference=[]
    for rpm,load in [(700,0),(2400,.5),(4800,1)]:
        voices=levels.runtime_voices(p,rpm,load,p.settings['fProfileBusTrimDb'],False)
        reference.append(levels.db(sum((levels.statistics(root/levels.deployed_path(path),cache)[1]*g)**2 for path,g in voices)**.5))
    new=report['desoto']['points']
    differences=[round(n['rms_dbfs']-old,2) for n,old in zip(new,reference)]
    assert all(delta>=-2 for delta in differences),differences
    assert abs(differences[0])<=2 and abs(differences[2])<=2,differences
    data={'result':'pass','profiles':report,'desoto_minus_previous_db':dict(zip(['idle','cruise','full'],differences)),
          'reference':'previous Crown Victoria engine-only profile; cruise of old bank was unusually quiet',
          'files_verified':len(manifest['files']),'note':'model-based PCM RMS and coherent peak bound, not a subjective in-game loudness test'}
    (ROOT/'docs/audio/fleet-choices/validation.json').write_text(json.dumps(data,indent=2)+'\n')
    print(json.dumps(data,indent=2))


if __name__=='__main__':main()
