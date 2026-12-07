"""Execute production retirement against unload, shared dialogue and callback lifetimes."""
import ast
import os
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
tree = ast.parse((ROOT / 'tests/SpawnRetirementHarness.py').read_text())
prefix = next(ast.literal_eval(node.value) for node in tree.body
              if isinstance(node, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'prefix' for t in node.targets))
prefix = prefix.split('OWNER')[0]
prefix = prefix.replace('Actor*combatTarget=nullptr;', 'Actor*combatTarget=nullptr;Actor*peer=nullptr;bool dialogue=false;')
prefix = prefix.replace('void StopDialogue(){Event("dialogue",refID);Dispatch("dialogue",refID);}', '''
void StopDialogue(){
 assert(IsPersistent() && !deleted);
 if(peer)peer->dialogue=false;
 dialogue=false;Event("dialogue",refID);Dispatch("dialogue",refID);
 assert(!deleted);
}''')
prefix = prefix.replace('Event("disable",ref->refID);', '''
assert(ref->IsPersistent() && !((Actor*)ref)->dialogue);
Event("disable",ref->refID);''')
owner = '\n'.join(line for line in (ROOT / 'drivables/SpawnRetirement.cpp').read_text().splitlines()
                  if not line.startswith('#include'))
tests = r'''
using namespace Drivables;
Actor rider, peer, replacement;
TESForm base, other;
Process process;
void Fresh()
{
 callback={};s_doomedActors.clear();s_spawnedActorWorld=1;s_updatingDoomedActors=false;
 assert(!s_preparingActors);
 forms.clear();events.clear();game.flags=0;gamePtr=&game;retainProcess=refuseDisable=false;
 base.refID=10;other.refID=11;
 rider={};peer={};replacement={};
 rider.refID=0xFF0022CE;rider.actor=true;rider.baseForm=&base;rider.baseProcess=&process;
 rider.peer=&peer;rider.dialogue=peer.dialogue=true;
 replacement.refID=rider.refID;replacement.actor=true;replacement.baseForm=&base;replacement.baseProcess=&process;
 forms[rider.refID]=&rider;
}
unsigned Count(const char* name)
{
 unsigned count=0;for(auto& e:events)if(e==std::string(name)+":"+std::to_string(rider.refID))++count;return count;
}
//updateprocesslevel's low-process unload branch destroys a ref if getpersists is false
void EngineUnload()
{
 if(!rider.IsPersistent())rider.deleted=true;
}
int main()
{
 Fresh();RetainForRetirement(&rider);RetainForRetirement(&rider);
 assert(rider.IsPersistent()&&Count("retain")==1);
 EngineUnload();assert(!rider.deleted&&peer.dialogue);
 assert(SafeDeleteSpawnedRef(&rider,2));
 assert(rider.disabled&&!rider.baseProcess&&rider.IsPersistent());
 assert(!rider.dialogue&&!peer.dialogue&&!rider.deleted&&Count("dialogue")==1);
 EngineUnload();assert(!rider.deleted);
 SpawnRetirement::Update(1);assert(!rider.deleted&&rider.IsPersistent());
 SpawnRetirement::Update(1);assert(rider.deleted&&!rider.IsPersistent());
 assert(Count("persist")==1&&Count("delete")==1);

 Fresh();rider.actor=false;RetainForRetirement(&rider);assert(rider.IsPersistent()&&Count("retain")==1);
 Fresh();rider.refID=10;RetainForRetirement(&rider);assert(!rider.IsPersistent());
 Fresh();rider.deleted=true;RetainForRetirement(&rider);assert(!rider.IsPersistent());
 RetainForRetirement(nullptr);
 Fresh();game.flags=2;assert(SafeDeleteSpawnedRef(&rider,0));
 assert(!rider.disabled&&!Count("retain")&&!Count("dialogue"));
 game.flags=0;SpawnRetirement::Update(0);assert(rider.deleted&&!peer.dialogue);

 for(bool deferred:{false,true})for(unsigned action=0;action<8;++action){
  Fresh();
  if(deferred){game.flags=2;SafeDeleteSpawnedRef(&rider,0);game.flags=0;}
  bool fired=false;
  callback=[&](const char* at,UInt32 id){
   if(fired||strcmp(at,"dialogue"))return;
   fired=true;assert(s_preparingActors&&!rider.disabled&&!rider.deleted);
   if(action==0){SafeDeleteSpawnedRef(&rider,0);SpawnRetirement::Update(100);}
   if(action==1)SpawnRetirement::Reset(false);
   if(action==2)forms.erase(id);
   if(action==3)forms[id]=&replacement;
   if(action==4)rider.baseForm=&other;
   if(action==5)game.flags=2;
   if(action==6){SpawnRetirement::Reset(false);SafeDeleteSpawnedRef(&rider,0);SpawnRetirement::Update(100);}
   if(action==7){rider.isInCombat=true;SpawnRetirement::Update(100);}
   assert(!rider.deleted&&!replacement.deleted);
  };
  if(deferred)SpawnRetirement::Update(0);else SafeDeleteSpawnedRef(&rider,0);
  callback={};assert(fired&&!s_preparingActors&&!s_updatingDoomedActors);
  if(action>=1&&action<=5)assert(!rider.disabled&&!rider.deleted&&!replacement.deleted);
  if(action==5){game.flags=0;SpawnRetirement::Update(2);assert(rider.deleted);}
  if(action==0||action>=6){SpawnRetirement::Update(2);assert(rider.deleted);}
 }
 //both disable and a live process must succeed before releasing persistence
 Fresh();retainProcess=true;SafeDeleteSpawnedRef(&rider,0);SpawnRetirement::Update(0);
 assert(!rider.deleted&&rider.IsPersistent());
 retainProcess=false;SpawnRetirement::Update(2);assert(rider.deleted);
 Fresh();refuseDisable=true;SafeDeleteSpawnedRef(&rider,0);SpawnRetirement::Update(0);
 assert(!rider.deleted&&rider.IsPersistent());
 refuseDisable=false;SpawnRetirement::Update(2);assert(rider.deleted);
 puts("dialogue retirement: unload hold, shared package cleanup, save/load, recursive delete, reset and recycled identities passed");
}
'''
with TemporaryDirectory(prefix='retirement-dialogue-') as temporary:
    work = Path(temporary)
    cpp = work / 'test.cpp'
    cpp.write_text(prefix + owner + tests)
    for name, flags in [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined',
                                                             '-fno-omit-frame-pointer', '-no-pie'])]:
        exe = work / name
        subprocess.run(['g++', '-std=c++17', '-Wno-multichar', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True, env=dict(os.environ, ASAN_OPTIONS='detect_leaks=1'))
