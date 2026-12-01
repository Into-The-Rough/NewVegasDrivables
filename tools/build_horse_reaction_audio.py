"""Reproducible licensed nicker conversion and restrained synthesized contact foley."""
import hashlib
import json
from pathlib import Path
import subprocess
import numpy as np
from scipy.signal import butter, sosfilt
from scipy.io import wavfile

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'mod/sound/fx/drivables/hap_horse/reactions'
RATE=44100

def foley(name, seconds, bands, pulses, seed, peak):
    rng=np.random.default_rng(seed)
    t=np.arange(round(seconds*RATE))/RATE
    noise=sosfilt(butter(3,bands,btype='bandpass',fs=RATE,output='sos'),rng.normal(size=len(t)))
    env=sum(gain*np.exp(-((t-at)/width)**2) for at,width,gain in pulses)
    edge=np.minimum(np.minimum(t/.02,(seconds-t)/.04),1).clip(0,1)
    signal=noise*env*edge
    signal*=peak/max(abs(signal))
    wavfile.write(OUT/name,RATE,(signal*32767).astype(np.int16))

def main():
    OUT.mkdir(parents=True,exist_ok=True)
    source=ROOT/'assets/source/horse-reactions/horse-nicker-2-preview.mp3'
    subprocess.run(['ffmpeg','-v','error','-y','-i',str(source),'-ac','1','-ar',str(RATE),
                    '-af','afade=t=in:d=0.02,afade=t=out:st=2.75:d=0.15,volume=6.0',
                    '-c:a','pcm_s16le',str(OUT/'nicker.wav')],check=True)
    foley('stroke.wav',1.1,(250,2400),[(.3,.15,1),(.72,.18,.6)],27,.09)
    foley('release.wav',.6,(90,700),[(.12,.045,.55),(.29,.055,1),(.42,.035,.35)],61,.10)
    alarm=ROOT/'assets/source/horse-reactions/horse-snort-2-preview.mp3'
    subprocess.run(['ffmpeg','-v','error','-y','-i',str(alarm),'-ac','1','-ar',str(RATE),
                    '-af','afade=t=in:d=0.01,afade=t=out:st=0.5:d=0.06,volume=0.65',
                    '-c:a','pcm_s16le',str(OUT/'alarm_snort.wav')],check=True)
    rows=[]
    for p in sorted(OUT.glob('*.wav')):
        rate,y=wavfile.read(p)
        assert rate==RATE and y.ndim==1 and y.dtype==np.int16
        rows.append({'path':str(p.relative_to(ROOT/'mod')),'seconds':len(y)/rate,
                     'peak':float(max(abs(y.astype(float)))/32768),'sha256':hashlib.sha256(p.read_bytes()).hexdigest()})
    dest=ROOT/'assets/game/horse-reactions/audio.json'
    dest.parent.mkdir(parents=True,exist_ok=True)
    dest.write_text(json.dumps({'sources':{p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in (source,alarm)},
                              'files':rows},indent=2)+'\n')
    print(json.dumps(rows,indent=2))
if __name__=='__main__':main()
