"""Trim the approved checkpoint trio, package it and update the listening page."""
import copy
import hashlib
import json
import wave

import numpy as np
from build_checkpoint_audio_options import ROOT, OUT, RATE, active_rms, save


DEST=ROOT/'mod/sound/fx/drivables/race/checkpoint'
CHOICES=[('rad_01_check','rad_check',.235),
         ('rad_04_dosimeter','vault_dosimeter',.250),
         ('rad_10_clean_hiccup','atomic_hiccup',.235)]


def read(path):
    with wave.open(str(path)) as w:
        assert (w.getnchannels(),w.getsampwidth(),w.getframerate())==(1,2,RATE)
        return np.frombuffer(w.readframes(w.getnframes()),dtype='<i2').copy()


def main():
    before=json.loads((OUT/'manifest.json').read_text())
    library={c['key']:c for c in before['clips']+before.get('earlier',[])
             if not c['key'].startswith('checkpoint_')}
    DEST.mkdir(parents=True,exist_ok=True)
    clips=[]
    for number,(key,name,end) in enumerate(CHOICES,1):
        audition=library[key]
        path=OUT/audition['file']
        assert hashlib.sha256(path.read_bytes()).hexdigest()==audition['sha256']
        original=read(path)
        pcm=original[:round(end*RATE)].copy()
        #the approved cues end here; remove the generated noise floor without stretching the sound.
        fade=round(.006*RATE)
        pcm[-fade:]=np.rint(pcm[-fade:].astype(float)*np.linspace(1,0,fade)).astype('<i2')
        assert pcm[0]==pcm[-1]==0 and np.max(np.abs(pcm.astype(int)))<32767
        target=DEST/(name+'.wav')
        with wave.open(str(target),'wb') as w:
            w.setnchannels(1);w.setsampwidth(2);w.setframerate(RATE);w.writeframes(pcm.tobytes())
        row=copy.deepcopy(audition)
        x=pcm.astype(float)/32768
        row.update(key='checkpoint_'+name,file='../../../'+str(target.relative_to(ROOT)),
            label=f'{number:02d} / Selected · trimmed',number=number,
            description=f'Approved race cue, trimmed to {round(len(pcm)/RATE*1000)} ms with a 6 ms end fade. Original pitch and gain.',
            seconds=len(pcm)/RATE,peak=float(np.abs(x).max()),active_rms=active_rms(x),
            sha256=hashlib.sha256(target.read_bytes()).hexdigest(),
            waveform=[round(float(np.max(np.abs(b))),4) for b in np.array_split(x,100)])
        row['source']['runtime_edit']=dict(audition_file=str(path.relative_to(ROOT)),
            audition_sha256=audition['sha256'],trim_seconds=[0,len(pcm)/RATE],end_fade_ms=6,
            gain=1,pitch_change=False)
        clips.append(row)
        print(f'{row["title"]}: {len(original)/RATE:.3f}s -> {row["seconds"]:.3f}s, peak {row["peak"]:.3f}')
    manifest=dict(format='PCM16 mono, 44100 Hz',selection='native random file from checkpoint folder',
        runtime_gain=.25,variants=[dict(path=str((DEST/(name+'.wav')).relative_to(ROOT)),**row)
                                   for (_,name,_),row in zip(CHOICES,clips)])
    (ROOT/'docs/audio/checkpoint_runtime_manifest.json').write_text(json.dumps(manifest,indent=2)+'\n')
    reference=library['timing']
    reference.update(description='The original clean timing gate, retained for comparison with the three approved cues.',label='Clean reference')
    reel=np.zeros(round(len(clips)*1.8*RATE));segments=[]
    for i,row in enumerate(clips):
        for start,c in [(i*1.8,reference),(i*1.8+.5,row)]:
            x=read(OUT/c['file']).astype(float)/32768
            offset=round(start*RATE);reel[offset:offset+len(x)]=x
            segments.append(dict(start=start,end=start+len(x)/RATE,key=c['key'],label=c['title']))
    comparison=save('comparison_selected',reel,'Selected checkpoint trio','','',dict(order=[s['key'] for s in segments]),False)
    comparison['segments']=segments
    earlier=[c for key,c in library.items() if key!='timing']
    for row in earlier:
        if row.pop('number',None):row['label']='Untrimmed audition / '+row['label']
        if row['key']=='current':
            row.update(title='Previous terminal beep',label='Vanilla reference',
                description='The vanilla password-accepted cue previously used for checkpoint and finish crossings.')
    record=dict(before,revision='selected-trio',status='approved and packaged for runtime',
        level_note='Selected cues retain the audition gain; only the ends are trimmed and faded.',
        clips=[reference]+clips,earlier=earlier,comparison=comparison,
        group_labels={'1':'Selected / trimmed checkpoint trio'})
    (OUT/'manifest.json').write_text(json.dumps(record,indent=2)+'\n')
    (OUT/'clips.js').write_text('window.CHECKPOINT_AUDIO='+json.dumps(record,separators=(',',':'))+';\n')


if __name__=='__main__':main()
