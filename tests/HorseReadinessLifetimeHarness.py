"""Actual AI readiness and caller continuations across the native stop event."""
from pathlib import Path
import argparse,ast,re,subprocess,difflib
ROOT=Path(__file__).resolve().parents[1];BASE='afa85250'
p=argparse.ArgumentParser();p.add_argument('--source-root',type=Path,default=ROOT);p.add_argument('--native',action='store_true');args=p.parse_args()
WORK=ROOT/'build/core_to_10000/horse_readiness'/('native' if args.native else 'host');WORK.mkdir(parents=True,exist_ok=True)
def block(s,m):
 a=s.index(m);b=s.index('{',a);d=0
 for item in re.finditer(r'//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|[{}]',s[b:],re.S):
  if item.group()=='{':d+=1
  elif item.group()=='}':
   d-=1
   if not d:return s[a:b+item.end()]
 raise AssertionError(m)
tree=ast.parse((ROOT/'tests/HorseRiderEndLifetimeHarness.py').read_text())
PREFIX=ast.literal_eval(next(n.value for n in tree.body if isinstance(n,ast.Assign) and any(isinstance(t,ast.Name)and t.id=='PREFIX' for t in n.targets)))
PREFIX=PREFIX[:PREFIX.index('void Run()')]
CELL='struct Cell{UInt32 refID=17;bool attached=true,interior=false;void*worldSpace=(void*)1;';assert PREFIX.count(CELL)==1
PREFIX=PREFIX.replace(CELL, 'struct World{UInt32 refID=99;}world;struct Cell{UInt32 refID=90;unsigned loadingStage=4;bool attached=true,interior=false;World*worldSpace=&world;')
PREFIX=PREFIX.replace('struct Bank{bool driving', 'struct Bank{int rideSource=7,companionCatchup=0;bool driving')
PREFIX=PREFIX.replace('TOKEN\n}', '''constexpr int kRide_Companion=7;
#define s_cfg (s_cur->cfg)
namespace CompanionMountCatchup{bool Update(int&,const decltype(Bank::cfg)&,unsigned,Actor*,Actor*,bool,float){Event("catchup");return false;}}
TOKEN
}''')
PREFIX=PREFIX.replace('HELPERS','void ResetHorseSlope(Rider&r){Event("reset slope");r.slopeWritten=false;}\nHELPERS')
PREFIX=PREFIX.replace('return route==2||route==3?s_ai[0]:s_player;', 'return s_ai[0];')
INERTIA='namespace HorseInertia{void Clear(unsigned){}}';assert PREFIX.count(INERTIA)==1
PREFIX=PREFIX.replace(INERTIA,'void InertiaClear();namespace HorseInertia{void Clear(unsigned){InertiaClear();}}')
MAIN=r'''
bool result=false;unsigned tailCalls=0;bool inertiaBump=false;
void InertiaClear(){if(inertiaBump)++s_cycleAPGeneration;}
void CoreFrame(){Actor*mount=&horse;Actor*npc=&rider;unsigned index=0;float dt=.1f;
CORE_BLOCK
++tailCalls;Event("frame tail");}
void Run(){auto&r=Selected();switch(route){case 0:result=AiSceneReady(r,&rider,&horse);break;case 1:result=StoredAiSceneReady(r);break;case 2:result=AiReady(0,&rider,&horse);break;case 3:CoreFrame();break;default:abort();}}
void Setup(unsigned which,unsigned mode=0){Reset(0,which);Selected().suspended=true;tailCalls=0;result=false;inertiaBump=false;
 if(mode==1)veto=true;if(mode==2)riderSequence.state=horseSequence.state=2;if(mode==3)riderSequence.state=horseSequence.state=5;
 if(mode==4){riderData.queuedIdleAnim=&queuedRider;horseData.queuedIdleAnim=&queuedHorse;}
 if(mode==5)riderData.idleAnim=nullptr;if(mode==6)horseData.idleAnim=nullptr;
 if(mode==7)Selected().suspended=false;if(mode==8)cell.attached=false;
 if(mode==9){riderProcess.data=nullptr;}if(mode==10){horseProcess.data=nullptr;}
 if(mode==11){activeRider.idleForm=&foreign;activeHorse.idleForm=&foreign;}
 events.clear();}
bool Same(){if(!captured||memcmp(&s_player,&sentinels[0],sizeof(Rider)))return false;for(unsigned i=0;i<kMaxAiSessions;++i)if(memcmp(&s_ai[i],&sentinels[i+1],sizeof(Rider)))return false;return !memcmp(rootMotion,rootSentinels,sizeof rootMotion);}
void Check(bool okay,const char*s){++checks;if(!okay){++failures;printf("FAIL %s route%u mutation%u edge%u\n",s,route,mutation,eventAt);}}
void Valid(){for(unsigned route=0;route<4;++route)for(unsigned mode=0;mode<12;++mode){Setup(route,mode);Run();auto&r=Selected();printf("state %u %u %u %u %u %lu %u %u\n",route,mode,unsigned(result),unsigned(r.suspended),unsigned(r.slopeWritten),(unsigned long)r.requests,unsigned(r.currentClip),tailCalls);for(auto&e:events)printf(" %s\n",e.c_str());}}
void Reentry(){for(bool v:{false,true})for(unsigned r=0;r<4;++r)for(unsigned edge=1;edge<=2;++edge)for(unsigned m=1;m<=18;++m){Setup(r);veto=v;eventAt=edge;mutation=m;Run();Check(!result&&!tailCalls&&Same(),"replacement pair preserved");Check(eventCount==edge&&events.size()==postEventIndex,"no stale resume work");}
 for(unsigned which:{19u,20u})for(unsigned r=0;r<4;++r){Setup(r);mutation=which;allocated=new AnimData(which==19?riderData:horseData);if(which==19)riderProcess.data=allocated;else horseProcess.data=allocated;Run();Check(freed&&!result&&!tailCalls&&Same()&&events.size()==postEventIndex,"freed pair data protected");}
 for(bool bump:{false,true}){Setup(0,8);SeedHold();inertiaBump=bump;Run();Check(!result&&HoldReleased()&&(Selected().requests==5)==bump,"suspend releases the reload seat hold on every return");}
 printf("readiness: %u checks, %u failures\n",checks,failures);}
int main(int argc,char**argv){assert(argc==2);if(!strcmp(argv[1],"valid"))Valid();else if(!strcmp(argv[1],"reentry"))Reentry();else if(!strcmp(argv[1],"red")){Setup(0);mutation=18;Run();Check(Same(),"same bank resume clobbers replacement");}else if(!strcmp(argv[1],"uaf")){Setup(0);mutation=20;allocated=new AnimData(horseData);horseProcess.data=allocated;Run();}else abort();return failures?1:0;}
'''
def read(name,old):return subprocess.check_output(['git','show',BASE+':'+name],cwd=ROOT,text=True) if old else(args.source_root/name).read_text()
def make(old):
 source=read('drivables/HorseMount.cpp',old);core=read('Drivables.cpp',old)
 s=PREFIX.replace('SDK_STOP',block((ROOT/'nvse/GameProcess.h').read_text(),'__forceinline void StopIdle()'))
 tokens=['RideContinuation::Token RideContinuation::Capture(','bool RideContinuation::Current(']
 if not old:tokens+=['RideContinuation::PlayerToken RideContinuation::CapturePlayer(','bool RideContinuation::CurrentPlayer(']
 s=s.replace('TOKEN','\n'.join(block(core,m)for m in tokens))
 s=s.replace('RELOAD','void SeedHold(){}bool HoldReleased(){return true;}' if old else 'void SeedHold(){heldSeat={};heldSeat.m_uiRefCount=2;Selected().reloadSeat=&heldSeat;Selected().reloadHold=true;}bool HoldReleased(){return heldSeat.m_uiRefCount==1&&!Selected().reloadSeat&&!Selected().reloadHold;}')
 s=s.replace('TYPES','\n'.join(block(source,m)+';'for m in ['enum Clip :','enum Action :','enum DeathClip :','enum HitClip :','enum TetherClip :','struct Entry\n','struct MountedPat\n','struct Rider\n','static const Entry kEntries[kClipCount]']))
 helpers='\n'.join(block(source,m)for m in ['static AnimData* StableActorAnimData(','static bool StableAiPair(','static bool IsOurs(','static bool IsHorseAction(','static void ForgetHorseSlope(','static void ForgetVisual(','static void ClearCurrentActionState(','static void ResetActionState(','static void ClearHitState(']+([] if old else ['static void EndReloadHold(']))
 helpers+='\n'+block(source,'struct PairContinuation')+';\n'+block(source,'static PairContinuation CapturePair(AnimData*')+'\n'
 helpers+='\n'.join(block(source,m)for m in ['static void SuspendRider(','static bool AiSceneReady(','static Rider* AiRider(','static bool StoredAiSceneReady(','bool AiReady('])
 caller=block(block(core,'static void UpdateAiLivingMount('),'if (s_cur->rideSource == kRide_Companion && index < kMaxAiSessions)')
 return s.replace('HELPERS',helpers)+MAIN.replace('CORE_BLOCK',caller)
