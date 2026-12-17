"""Preserve unaffected extraction bodies; lifetime changes have a behavioral harness."""
from pathlib import Path
import re
import subprocess
ROOT=Path(__file__).resolve().parents[1]
old=subprocess.check_output(['git','show','4d0f0a5c:Drivables.cpp'],cwd=ROOT,text=True)
new=(ROOT/'drivables/HeadlightRuntime.cpp').read_text()
core=(ROOT/'Drivables.cpp').read_text()
def body(text,name):
 m=re.search(r'^\t(?:static )?[^\n]+\b'+name+r'\([^;]*?\n\t\{',text,re.M);assert m,name
 a=text.index('{',m.start());i=a+1;d=1
 while d:d+=(text[i]=='{')-(text[i]=='}');i+=1
 return text[a:i]
def norm(text):
 #code only, comment wording is not behaviour
 text=re.sub(r'//[^\n]*','',text)
 text=re.sub(r'state\.(headlight\w+|lightsOn)',r's_\1',text)
 text=text.replace('config.','s_cfg.').replace('HasHeadlights(config)','HasHeadlights(s_cfg)')
 for a,b in [('HeadlightWorldPosition(state, refID)','HeadlightWorldPosition()'),('HeadlightForward(state, yaw)','HeadlightForward()'),('HasMountedHeadlights(state)','HasMountedHeadlights()'),('HasHeadlightMount(state)','HasHeadlightMount()'),('LampMaskFor(refID)','LampMaskFor(s_vehRefID)'),('sinf(yaw)','sinf(s_fAlpha)'),('cosf(yaw)','cosf(s_fAlpha)'),('BeamSwing(steer)','BeamSwing(s_fSteerDeg)')]:text=text.replace(a,b)
 text=text.replace('SceneQueries::ProbeRay(query, { world,\n\t\t\t\t{ world.x + dir.x * range, world.y + dir.y * range,\n\t\t\t\tworld.z + dir.z * range }, VehicleFilterInfo(veh, 37) }, { &frac });','ProbeRay(world.x, world.y, world.z,\n\t\t\t\tworld.x + dir.x * range, world.y + dir.y * range,\n\t\t\t\tworld.z + dir.z * range, VehicleFilterInfo(veh, 37),\n\t\t\t\t&frac, nullptr, nullptr, nullptr, nullptr, nullptr);')
 text=text.replace('DefaultHeadlampSound()','s_cfgGlobal.sndHeadlamp').replace('s_cfgGlobal.sndHeadlamp, 1.0f','s_cfgGlobal.sndHeadlamp')
 return re.sub(r'\s+','',text)
for name in ['LampMaskFor','HasMountedHeadlights','CreateStandaloneHeadlight','QueueStandaloneHeadlight','ApplyLampState','RefreshBodyHeadlamps','BreakBodyHeadlamps','LampHitCheck']:
 expected=body(old,name)
 if name=='ApplyLampState':
  expected=expected.replace('{','{ if (ScrapyardCrusher::Pressing(veh)) mask = 3;',1)
 assert norm(expected)==norm(body(new,name)),name
#darkness follows the hour the sky shows, a race can hold that apart from the clock
assert 'hour=sky->gameHour' in re.sub(r'\s+','',body(new,'AutomaticHeadlightsWanted'))
crash=body(new,'CrashLamps').replace('single','s_cfg.motorcycle').replace('"crash", announce','"crash", s_cur == &s_playerSession')
assert norm(crash)==norm(body(old,'CrashLamps'))
assert '{s_hkBody,0,nullptr},veh)' in re.sub(r'\s+','',body(core,'RefreshHeadlightRenderData'))
assert 'MoveVehicleState(s_lampStateMap' not in core and 's_lampStateMap' not in core
assert 'CoreState.h' not in new
print('unchanged headlight bodies and native query context match baseline; lifetime paths covered by HeadlightMountHarness')
