"""Exercise paired horse playback using shipped candidate KF contracts."""
import json
import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory
import HorseReactionDescriptorHarness as legacy

ROOT = legacy.ROOT
rows = legacy.assets()
for folder in ('horse-social', 'horse-reciprocal-care'):
    exports = json.loads((ROOT/'assets/work'/folder/'exports.json').read_text())
    for row in exports['clips']:
        if row.get('actor', 'horse') != 'horse':
            continue
        raw = (ROOT/row['path']).read_bytes()
        assert legacy.sha(raw) == row['sha256']
        data = legacy.N.Data()
        data.read(legacy.io.BytesIO(raw))
        seq = data.roots[0]
        assert seq.name.decode() == 'DrvHorseReaction_'+row['name']
        assert not seq.text_keys.num_text_keys and seq.frequency == 1
        tracks = []
        for link in seq.controlled_blocks:
            assert not link.interpolator.data.translations.num_keys and not link.interpolator.data.scales.num_keys
            tracks.append({'bone': link.node_name.decode(), 'controller': link.controller_type.decode(),
                           'priority': int(link.priority)})
        rows.append({'name':row['name'], 'duration':float(seq.stop_time), 'cycle':int(seq.cycle_type), 'tracks':tracks})
assert len(rows) == 36
fixture = legacy.FIXTURE.replace('[25]', '[36]').replace('index=25', 'index=36').replace('i<25', 'i<36').replace('index<25', 'index<36')
fixture = fixture.replace('expected+=assets[i].name;', 'if(i>=25)expected="Meshes\\\\drivables\\\\hap_horse\\\\affinity\\\\";expected+=assets[i].name;')
clock = 'namespace HorseAnimClock {\n'+legacy.function((ROOT/'drivables/HorseAnimClock.cpp').read_text(),'void SeedPhase(')+'\n}\n'
production = '\n'.join(line for line in (ROOT/'drivables/HorseReactionAnimation.cpp').read_text().splitlines() if not line.startswith('#include'))
helpers = legacy.TESTS[:legacy.TESTS.index('void AllClips()')]
tests = r'''
int main(){
 for(unsigned c=CareAcceptLeft;c<=CareEnjoyRight;++c){
  Case("paired",c);Pair p;auto clip=static_cast<Clip>(c);
  assert(!Start(p.id,clip));assert(!StartPaired(p.id,clip,.251f,1));
  assert(!StartPaired(p.id,clip,.1f,0));assert(!StartPaired(p.id,clip,.1f,NAN));
  p.data.timePassed=500;
  assert(StartPaired(p.id,clip,.1f,1.2f));auto* seq=p.Seq(c);
  assert(std::fabs(seq->offset-(.1f/1.2f-500))<.0001f);
  assert(!Start(p.id,WhistleEars));
  p.data.timePassed+=.02f;seq->lastScaledTime=.124f;
  assert(FollowPaired(p.id,clip,.124f,1.4f)&&seq->frequency==1.4f);
  assert(!FollowPaired(p.id,clip,.205f,1.4f));
  p.data.timePassed-=1;assert(!FollowPaired(p.id,clip,.124f,1.4f));
  p.data.timePassed+=1;seq->lastScaledTime=3.5f;
  assert(FollowPaired(p.id,clip,3.5f,1));Update();
  assert(seq->state!=seq->kState_EaseOut);
  p.data.timePassed+=.3f;Update();assert(seq->state==seq->kState_EaseOut);
  seq->state=seq->kState_Inactive;Update();assert(!Start(p.id,WhistleEars));
  StopClip(p.id,clip,0);assert(Start(p.id,WhistleEars));
 }
 for(unsigned c=CareAcceptLeft;c<=CareEnjoyRight;++c)for(unsigned fault=0;fault<5;++fault){
  Case("paired-reject",c,fault);Pair p;auto& src=ModelLoader::Storage()->sources[c];
  if(fault==0)src.endKeyTime+=.1f;
  if(fault==1)src.tags[0].m_kAVObjectName={"Bip01 Pelvis"};
  if(fault==2)src.tags[1].m_kAVObjectName=src.tags[0].m_kAVObjectName;
  if(fault==3)src.keys.m_uiNumKeys=1;
  if(fault==4)src.blocks[0].priority=90;
  assert(!StartPaired(p.id,static_cast<Clip>(c),0,1));
 }
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate}){
  Case("paired-reset");Pair p;trigger=event;callback=[]{Reset();};
  assert(!StartPaired(p.id,CareAcceptLeft,.1f,1));assert(Progress(p.id,Head)<0);
 }
 for(Event event:{Event::Load,Event::Clone,Event::Add,Event::Activate}){
  Case("paired-scene");Pair p;trigger=event;callback=[&]{p.ReplaceRoot();};
  assert(!StartPaired(p.id,CareEnjoyRight,.1f,1));assert(Progress(p.id,Head)<0);
 }
 {
  Case("paired-unbound");Pair p;trigger=Event::Add;callback=[&]{p.Seq(CareAcceptLeft)->blocks[0].controller=nullptr;};
  assert(!StartPaired(p.id,CareAcceptLeft,0,1));assert(Progress(p.id,Head)<0);
 }
 for(unsigned c=MountedAttend;c<=MountedRelax;++c){
  Case("mounted-ears",c);Pair p;auto clip=static_cast<Clip>(c);
  const auto* d=Drivables::HorseReactionClips::Get(clip);
  assert(d->count==2&&d->nominalDuration==3);
  assert(!StartPaired(p.id,clip,0,1));assert(Start(p.id,clip));
  p.Seq(c)->lastScaledTime=2.4f;Update();assert(p.Seq(c)->state==NiControllerSequence::kState_EaseOut);
 }
 assert(liveClones==0);
 puts("PASS: six accepted horse KFs, paired clocks, late/skew/source rejection, callback resets and scene replacement");
}
'''
with TemporaryDirectory(prefix='horse-reciprocal-reaction-') as temp:
    src = Path(temp)/'test.cpp'
    exe = src.with_suffix('')
    src.write_text(legacy.metadata(rows)+fixture+clock+'\n#include "drivables/HorseReactionClips.h"\n'+production+helpers+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I',str(ROOT),str(src),'-o',str(exe)],check=True)
    run = subprocess.run([str(exe)],capture_output=True,text=True)
    if run.returncode:
        raise RuntimeError(run.stdout+'\n'+run.stderr)
    print(run.stdout.splitlines()[-1])
