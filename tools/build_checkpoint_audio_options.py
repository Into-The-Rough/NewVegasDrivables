"""Build checkpoint sketches and retro variants of the selected timing pattern."""
import hashlib
import io
import json
from pathlib import Path
import subprocess
import wave

import numpy as np
from scipy.signal import butter, sosfilt, resample_poly
from bsa_archive import BSAReader


ROOT=Path(__file__).resolve().parents[1]
OUT=ROOT/'docs/race-assets/checkpoint-audio'
RATE=44100
RNG=np.random.default_rng(31415)


def time(seconds):return np.arange(round(seconds*RATE))/RATE


def fade(x,attack=.002,release=.012):
    x=x.copy()
    n,m=round(attack*RATE),round(release*RATE)
    x[:n]*=np.linspace(0,1,n)
    x[-m:]*=np.linspace(1,0,m)
    return x


def tone(hz,seconds,decay=0,harmonic=.12):
    t=time(seconds)
    x=np.sin(2*np.pi*hz*t)+harmonic*np.sin(4*np.pi*hz*t)
    if decay:x*=np.exp(-t/decay)
    return fade(x,.003,.018)


def strike(hz,seconds,decay):
    t=time(seconds);x=np.zeros(len(t))
    for ratio,level,tau in [(1,1,1),(2.71,.23,.43),(4.09,.11,.25),(1.006,.18,.75)]:
        x+=level*np.sin(2*np.pi*hz*ratio*t)*np.exp(-t/(decay*tau))
    return fade(x,.0015,.035)


def click(seconds=.028):
    t=time(seconds)
    x=sosfilt(butter(2,[1000,5500],btype='bandpass',fs=RATE,output='sos'),RNG.normal(size=len(t)))
    return fade(x*np.exp(-t/.004),.0007,.004)


def mix(seconds,*parts):
    out=np.zeros(round(seconds*RATE))
    for start,x,gain in parts:
        i=round(start*RATE);count=min(len(x),len(out)-i)
        out[i:i+count]+=x[:count]*gain
    return fade(out,.001,.015)


