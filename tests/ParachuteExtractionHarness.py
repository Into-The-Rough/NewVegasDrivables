"""Verify moved flight bodies and the native camera handoff contract."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def show(rev,path):
 return subprocess.check_output(['git','show',rev+':'+path],cwd=ROOT,text=True)
#parity proves the extraction, so both sides are pinned to the commits around it
EXTRACTED='c8ee34d9'
old=show('9ca1605f','Drivables.cpp')
comp_old=show('9ca1605f','drivables/CompanionParachutes.inl')
core=show(EXTRACTED,'Drivables.cpp')
runtime=show(EXTRACTED,'drivables/ParachuteRuntime.cpp')
presentation=show(EXTRACTED,'drivables/ParachutePresentation.cpp')
comp=show(EXTRACTED,'drivables/CompanionParachutes.cpp')
cache=show(EXTRACTED,'drivables/AircraftDashboard.h')
live_core=(ROOT/'Drivables.cpp').read_text()
live_moved='\n'.join((ROOT/path).read_text() for path in
 ['drivables/ParachuteRuntime.cpp','drivables/ParachutePresentation.cpp','drivables/CompanionParachutes.cpp'])
def block(text,marker):
 a=text.index(marker);j=text.index('{',a);i=j+1;d=1
 while d:d+=(text[i]=='{')-(text[i]=='}');i+=1
 return text[a:i]
def function(text,name):
 m=re.search(r'^\t(?:static )?[^\n]+\b'+name+r'\([^;]*?\n\t\{',text,re.M);assert m,name
 return block(text,text[m.start():text.index('{',m.start())])[text[m.start():].index('{'):]
def norm(text):
 for a,b in [('GetChuteAnimOverride()','s_chuteAnimOverride'),('ChutePlayerDriving()','s_playerSession.driving'),('ChutePlayerMounting()','s_mountPhase'),('ChuteSupplyEnabled()','s_playerSession.cfg.parachuteSupply'),('ChuteDriveCameraPinned()','s_camPinned'),('DrivablesFrame()','s_updateFrame'),('ChuteSaveReady()','RideSave::s_original'),('ChuteAiDriver(','IsAiSessionDriver('),('ChuteFallActive()','(s_chuteFall.armed || s_chuteState == kChuteOpen)')]:text=text.replace(a,b)
 text=re.sub(r'ChuteLandFiles\(([^)]+)\)',r'kChuteLandKfs[\1]',text)
 text=re.sub(r'[^\n]*Hints::Used\([^\n]*\n','',text)
 text=re.sub(r'[^\n]*(?:s_chuteDeployHeight|Records::)[^\n]*\n','',text)
 text=re.sub(r'RideControls::ControlKeyHeld\((eCtrlID_\w+)\)',r'KeyHeld(input->keyBinds[\1])',text)
 text=re.sub(r'(PlayOneShotVol\("[^"\n]*", 1\.0f), nullptr\)',r'\1)',text)
 return re.sub(r'\s+','',text)
chute=old[old.index('\tenum { kChuteNone,'):old.index('\tvoid Update()\n',old.index('\tenum { kChuteNone,'))]
names=re.findall(r'^\t(?:static )?[^\n;]+\b(\w+)\([^;]*?\n\t\{',chute,re.M)
count=0
for name in names:
 if name=='ProcessPendingDetonate':continue
 new=function(runtime+'\n'+presentation,name)
 if name=='ReleaseParachute':
  handoff=function(core,'ReturnChuteCamera')[1:-1]
  handoff=re.sub(r'\bchase\b','s_chuteSavedChase',handoff)
  handoff=re.sub(r'\bvanity\b','s_chuteSavedVanity',handoff)
  handoff=re.sub(r'\bshoulder\b','s_chuteSavedShoulderX',handoff)
  new=new.replace('ReturnChuteCamera(s_chuteSavedChase, s_chuteSavedVanity, s_chuteSavedShoulderX);',handoff)
 assert norm(function(old,name))==norm(new),name
 count+=1
for marker in ['\tnamespace ChuteInput\n','\tnamespace ParachuteHUD\n']:
 assert norm(block(old,marker))==norm(block(runtime,marker)),marker
assert norm(block(old,'namespace AircraftDashboard\n'))==norm(block(cache,'namespace AircraftDashboard\n'))
assert norm(block(comp_old,'namespace CompanionParachutes\n'))==norm(block(comp,'namespace CompanionParachutes\n'))
for name in re.findall(r'static const char\* const (kChute\w+Kfs)',presentation):
 pattern=r'static const char\* const '+name+r'[^=]+=[\s\S]*?\n\t};'
 assert re.search(pattern,old)[0]==re.search(pattern,presentation)[0],name
assert 'CoreState.h' not in runtime+presentation+comp and 'CoreState.h' not in live_moved
assert 's_chute' not in core and 's_fallPeakVz' not in core
assert 's_chute' not in live_core and 's_fallPeakVz' not in live_core
print(f'{count} complete flight bodies, input/HUD/cache, animation paths and full companion lifecycle preserved by the extraction, live tree keeps the split')
fixture=r'''
#include <cassert>
#include <cstdint>
struct Setting {float unused=0,value=0;};
Setting chaseSetting,vanitySetting,shoulderSetting;
const auto kSetting_ChaseCameraMax=(std::uintptr_t)&chaseSetting;
const auto kSetting_VanityWheelMin=(std::uintptr_t)&vanitySetting;
const auto kSetting_OverShoulderPosX=(std::uintptr_t)&shoulderSetting;
bool s_camPinned=false;
float s_savedChaseMax=0,s_savedVanityMin=0,s_savedShoulderX=0;
void ReturnChuteCamera(float chase,float vanity,float shoulder)
'''+function(live_core,'ReturnChuteCamera')+r'''
int main(){
 ReturnChuteCamera(11,22,33);
 assert(chaseSetting.value==11&&vanitySetting.value==22&&shoulderSetting.value==33);
 assert(s_savedChaseMax==0&&s_savedVanityMin==0&&s_savedShoulderX==0);
 s_camPinned=true;ReturnChuteCamera(44,55,66);
 assert(chaseSetting.value==11&&vanitySetting.value==22&&shoulderSetting.value==33);
 assert(s_savedChaseMax==44&&s_savedVanityMin==55&&s_savedShoulderX==66);
}
'''
with tempfile.TemporaryDirectory() as tmp:
 cpp=Path(tmp)/'test.cpp';cpp.write_text(fixture)
 for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer','-no-pie']]:
  exe=Path(tmp)/'test';subprocess.run(['g++','-std=c++17',*flags,str(cpp),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
print('camera restoration and later drive-camera ownership handoff passed')
