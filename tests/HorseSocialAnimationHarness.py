"""Exercise new descriptors against their shipped KFs using the native-playback fixture."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import HorseReactionDescriptorHarness as legacy

ROOT = legacy.ROOT
rows = legacy.assets()
exports = json.loads((ROOT/'assets/work/horse-social/exports.json').read_text())
for row in exports['clips']:
    raw = (ROOT/row['path']).read_bytes()
    assert legacy.sha(raw) == row['sha256']
    data = legacy.N.Data()
    data.read(legacy.io.BytesIO(raw))
    seq = data.roots[0]
    assert seq.name.decode() == 'DrvHorseReaction_'+row['name']
    assert seq.target_name == b'Bip01' and seq.start_time == 0 and seq.frequency == 1
    assert not seq.text_keys.num_text_keys and seq.cycle_type == legacy.N.CycleType.CYCLECLAMP
    tracks = []
    for link in seq.controlled_blocks:
        assert not link.interpolator.data.translations.num_keys and not link.interpolator.data.scales.num_keys
        tracks.append({'bone': link.node_name.decode(), 'controller': link.controller_type.decode(),
                       'priority': int(link.priority)})
    assert set(row['tracks']) == {t['bone'] for t in tracks}
    rows.append({'name':row['name'],'duration':float(seq.stop_time),'cycle':int(seq.cycle_type),'tracks':tracks})

fixture = legacy.FIXTURE.replace('[25]', '[30]').replace('index=25', 'index=30').replace('i<25', 'i<30').replace('index<25', 'index<30')
fixture = fixture.replace('expected+=assets[i].name;', 'if(i>=25)expected="Meshes\\\\drivables\\\\hap_horse\\\\affinity\\\\";expected+=assets[i].name;')
clock = legacy.function((ROOT/'drivables/HorseAnimClock.cpp').read_text(), 'void SeedPhase(')
clock = 'namespace HorseAnimClock {\n'+clock+'\n}\n'
helpers = legacy.TESTS[:legacy.TESTS.index('void AllClips()')]
production = '\n'.join(line for line in (ROOT/'drivables/HorseReactionAnimation.cpp').read_text().splitlines()
                       if not line.startswith('#include'))
tests = r'''
int main(){
 for(unsigned c=AttendLeft;c<=WhistleEars;++c){
  auto clip=static_cast<Clip>(c);Case("social",c);Pair p;
  const auto* d=Drivables::HorseReactionClips::Get(clip);
  assert(d->target==Drivables::HorseReactionClips::Target::Horse && d->lane==Head);
  assert(d->count==(clip==WhistleEars?2:4) && d->nominalDuration==assets[c].duration);
  assert(std::strcmp(d->directory,"affinity")==0);
  assert(Start(p.id,clip)&&Playing(p.id,clip));
  StopClip(p.id,clip==AttendLeft?AttendRight:AttendLeft,0);assert(Playing(p.id,clip));
  auto* seq=p.Seq(c);seq->lastScaledTime=.5f;assert(Progress(p.id,Head)==.5f);
  StopClip(p.id,clip,.2f);assert(seq->state==NiControllerSequence::kState_EaseOut);
  seq->state=NiControllerSequence::kState_Inactive;Update();assert(!Playing(p.id,clip));
  assert(Start(p.id,clip));p.ReplaceRoot();assert(!Playing(p.id,clip));Update();
 }
 for(unsigned c=AttendLeft;c<=WhistleEars;++c)for(unsigned fault=0;fault<4;++fault){
  Case("social-reject",c,fault);Pair p;auto& src=ModelLoader::Storage()->sources[c];
  if(fault==0)src.endKeyTime+=.1f;if(fault==1)src.tags[0].m_kAVObjectName={"Bip01 Pelvis"};
  if(fault==2)src.cycleType=src.kCycle_Loop;if(fault==3)src.keys.m_uiNumKeys=1;
  assert(!Start(p.id,static_cast<Clip>(c)));
 }
 puts("PASS: five shipped social clips, descriptors, owned cancellation, source rejection and scene loss");
}
'''
with TemporaryDirectory(prefix='horse-social-animation-') as temp:
    src = Path(temp)/'test.cpp'
    exe = src.with_suffix('')
    src.write_text(legacy.metadata(rows)+fixture+clock+'\n#include "drivables/HorseReactionClips.h"\n'+production+helpers+tests)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined',
                    '-I',str(ROOT),str(src),'-o',str(exe)],check=True)
    run = subprocess.run([str(exe)],capture_output=True,text=True)
    if run.returncode: raise RuntimeError(run.stdout+'\n'+run.stderr)
    print(run.stdout.splitlines()[-1])
