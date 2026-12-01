#!/usr/bin/env python3
"""Author deterministic reactor, traction motor, industrial horn and winch audio."""
import hashlib
import json
import wave
from pathlib import Path
import numpy as np
from scipy import signal

ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'mod/sound/fx/drivables/bucket_loader'
WORK=ROOT/'assets/work/bucket_loader'
RATE=44100
RUNTIME='Data\\Sound\\fx\\drivables\\bucket_loader\\'


def noise(size,low,high,seed):
    rng=np.random.default_rng(seed)
    spectrum=np.fft.rfft(rng.normal(size=size))
    hz=np.fft.rfftfreq(size,1/RATE)
    weight=np.exp(-.5*(hz/max(high,1))**4)*(1-np.exp(-.5*(hz/max(low,1))**4))
    out=np.fft.irfft(spectrum*weight,n=size)
    return out/(np.sqrt(np.mean(out*out))+1e-12)


def reactor(rpm,duration=4):
    size=int(RATE*duration);t=np.arange(size)/RATE
    f=round((40+rpm*.075)*duration)/duration
    motor=sum(np.sin(2*np.pi*f*k*t)/k**1.6 for k in range(1,7))
    carrier=np.sin(2*np.pi*round((275+rpm*.18)*duration)/duration*t)
    hum=.28*np.sin(2*np.pi*50*t)+.17*np.sin(2*np.pi*100*t)
    pulse=1+.13*np.sin(2*np.pi*4*t)+.06*np.sin(2*np.pi*7*t)
    return .095*(.5*motor+.3*carrier+hum+.20*noise(size,120,1700,int(rpm)))*pulse


def horn(duration):
    t=np.arange(int(RATE*duration))/RATE
    #two low metal diaphragms, with the hard upper partials rolled off
    return .17*(sum(np.sin(2*np.pi*hz*k*t)/k**1.4 for hz in [146,183] for k in range(1,8)))


def write(name,samples,loop=False):
    samples=samples-np.mean(samples)
    if not loop:
        fade=min(int(.045*RATE),len(samples)//10)
        samples[:fade]*=np.linspace(0,1,fade)
        samples[-fade:]*=np.linspace(1,0,fade)
    peak=np.max(np.abs(samples))
    if peak>.92:samples*=.92/peak
    pcm=np.rint(samples*32767).astype('<i2')
    path=OUT/name
    with wave.open(str(path),'wb') as f:
        f.setparams((1,2,RATE,len(pcm),'NONE','not compressed'));f.writeframes(pcm.tobytes())
    return {'file':name,'seconds':len(samples)/RATE,'loop':loop,
            'peak':float(np.max(np.abs(samples))),'rms':float(np.sqrt(np.mean(samples*samples))),
            'seam_delta':abs(int(pcm[0])-int(pcm[-1])),'sha256':hashlib.sha256(path.read_bytes()).hexdigest()}


def main():
    OUT.mkdir(parents=True,exist_ok=True);manifest=[]
    for rpm in [600,1000,1600,2200]:manifest.append(write(f'engine_{rpm}.wav',reactor(rpm),True))
    t=np.arange(3*RATE)/RATE
    startup=signal.chirp(t,35,3,160,method='quadratic')*.12*np.sin(np.pi*t/6)**2
    startup+=.035*noise(len(t),100,1300,78)*np.minimum(t,1)
    manifest.append(write('start.wav',startup))
    shutdown=signal.chirp(t,160,3,25,method='quadratic')*.13*(1-t/3)**1.5
    manifest.append(write('shutdown.wav',shutdown))
    manifest.append(write('horn.wav',horn(.65)))
    manifest.append(write('horn_loop.wav',horn(2),True))
    t=np.arange(4*RATE)/RATE
    winch=.08*np.sin(2*np.pi*315*t)+.045*np.sin(2*np.pi*630*t)+.025*noise(len(t),500,3500,14)
    winch*=.8+.2*np.sin(2*np.pi*12*t)
    manifest.append(write('work_loop.wav',winch,True))
    entries=['[AudioProfile.bucket_loader]','sVehicleProfile=Vehicle50','sNodeBlend=switch',
             'sCrossfadeCurve=linear','sLoadCrossfadeCurve=linear','fCrossfadeWidth=0.35',
             'sMissingOffLoadFallback=omit','fProfileBusTrimDb=0','fPitchMinimum=0.75',
             'fPitchMaximum=1.35','fRpmSmoothingSeconds=0.12','fLoadSmoothingSeconds=0.18',
             'fEngineMainGainDb=0','fEngineOffLoadGain=0.7','fEngineOnLoadGain=1',
             'sSample.idle='+RUNTIME+'engine_600.wav','sSample.start='+RUNTIME+'start.wav',
             'fStartSeconds=3','sSample.shutdown='+RUNTIME+'shutdown.wav','fShutdownSeconds=3']
    for load in ['off','on']:
        entries.append(f'engine.{load}.count=4')
        entries.extend(f'engine.{load}.{i}={rpm}|{RUNTIME}engine_{rpm}.wav|1' for i,rpm in enumerate([600,1000,1600,2200]))
    (WORK/'audio_profile.ini').write_text('\n'.join(entries)+'\n')
    (WORK/'audio_manifest.json').write_text(json.dumps({'sample_rate':RATE,'channels':1,'sample_bits':16,
        'provenance':'original deterministic additive and filtered-noise synthesis; shared tracked foley uses existing fleet bank',
        'files':manifest},indent=2)+'\n')
    print('bucket loader audio: 9 PCM assets; 4 RPM nodes, horn, winch, start/stop')


if __name__=='__main__':main()
