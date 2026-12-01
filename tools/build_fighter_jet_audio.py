"""Author jet-engine layers and a rotary-cannon loop from local donor recordings."""
import argparse,hashlib,json,shutil,wave
from pathlib import Path
import numpy as np
from build_hoverbike_thruster_audio import decode,filtered,loop,write,RATE

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'mod/sound/fx/drivables/fighter_jet'
SOURCES=ROOT/'build/hoverbike-audio/sources'


def recorded_cannon():
    folder=ROOT/'assets/source/fighter_jet_audio'
    source=json.loads((folder/'source.json').read_text())
    pieces=[]
    for clip in source['clips']:
        path=folder/clip['file']
        assert hashlib.sha256(path.read_bytes()).hexdigest()==clip['sha256']
        with wave.open(str(path),'rb') as stream:
            assert (stream.getnchannels(),stream.getsampwidth(),stream.getframerate())==(1,2,RATE)
            part=np.frombuffer(stream.readframes(stream.getnframes()),dtype='<i2').astype(float)/32768
        part=filtered(part,75,8500)
        part-=part.mean()
        part*=.17/np.sqrt(np.mean(part*part))
        pieces.append(part)
    #retain whole recorded bursts; never tile an individual shot into a pitched oscillator
    overlap=round(.045*RATE)
    fade=np.linspace(0,1,overlap)
    gun=pieces[0].copy()
    for part in pieces[1:]:
        gun[-overlap:]=gun[-overlap:]*(1-fade)+part[:overlap]*fade
        gun=np.concatenate((gun,part[overlap:]))
    seam=gun[-overlap:]*(1-fade)+gun[:overlap]*fade
    gun=np.concatenate((seam,gun[overlap:-overlap]))
    return gun,dict(source=source['url'],attribution=source['author'],
        method='four recorded A-10 gun bursts at original speed, 75–8500 Hz, matched gain and 45 ms crossfades; no synthesized/repeated shot train')


def main(cannon_only=False):
    OUT.mkdir(parents=True,exist_ok=True)
    gun,cannon_report=recorded_cannon()
    master=json.loads((ROOT/'assets/source/fighter_jet_audio/source.json').read_text()).get('approved_master')
    if master:
        cannon_report.update(method=master['processing'],master=master)
    if cannon_only:
        samples={'cannon_lp.wav':gun}
        report=json.loads((OUT/'build_report.json').read_text())
        report['sources']=[s for s in report['sources'] if 'Cannon Shots' not in s['file']]
    else:
        samples,report=engine_samples()
        samples['cannon_lp.wav']=gun
    outputs=[]
    for name,data in samples.items():
        dest=OUT/name
        if name=='cannon_lp.wav' and master:
            source=ROOT/'assets/source/fighter_jet_audio'/master['file']
            assert hashlib.sha256(source.read_bytes()).hexdigest()==master['sha256']
            with wave.open(str(source),'rb') as stream:
                assert (stream.getnchannels(),stream.getsampwidth(),stream.getframerate())==(1,2,RATE)
                data=np.frombuffer(stream.readframes(stream.getnframes()),dtype='<i2').astype(float)/32768
            shutil.copyfile(source,dest)
        else:
            data=data-data.mean();data*=min(.17/max(np.sqrt(np.mean(data*data)),1e-9),.86/max(np.max(np.abs(data)),1e-9))
            if name in ('start.wav','shutdown.wav'):
                attack=min(len(data)//2,int(.04*RATE));release=min(len(data)//2,int(.3*RATE))
                data[:attack]*=np.linspace(0,1,attack);data[-release:]*=np.linspace(1,0,release)
            write(dest,data)
        outputs.append({'file':name,'seconds':len(data)/RATE,'peak':float(np.max(abs(data))),
            'rms':float(np.sqrt(np.mean(data*data))),'sha256':hashlib.sha256(dest.read_bytes()).hexdigest()})
    report['cannon']=cannon_report
    report['outputs']=[o for o in report.get('outputs',[]) if o['file'] not in samples]+outputs
    (OUT/'build_report.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps(outputs))


def engine_samples():
    tarmac=next(SOURCES.rglob('NP01 0204 Trans jet tarmac loop.wav'))
    takeoff=next(SOURCES.rglob('NP01 0201 Trans jet takeoff runway v1.wav'))
    samples={}
    samples['idle_lp.wav']=loop(filtered(decode(tarmac,30,9),75,4000))
    samples['cruise_lp.wav']=loop(filtered(decode(tarmac,55,9),80,7500))
    samples['power_lp.wav']=loop(filtered(decode(takeoff,18,9),100,10000))
    samples['start.wav']=decode(takeoff,10,7,'atempo=1.75,atempo=2')
    samples['shutdown.wav']=decode(takeoff,30,10,'atempo=2,atempo=2,atempo=1.25')
    report={'sources':[{'file':str(p),'sha256':hashlib.sha256(p.read_bytes()).hexdigest()} for p in (tarmac,takeoff)],
        'format':'mono 44100 Hz 16-bit PCM',
        'engine':'Transportation exterior jet tarmac and runway takeoff, filtered and seam-crossfaded'}
    return samples,report

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--cannon-only',action='store_true')
    main(parser.parse_args().cannon_only)
