"""Run the production recall decision across cells and callback invalidation."""
import ast
import re
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/HorseWhistle.cpp').read_text()

def block(text, marker):
    start = text.index(marker)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

fixture = next(ast.literal_eval(n.value) for n in ast.parse(
    (root / 'tests/HorseWhistlePackageHarness.py').read_text()).body
    if isinstance(n, ast.Assign) and any(isinstance(t, ast.Name) and t.id == 'fixture' for t in n.targets))
fixture = fixture.replace('struct Cell {', 'struct World {unsigned refID=10;} world,otherWorld;\nstruct Cell { unsigned refID=20;World* worldSpace=&world;')
fixture = fixture.replace('} cell;', '} cell,adjacent,elsewhere;')
fixture = fixture.replace('struct Actor {', '''struct NiVector3 {float x=0,y=0,z=0;};
struct AnimData {void* nSceneRoot=this;void* idleAnim=nullptr;void* queuedIdleAnim=nullptr;};
struct Actor { NiVector3 position;''')
fixture = fixture.replace('struct PlayerCharacter:Actor {', '''using TESObjectREFR=Actor;
struct PlayerCharacter:Actor {
 bool IsThirdPerson(){return false;} bool GetSitSleepState(){return false;} bool GetHasKnockedState(){return false;}''')
fixture = fixture.replace('struct {unsigned horseRefID=0;} s_horseWhistleGesture;',
                          block(source, 'struct HorseWhistleGesture') + ';\nHorseWhistleGesture s_horseWhistleGesture;')
for marker in ['bool HorseWhistlePlayerOutdoors(', 'bool HorseWhistleSameSpace(', 'float HorseWhistleDistance(', 'void StartHorseWhistle(']:
    fixture = fixture.replace(block(fixture, marker), '')
fixture = fixture.replace('namespace RideContinuation { struct Token {}; Token Capture(){return {};} bool Current(const Token&){return true;} }',
    'unsigned generation=0;namespace RideContinuation {struct Token{unsigned gen;};Token Capture(){return {generation};}bool Current(const Token& t){return t.gen==generation;}}')
fixture += r'''
bool water=false,navmesh=true;unsigned moves=0,navQueries=0,sounds=0,at=0;
void Callback(unsigned);
namespace HorseMount {AnimData data;AnimData* WhistleAnimData(PlayerCharacter*,bool){return &data;}}
bool ActorInWater(Actor*){return water;}
void CornerMessage(const char*){}
const char* MountNounOf(Actor*){return "horse";}
namespace MountNoun {template<size_t N> const char* Expand(const char* text,const char*,char (&)[N]){return text;}}
void SuspendHorseFollowForWhistle(unsigned id){assert(id==42);Callback(1);}
void ReleaseHorseWaitForInteraction(unsigned id){assert(id==42);Callback(2);}
void PlayHorseWhistleSound(){++sounds;Callback(3);}
void AnnounceHorseWhistle(Actor*){Callback(4);}
bool FindHorseWhistleSummonPoint(PlayerCharacter*,NiVector3& p){++navQueries;p={-1400,0,0};return navmesh;}
void MoveToRef(Actor* h,Actor* p,float x,float y,float z){++moves;h->parentCell=p->parentCell;h->position={p->position.x+x,p->position.y+y,p->position.z+z};Callback(5);}
void SetAngleZ(Actor*,float,float,float){Callback(6);}
'''
production = block(source, 'struct HorseWhistleState') + ';\nHorseWhistleState s_horseWhistle;\n'
production += block(source, 'enum HorseWhistlePackageResult') + ';\n'
production += '\n'.join(re.findall(r'constexpr float kHorseWhistle(?:RetryDelay|TravelSpeed|MaxTime)[^;]+;', source)) + '\n'
production += block(source, 'static float HorseWhistleTravelTime(') + '\n'
for marker in ['bool HorseWhistleSameSpace(', 'bool HorseWhistlePlayerOutdoors(', 'float HorseWhistleDistance(',
               'static bool OwnsWhistlePackage(', 'void ClearHorseWhistle(', 'static bool RefreshWhistleRequest(',
               'static HorseWhistlePackageResult StartHorseWhistlePackage(', 'static void StartHorseWhistle(',
               'void ResetHorseWhistle(']:
    production += block(source, marker) + '\n'
checks = r'''
void Callback(unsigned where){if(at==where){++generation;ResetHorseWhistle();playerAvailable=available=false;}}
void Process::StopInterruptPackage(){assert(!s_horseWhistle.horseRefID);package=nullptr;}
BackUpPackage* Actor::AddBackUpPackage(Actor*,void*,unsigned){++creates;baseProcess->package=&own;Callback(7);return &own;}
void Reset(){
 horse={};player={};process={};cell={};adjacent={};elsewhere={};elsewhere.worldSpace=&otherWorld;
 player.position={0,0,0};horse.position={1200,0,0};horse.parentCell=&adjacent;
 available=playerAvailable=true;water=false;navmesh=true;at=moves=navQueries=sounds=creates=0;
 s_horseWhistle={};s_horseWhistleGesture={};HorseOwnership::active=42;s_driving=s_mountPhase=hostile=false;
}
int main(){
 for(auto* location:{&cell,&adjacent}){
  Reset();horse.parentCell=location;StartHorseWhistle(false);
  assert(!moves&&!navQueries&&creates==1&&s_horseWhistle.package==&own);
 }
 Reset();horse.position={100,0,0};StartHorseWhistle(false);assert(!moves&&!creates&&!sounds);
 for(unsigned level:{1,2,3}){
  Reset();process.processLevel=level;StartHorseWhistle(false);
  assert(!moves&&!navQueries&&!creates&&s_horseWhistle.waitingForLoad);
  process.processLevel=0;assert(StartHorseWhistlePackage(42)==kHorseWhistlePackageStarted);assert(!moves&&creates==1);
 }
 Reset();horse.baseProcess=nullptr;StartHorseWhistle(false);assert(!moves&&s_horseWhistle.waitingForLoad);
 for(bool unloaded:{false,true}){
  Reset();if(unloaded)horse.loaded=false;else horse.parentCell=&elsewhere;
  StartHorseWhistle(false);assert(moves==1&&navQueries==1);
 }
 Reset();horse.loaded=false;navmesh=false;StartHorseWhistle(false);assert(!moves&&!creates&&!sounds);
 Reset();adjacent.interior=true;StartHorseWhistle(false);assert(moves==1);
 Reset();cell.interior=true;StartHorseWhistle(false);assert(!moves&&!creates);
 Reset();water=true;StartHorseWhistle(false);assert(!moves&&!creates);
 for(unsigned callback:{1,2,3,4,5,6,7}){
  Reset();at=callback;if(callback==5||callback==6)horse.parentCell=&elsewhere;
  StartHorseWhistle(false);
  assert(!available&&!playerAvailable&&!s_horseWhistle.horseRefID&&!s_horseWhistle.package);
  assert(moves==(callback==5||callback==6));assert(creates==(callback==7));
 }
 puts("recall: loaded adjacent cells pathfind, low process waits, distant catchup and callback cancellation passed");
}
'''
with tempfile.TemporaryDirectory(prefix='whistle-recall-') as tmp:
    cpp, exe = Path(tmp)/'recall.cpp', Path(tmp)/'recall'
    cpp.write_text(fixture+production+checks)
    subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-no-pie','-I',str(root),str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
