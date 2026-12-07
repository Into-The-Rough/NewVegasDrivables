"""Rain beads the glass in front of a driver: wet with the rain, blown up the screen at speed, shown only from inside."""
from pathlib import Path
import re
import subprocess
import tempfile
ROOT=Path(__file__).resolve().parents[1]
def flat(path):return re.sub(r'\s+','',(ROOT/path).read_text())
source=r'''
#include "drivables/GlassRainPolicy.h"
#include <cassert>
#include <cmath>
using namespace Drivables::GlassRainPolicy;
int main(){
 Tuning t;
 assert(t.enabled&&t.strength>0&&t.blowSpeed>t.holdSpeed&&t.runDown>0&&t.runUp>0);
 //the glass beads up over its wet time and clears over its dry time, inside 0 to 1
 float wet=0;for(unsigned i=0;i<8;++i)wet=Wet(wet,true,t.wetSeconds/8,t);assert(std::fabs(wet-1)<1e-5f&&Wet(1,true,9,t)==1);
 for(unsigned i=0;i<8;++i)wet=Wet(wet,false,t.drySeconds/8,t);assert(std::fabs(wet)<1e-5f&&Wet(0,false,9,t)==0);
 Tuning snap=t;snap.wetSeconds=snap.drySeconds=0;assert(Wet(0,true,.01f,snap)==1&&Wet(1,false,.01f,snap)==0);
 //still air below the hold speed, full blow at the blow speed, the same backing up, never a step between
 assert(Air(0,t)==0&&Air(t.holdSpeed,t)==0&&Air(t.blowSpeed,t)==1&&Air(999,t)==1&&Air(-t.blowSpeed,t)==1);
 float last=0;for(float v=0;v<60;v+=.05f){float a=Air(v,t);assert(a>=last&&a-last<.02f&&a>=0&&a<=1);last=a;}
 Tuning edge=t;edge.holdSpeed=edge.blowSpeed=20;assert(Air(19,edge)==0&&Air(21,edge)==1);
 //drops run down a standing screen and up a blown one, the track lies behind either way and is longest at the fastest run
 assert(Rate(0,t)==t.runDown&&std::fabs(Rate(1,t)+t.runUp)<1e-6f);
 assert(Trail(Rate(0,t),t)>0&&Trail(Rate(1,t),t)<0&&std::fabs(Trail(Rate(1,t),t)+1)<1e-5f);
 for(float a=0;a<=1;a+=.01f){float trail=Trail(Rate(a,t),t);assert(trail>=-1&&trail<=1);}
 Tuning stuck=t;stuck.runDown=stuck.runUp=0;assert(Trail(Rate(.5f,stuck),stuck)==0);
 //only from behind the glass, only when switched on, scaled by the strength
 assert(Shown(1,false,t)==0&&Shown(1,true,t)==1&&Shown(.5f,true,t)==.5f&&Shown(0,true,t)==0);
 Tuning off=t;off.enabled=false;assert(Shown(1,true,off)==0);
 Tuning half=t;half.strength=.5f;assert(Shown(1,true,half)==.5f);
 //the clocks stay small enough to keep their precision
 assert(std::fabs(Wrap(kClockWrap+1.5f)-1.5f)<1e-3f&&std::fabs(Wrap(-kClockWrap-1.5f)+1.5f)<1e-3f&&Wrap(12)==12);
 return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='glass-rain-') as tmp:
 cpp=Path(tmp)/'test.cpp';exe=Path(tmp)/'test';cpp.write_text(source)
 subprocess.run(['g++','-std=c++17','-O1','-g','-fsanitize=address,undefined','-I'+str(ROOT),str(cpp),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
rain=flat('drivables/GlassRain.cpp')
#wet follows the rain whatever the view, shown only in first person from a glazed ride
assert 's_wet=GlassRainPolicy::Wet(s_wet,RoadWetness::Raining(),dt,s_tuning);' in rain
assert 'GlassRainPolicy::Shown(s_wet,glazed&&pc&&!pc->IsThirdPerson(),s_tuning)' in rain
assert 'PostFx::SetGlassRain(shown,s_seconds,s_run,air,GlassRainPolicy::Trail(rate,s_tuning));' in rain
assert 'PostFx::SetGlassRain(0,0,0,0,0);' in rain
main=flat('Drivables.cpp')
assert main.count('GlassRain::LoadTuning();')==2 and 'GlassRain::Reset();' in main
assert 'GlassRain::Update(s_cfgGlobal.glassRain&&RidePresentationAllowed()&&!MissileCamera::Active()&&IsMotorized(s_playerSession.cfg)&&!HasExposedOccupants(s_playerSession.cfg),s_playerSession.dynamics.forward,dt);' in main
#the presentation test is what keeps the rain off menus, transitions, the flyby and the console
allowed=main[main.index('staticboolRidePresentationAllowed()'):main.index('staticboolMissileCameraAllowed()')]
for need in ('ui->currentMode==1','!ConfigMenu::IsOpen()','s_playerSession.driving','!s_playerSession.transition.phase','!s_cameraTransition.active','director.active','!ConsoleIsOpen()'):assert need in allowed,need
#a frame the game stands still on takes the drops off, the pip-boy is inside the frame they are painted over
still=main[main.index('if(!std::isfinite(dt)||dt<=0.0001f){s_loadAudioFade.Pause();'):]
assert still.index('GlassRain::Hide();')<still.index('return;')
assert 'voidHide(){if(s_shown){' in rain and 'PostFx::SetGlassRain(0,s_seconds,s_run,0,0);}' in rain
assert 'boolRaining(){returns_raining;}' in flat('drivables/RoadWetness.cpp')
#the pass paints the rain under the thermal view, never both, and holds nothing of the device while idle
post=flat('drivables/PostFx.cpp')
assert 'staticboolRainWanted(){returns_rainWet>0&&!s_active;}' in post
assert 'if(RainWanted())PaintRain(device,bb,desc);elsePark(s_rain);if(s_active)PaintThermal(device,bb,prevRT,desc);elsePark(s_thermal);' in post
assert 'else{if(s_scene||s_quad||s_state||s_heat)ReleaseDeviceResources();Park(s_thermal);Park(s_rain);}' in post
assert 'if(pass.parked){pass.effect->OnResetDevice();pass.parked=false;}' in post and 'pass.effect->OnLostDevice();pass.parked=true;' in post
assert 'pass.effect->SetTexture("SceneTex",nullptr);' in post
assert 'ReleaseEffect(s_thermal);ReleaseEffect(s_rain);' in post
#the renderer tells the pass before it resets the device, once registered, and the pass lets go of everything
assert 'staticboolOnDeviceReset(boolbefore,void*){if(before){ReleaseDeviceResources();Park(s_thermal);Park(s_rain);}returntrue;}' in post
assert '0x86BAE0)(renderer,OnDeviceReset,nullptr);' in post and 'if(s_watched||!renderer)return;s_watched=true;' in post
assert 'intr=s_origFrame[site](self,a2,a3);WatchReset();WarmRain();' in post
#the effect is compiled once on the first frame drawn and parked, so the first look through wet glass does not stall
assert 'staticvoidWarmRain(){staticbools_warmed=false;if(s_warmed)return;' in post
assert 's_warmed=true;if(!s_rain.effect&&LoadEffect(device,s_rain))Park(s_rain);}' in post
assert 'WatchReset();WarmRain();if(s_active||RainWanted()){' in post
#nothing is painted without the block that puts the engine's state back
assert 'if(!s_state||FAILED(s_state->Capture()))return;device->SetRenderTarget(0,bb);' in post
#every parameter the pass sets is one the effect declares, and the file it loads ships
fx=(ROOT/'mod/shaders/NewVegasDrivables/GlassRain.fx').read_text()
assert 'Data\\\\Shaders\\\\NewVegasDrivables\\\\GlassRain.fx' in (ROOT/'drivables/PostFx.cpp').read_text()
for name in re.findall(r's_rain\.effect->Set\w+\("(\w+)"',(ROOT/'drivables/PostFx.cpp').read_text())+['SceneTex']:
 assert re.search(r'^(texture|float4)\s+'+name+r';',fx,re.M),name
assert set(re.findall(r'^float4\s+(\w+);',fx,re.M))=={'RainParams','RainFlow','RainRes'}
assert 'compile ps_3_0 PS()' in fx and 'technique GlassRain' in fx
#a track stays inside its own cell: the drop sits within a tenth of the row from the middle
track=float(re.search(r'kTrack = ([\d.]+);',fx).group(1));rows=float(re.search(r'kRunRows = ([\d.]+);',fx).group(1))
assert '(n.x - 0.5) * 0.2' in fx and track<(.5-.1)/rows
#the ini carries the defaults the header holds
ini=(ROOT/'mod/config/DrivablesWeather.ini').read_text()
policy=(ROOT/'drivables/GlassRainPolicy.h').read_text()
def default(name):return float(re.search(r'\b'+name+r' = ([\d.]+)f',policy).group(1))
def setting(key):return float(re.search(r'^'+key+r'=([\d.]+)$',ini,re.M).group(1))
for key,name in (('fGlassRainStrength','strength'),('fGlassWetSeconds','wetSeconds'),('fGlassDrySeconds','drySeconds'),('fGlassHoldSpeed','holdSpeed'),('fGlassBlowSpeed','blowSpeed'),('fGlassRunDown','runDown'),('fGlassRunUp','runUp')):
 assert setting(key)==default(name),key
 assert f'"{key}"' in (ROOT/'drivables/GlassRain.cpp').read_text(),key
assert re.search(r'^bGlassRain=1$',ini,re.M) and 'bool enabled = true;' in policy
project=(ROOT/'DrivablesNVSE.vcxproj').read_text()
for name in ('GlassRain.cpp','GlassRain.h','GlassRainPolicy.h'):assert 'drivables\\'+name in project,name
print('PASS glass rain: wetness, airflow and track policy, view gate, pass order, effect parameters, shipped defaults')
