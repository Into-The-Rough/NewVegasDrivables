"""Exercise the production rein handoff layer with native-owner teardown fixtures."""
import ast
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

ROOT=Path(__file__).resolve().parents[1]
base=(ROOT/'tests/HorseMotionLifetimeHarness.py').read_text()
tree=ast.parse(base)
strings={node.targets[0].id:ast.literal_eval(node.value) for node in tree.body
         if isinstance(node,ast.Assign) and isinstance(node.targets[0],ast.Name)
         and node.targets[0].id in ('fixture','tests')}
scope={'fixture':strings['fixture']}
exec('\n'.join(line for line in base.splitlines() if line.startswith('motion_fixture = ')),scope)
fixture=scope['motion_fixture'].replace('#include "drivables/HorseMotion.h"','#include "drivables/HorseMotion.h"\n#include "drivables/HorseReins.h"')
fixture=fixture.replace('endKeyTime=2.f/3','endKeyTime=1')
fixture=fixture.replace('unsigned char priority=90','unsigned char priority=100').replace('blocks[2]','blocks[4]').replace('numControlledBlocks=2','numControlledBlocks=4')
fixture=fixture.replace('void* idTags=blocks;',r'''
 struct IDTag {NiFixedString m_kAVObjectName;NiFixedString m_kCtlrType;};
 IDTag tags[4]={{{"DrvHorseReinGripL"},{"NiTransformController"}},{{"DrvHorseReinGripR"},{"NiTransformController"}},
               {{"DrvHorseReinGuideL"},{"NiTransformController"}},{{"DrvHorseReinGuideR"},{"NiTransformController"}}};
 IDTag* idTags=tags;
''')
fixture=fixture.replace('struct NiNode:NiRefObject {',r'''
struct NiAVObject:NiRefObject {
 enum {kNiFlag_Hidden=1};unsigned m_flags=1;
 NiAVObject* GetTriShape(){return this;}
 void SetHidden(bool value){if(value)m_flags|=1;else m_flags&=~1u;}
};
struct NiNode:NiAVObject {
 NiAVObject shapes[2];
 NiAVObject* GetObjectByName(NiFixedString* name){return std::strstr(name->Get()," L")?&shapes[0]:&shapes[1];}
''').replace('NiNode(){refs=1;', 'NiNode(){shapes[1].m_flags=0;refs=1;')
pair=strings['tests'].split('int main(')[0].replace('HorseMotion::Clear','HorseReins::Clear')
tests=r'''
HorseReins::Frame ReinsFrame(Pair& pair,bool held=true){return {&pair.horse,&pair.rider,&pair.data[0],&pair.data[1],true,true,held};}
int main(){
 {
  Pair pair;auto frame=ReinsFrame(pair);HorseReins::Update(0,frame);
  assert(liveClones==1&&HorseReins::s_states[0].shown);
  assert(pair.data[0].nSceneRoot->shapes[0].m_flags==0);
  unsigned before=clones;
  for(unsigned i=0;i<1000;++i)HorseReins::Update(0,frame);
  assert(clones==before);
  auto* sequence=HorseReins::Sequence(HorseReins::s_states[0].context);
  assert(sequence->state==NiControllerSequence::kState_Inactive);
  frame.held=false;HorseReins::Update(0,frame);assert(sequence->state==NiControllerSequence::kState_EaseIn);
  frame.held=true;HorseReins::Update(0,frame);assert(sequence->state==NiControllerSequence::kState_EaseOut);
  frame.held=false;HorseReins::Update(0,frame);assert(sequence->state==NiControllerSequence::kState_EaseOut);
  sequence->state=NiControllerSequence::kState_Inactive;
  HorseReins::Update(0,frame);assert(sequence->state==NiControllerSequence::kState_EaseIn);
  frame.enabled=false;HorseReins::Update(0,frame);
  assert(!HorseReins::s_states[0].shown&&sequence->state==NiControllerSequence::kState_Inactive);
  assert(pair.data[0].nSceneRoot->shapes[0].m_flags==1&&pair.data[0].nSceneRoot->shapes[1].m_flags==0);
  frame.enabled=true;HorseReins::Update(0,frame);
  HorseReins::Clear(0);assert(!HorseReins::s_states[0].shown&&sequence->state==NiControllerSequence::kState_Inactive);
  assert(pair.data[0].nSceneRoot->shapes[0].m_flags==1&&pair.data[0].nSceneRoot->shapes[1].m_flags==0);
  HorseReins::Update(0,frame);pair.Replace(0);HorseReins::Update(0,ReinsFrame(pair,false));assert(liveClones==1);
  pair.data[0].controllerMngr->RemoveAll();HorseReins::Update(0,ReinsFrame(pair,false));assert(liveClones==1);
 }
 assert(liveClones==0);
 for(Event event:{Event::Add,Event::Activate,Event::Deactivate})for(unsigned change=0;change<3;++change){
  Pair pair;auto frame=ReinsFrame(pair,false);
  if(event==Event::Deactivate)HorseReins::Update(0,frame);
  trigger=event;callback=[&]{if(change==0)HorseReins::Clear(0);else if(change==1)pair.Replace(0);else ++generation;};
  if(event==Event::Deactivate)HorseReins::Clear(0);else HorseReins::Update(0,frame);
  assert(trigger==Event::None&&!HorseReins::s_states[0].shown);
  callback={};
 }
 assert(liveClones==0);
 std::puts("horse reins lifetime: held/released reversal, visibility restoration, reuse, replacement and callback cancellation passed");
}
'''
production='\n'.join(line for line in (ROOT/'drivables/HorseReins.cpp').read_text().splitlines() if not line.startswith('#include'))
with TemporaryDirectory(prefix='horse-reins-') as directory:
    source=Path(directory)/'reins.cpp';source.write_text(fixture+production+pair+tests)
    exe=Path(directory)/'reins'
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(ROOT),str(source),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