def active_rms(x):
    energies=np.array([np.mean(chunk*chunk) for chunk in np.array_split(x,max(1,len(x)//441))])
    return float(np.sqrt(np.mean(energies[energies>energies.max()*.01])))


def retro_timing(kind):
    rng=np.random.default_rng(3003)
    if kind=='buzzer_v3':
        parts=[]
        for start,hz,duration in [(0,410,.092),(.12,615,.135)]:
            t=time(duration)
            phase=2*np.pi*np.cumsum(hz*(1-.09*np.exp(-t/.008)))/RATE
            #retain a low pulse fundamental and its audible odd harmonics.
            x=sum(np.sin(n*phase)/n for n in (1,3,5,7,9))
            x*=.93+.07*np.sin(2*np.pi*72*t)
            parts.append((start,fade(x,.002,.009),1))
        out=mix(.28,*parts)
        out=sosfilt(butter(2,[120,4900],btype='bandpass',fs=RATE,output='sos'),out)
        source=dict(voice='low square-wave buzzer',fundamentals_hz=[410,615],note_starts=[0,.12])
    elif kind=='squawk_v3':
        parts=[]
        for start,hz,duration in [(0,1100,.085),(.12,1650,.155)]:
            t=time(duration)
            carrier=2*np.pi*hz*(t+.035*.007*(1-np.exp(-t/.007)))
            index=3.8*np.exp(-t/.075)+1.2
            x=np.sin(carrier+index*np.sin(2*np.pi*(hz*.713)*t))
            x*=.7+.3*np.sin(2*np.pi*47*t)**2
            noise=sosfilt(butter(2,[700,4100],btype='bandpass',fs=RATE,output='sos'),rng.normal(size=len(t)))
            x+=.36*noise*np.exp(-t/.018)
            parts.append((start,fade(x,.0015,.012),1))
        out=mix(.30,*parts)
        out=sosfilt(butter(2,[430,4200],btype='bandpass',fs=RATE,output='sos'),out)
        source=dict(voice='inharmonic FM radio squawk with squelch',carriers_hz=[1100,1650],modulator_ratio=.713,note_starts=[0,.12])
    elif kind=='chime_v3':
        parts=[]
        for start,hz,duration,decay in [(0,620,.14,.035),(.11,930,.29,.075)]:
            t=time(duration);x=np.zeros(len(t))
            for ratio,level,tau in [(1,1,1),(2.76,.75,.55),(5.4,.40,.28),(8.93,.15,.15)]:
                x+=level*np.sin(2*np.pi*hz*ratio*t)*np.exp(-t/(decay*tau))
            noise=sosfilt(butter(2,[600,5800],btype='bandpass',fs=RATE,output='sos'),rng.normal(size=len(t)))
            x+=.5*noise*np.exp(-t/.0025)+.65*np.sin(2*np.pi*180*t)*np.exp(-t/.009)
            parts.append((start,fade(x,.0008,.025),1))
        out=mix(.42,*parts)
        out=.75*np.tanh(out/.75)
        source=dict(voice='two struck metal resonators and relay clacks',fundamentals_hz=[620,930],modal_ratios=[1,2.76,5.4,8.93],note_starts=[0,.11])
    else:raise ValueError(kind)
    return fade(out,.001,.012),source


def save(key,x,title,description,character,source,match=True):
    if match:x=x*min(.165/active_rms(x),.62/np.max(np.abs(x)))
    assert np.isfinite(x).all() and np.max(np.abs(x))<.99
    pcm=np.rint(x*32767).astype('<i2')
    if match:assert pcm[0]==pcm[-1]==0
    path=OUT/(key+'.wav')
    with wave.open(str(path),'wb') as w:
        w.setnchannels(1);w.setsampwidth(2);w.setframerate(RATE);w.writeframes(pcm.tobytes())
    bins=np.array_split(x,100)
    return dict(key=key,file=path.name,title=title,description=description,character=character,
        seconds=len(x)/RATE,peak=float(abs(x).max()),active_rms=active_rms(x),source=source,
        sha256=hashlib.sha256(path.read_bytes()).hexdigest(),
        waveform=[round(float(np.max(np.abs(b))),4) for b in bins])


def main():
    OUT.mkdir(parents=True,exist_ok=True)
    bsa=Path('/mnt/d/SteamLibrary/steamapps/common/Fallout New Vegas/Data/Fallout - Sound.bsa')
    member='sound/fx/ui/hacking/ui_hacking_passgood.wav'
    raw=BSAReader(str(bsa)).extract(member)
    with wave.open(io.BytesIO(raw)) as w:
        assert w.getnchannels()==1 and w.getsampwidth()==2
        original=np.frombuffer(w.readframes(w.getnframes()),dtype='<i2').astype(float)/32768
        source_rate=w.getframerate()
    original=resample_poly(original,RATE,source_rate)
    clips=[save('current',original,'Current terminal beep','The vanilla password-accepted cue currently used at checkpoints and the finish.','Reference',
        dict(archive=str(bsa),member=member,sha256=hashlib.sha256(raw).hexdigest(),edit='resampled to 44.1 kHz; no level change'),False)]
    sketches=[
        ('relay',mix(.43,(0,click(),.5),(.009,strike(760,.40,.078),.55),(.095,tone(1140,.23,.062,.055),.7)),
         'Relay chime','A switch click followed by a small rising chime. Warm and mechanical; my pick for the salvaged-steel pylons.','Best fit for highway salvage'),
        ('timing',mix(.235,(0,tone(1040,.07,0,.07),.8),(.09,tone(1560,.135,.08,.06),1)),
         'Timing gate','A dry, crisp two-note confirmation. The most direct option when you want the checkpoint to read instantly.','Shortest and clearest'),
        ('bell',mix(.50,(0,click(.018),.32),(.004,strike(1470,.49,.102),1),(.008,tone(735,.17,.045,.04),.13)),
         'Roadside bell','One damped metal ting, like a small electromechanical bell. A more physical cue with no electronic melody.','Most grounded'),
    ]
    t=time(.255)
    hz=1180+500*(1-np.exp(-t/.036))
    phase=2*np.pi*np.cumsum(hz)/RATE
    radio=np.sin(phase)+.18*np.sin(2*phase)+.055*np.sin(3*phase)
    radio=sosfilt(butter(2,[650,3200],btype='bandpass',fs=RATE,output='sos'),radio)
    radio=fade(radio*np.exp(-t/.09),.003,.025)
    sketches.append(('radio',mix(.29,(0,click(.022),.2),(.008,radio,1)),
        'Radio chirp','A brief upward chirp through a narrow radio-like filter. More retro electronics, less polished race interface.','Most retro'))
    for key,x,title,description,character in sketches:
        clips.append(save(key,x,title,description,character,dict(kind='original procedural synthesis',script='tools/build_checkpoint_audio_options.py',seed=31415)))
    approved=next(clip for clip in clips if clip['key']=='timing')
    approved.update(title='Timing gate · clean',description='Your preferred two-note pattern, kept as the comparison reference. The new versions keep a quick double confirmation, with deliberately different pitches and sound sources.',character='Approved pattern',label='Selected / clean reference')
    earlier=[clip for clip in clips if clip['key']!='timing']
    for clip in earlier:clip['label']='Earlier option' if clip['key']!='current' else 'Current in-game sound'
    next(clip for clip in earlier if clip['key']=='relay').update(description='The earlier mechanical click and rising chime, retained for comparison.',character='Earlier direction')
    clips=[approved]
    for key,title,description,character,label in [
        ('buzzer_v3','Atomic buzzer','A low, chunky brr-BRRP: two square-wave pulses from an old timing box. Much lower and buzzier than the clean reference.','Low buzz · 410 → 615 Hz','A / buzzer'),
        ('squawk_v3','Radio squawk','Two raspy zrrip-zreep bursts with metallic modulation and a short squelch attack. A rough radio acknowledgement.','Rasp and warble · no pure beep','B / radio'),
        ('chime_v3','Relay chime','A quick clack-ting, clack-TING from two struck metal resonators. The notes decay naturally instead of holding like a beep.','Metal strike · short ring','C / struck metal'),
    ]:
        x,parameters=retro_timing(key)
        row=save(key,x,title,description,character,dict(kind='original procedural synthesis',script='tools/build_checkpoint_audio_options.py',seed=3003,parameters=parameters))
        row['label']=label;clips.append(row)
    reel=np.zeros(round(5.3*RATE))
    for i,row in enumerate(clips[1:]):
        for start,clip in [(i*1.75,approved),(i*1.75+.50,row)]:
            with wave.open(str(OUT/clip['file'])) as w:
                x=np.frombuffer(w.readframes(w.getnframes()),dtype='<i2').astype(float)/32768
            offset=round(start*RATE);reel[offset:offset+len(x)]+=x
    comparison=save('comparison_v3',reel,'Quick A/B comparison','','',dict(order=['clean','A','clean','B','clean','C']),False)
    engine=ROOT/'mod/sound/fx/drivables/motorcycle/honda450/rpm_5000.wav'
    decoded=subprocess.run(['ffmpeg','-v','error','-i',str(engine),'-f','f32le','-ar',str(RATE),'-ac','1','-'],capture_output=True,check=True)
    bed=np.frombuffer(decoded.stdout,dtype='<f4').astype(float)
    n=min(round(.1*RATE),len(bed)//8);a=np.linspace(0,1,n)
    bed=np.concatenate((bed[n:-n],bed[-n:]*(1-a)+bed[:n]*a))
    bed*=.055/np.sqrt(np.mean(bed*bed))
    engine_row=save('engine-bed',bed,'Motorcycle engine bed','','Listening context',
        dict(path=str(engine.relative_to(ROOT)),sha256=hashlib.sha256(engine.read_bytes()).hexdigest(),edit='mono; 100 ms circular crossfade; RMS 0.055'),False)
    record=dict(format='PCM16 mono, 44100 Hz',status='audition only; no runtime replacement',
        cue_gain=.25,level_note='New cues approximately match the reference active RMS; this is not an in-game mix or a perceptual loudness guarantee.',
        revision=3,clips=clips,earlier=earlier,engine=engine_row,comparison=comparison)
    (OUT/'manifest.json').write_text(json.dumps(record,indent=2)+'\n')
    (OUT/'clips.js').write_text('window.CHECKPOINT_AUDIO='+json.dumps(record,separators=(',',':'))+';\n')
    for c in clips:print(f'{c["key"]}: {c["seconds"]:.3f}s; peak {c["peak"]:.3f}; active RMS {c["active_rms"]:.3f}')


if __name__=='__main__':main()