def win(p):return subprocess.check_output(['wslpath','-w',str(p)],text=True).strip()
def build(cpp,exe,flags):
 if not args.native:subprocess.run(['g++','-std=c++17',*flags,'-I',str(ROOT),str(cpp),'-o',str(exe)],check=True);return
 bat=exe.with_suffix('.bat');cmd=subprocess.list2cmdline(['cl','/nologo','/std:c++17','/EHsc',*flags,'/I'+win(ROOT),win(cpp),'/Fe:'+win(exe)])
 bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n'+cmd+'\nexit /b %errorlevel%\n');subprocess.run(['/mnt/c/Windows/System32/cmd.exe','/c',win(bat)],cwd=WORK,check=True)
for label,old in [('before',True),('after',False)]:(WORK/(label+'.cpp')).write_text(make(old))
for name,flags in ([('win32',['/O2','/fp:precise']),('rtc',['/Od','/RTC1'])]if args.native else[('optimized',['-O2']),('sanitized',['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie'])]):
 exes=[]
 for label in ['before','after']:
  exe=WORK/(label+'_'+name+('.exe'if args.native else''));build(WORK/(label+'.cpp'),exe,flags);exes.append(exe)
 outputs=[subprocess.check_output([str(exe),'valid'])for exe in exes];assert outputs[0]==outputs[1],''.join(difflib.unified_diff(outputs[0].decode().splitlines(True),outputs[1].decode().splitlines(True)))
 red=subprocess.run([str(exes[0]),'red'],capture_output=True);assert red.returncode==1; (WORK/(name+'_red.log')).write_bytes(red.stdout+red.stderr)
 green=subprocess.check_output([str(exes[1]),'reentry']);(WORK/(name+'_checks.log')).write_bytes(green)
 if name=='sanitized':
  red=subprocess.run([str(exes[0]),'uaf'],capture_output=True);assert red.returncode and b'heap-use-after-free'in red.stderr;(WORK/'baseline_uaf.log').write_bytes(red.stdout+red.stderr)
 print(name,len(outputs[1].splitlines()),'valid records;',green.decode().strip(),flush=True)
