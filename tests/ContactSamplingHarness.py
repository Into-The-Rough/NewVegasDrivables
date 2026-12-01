"""Compare complete production contact sampling and copied session histories."""
from pathlib import Path
from SuspensionFixtureSchema import legacy_bank_schema, legacy_bank_macros
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'build/contact_sampling'
WORK.mkdir(parents=True, exist_ok=True)
old = subprocess.check_output(['git', 'show', '283a41d1:Drivables.cpp'], cwd=ROOT, text=True)
core = legacy_bank_schema((ROOT / 'Drivables.cpp').read_text())
header = (ROOT / 'drivables/ContactSampling.h').read_text()


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def strip(source):
    return '\n'.join(line for line in source.splitlines() if not line.startswith('#include') and line != '#pragma once')


prefix = r'''
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <limits>
#include <type_traits>
#ifndef _MSC_VER
#include <strings.h>
#define _strnicmp strncasecmp
#endif
#include "drivables/Config.h"
#include "dynamics/GroundHitSelection.h"
#include "dynamics/SuspensionContactShadow.h"
#include "dynamics/NativeTyreContact.h"
#include "dynamics/TrackBeltStops.h"
#include <immintrin.h>
struct NiVector3 {
 float x=0,y=0,z=0;
 NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}
 explicit NiVector3(__m128 v){float a[4];_mm_storeu_ps(a,v);x=a[0];y=a[1];z=a[2];}
};
struct Matrix {
 float pitch=0,roll=0;
 __m128 MultiplyVector(__m128 v) const {
  float a[4];_mm_storeu_ps(a,v);float x=a[0],y=a[1],z=a[2];
  float yr=y*std::cos(roll)-z*std::sin(roll), zr=y*std::sin(roll)+z*std::cos(roll);
  return _mm_set_ps(0,x*std::sin(pitch)+zr*std::cos(pitch),yr,x*std::cos(pitch)-zr*std::sin(pitch));
 }
};
struct NiTransform {
 Matrix rotate;float scale=0;NiVector3 translate;
 void operator=(const NiTransform& rhs){rotate=rhs.rotate;translate=rhs.translate;}
};
struct NiNode {NiTransform m_transformWorld;};
static unsigned frame=0,query=0,queries=0;
static unsigned long long digest=1469598103934665603ull;
static void Bytes(const void* data,size_t count){auto p=(const unsigned char*)data;for(size_t i=0;i<count;++i){digest^=p[i];digest*=1099511628211ull;}}
template<class T>void Observe(const T& x){static_assert(std::is_arithmetic_v<T>||std::is_pointer_v<T>);Bytes(&x,sizeof(x));}
template<class T,size_t N>void Observe(const T(&x)[N]){for(auto& v:x)Observe(v);}
void Observe(const NiVector3& v){Observe(v.x);Observe(v.y);Observe(v.z);}
struct TESForm {UInt32 refID=0;const char* editorID="";const char* GetEditorID(){Observe(refID);return editorID;}};
struct TESObjectREFR {UInt32 refID=42;NiVector3 position;NiNode* root=nullptr;TESForm* baseForm=nullptr;NiNode* GetRefNiNode(){return root;}};
#include "drivables/ContactSampling.h"
namespace Drivables {
void Log(const char* fmt,...){char text[1024];va_list args;va_start(args,fmt);int n=vsnprintf(text,sizeof(text),fmt,args);va_end(args);assert(n>=0&&n<int(sizeof(text)));Bytes(text,n);}
Config s_cfg,s_cfgGlobal;
namespace CarCrushClimb { SUPPORTS }
namespace CarCrush { bool IsBound(UInt32){return false;} }
namespace TrackBeltSupport { void Sample(TESObjectREFR*,TESObjectREFR*,const Config&,UInt32,const NiTransform*,const SceneQueries::Context&){Observe(0xBE17u);} }
bool IsWorkerVehicleBase(TESForm*){return false;}
struct Session {ContactSampling::State contacts;} sessions[3];
Session& s_playerSession=sessions[0];Session* s_cur=&s_playerSession;
float s_fAlpha=0,s_fAnchorF=60,s_fAnchorR=55,s_fGndZ[4]={};
float s_dbgGndStep=0;UInt32 s_dbgMiss=0;
TESForm surfaces[]={{1,""},{0x0006253C,""},{3,"MetroExtRailsCurve"},{4,"NVRrailsExtX"},{5,nullptr},{6,"Rock"}};
SceneQueries::Context CurrentSceneQueryContext(){Observe(query);return {nullptr,frame,nullptr};}
'''
names = re.findall(r'^\s*(?:float|bool|UInt32|UInt8\*) (\w+)(?:\[.*?\])? =', block(header, '\t\tstruct State'), re.M)
for name in names:
    prefix += f'#define s_{name} (s_cur->contacts.{name})\n'
for marker in ['\tstatic UInt8 SurfaceClass(', '\tstatic float SurfaceFriction(']:
    prefix += block(old, marker) + '\n'
prefix += "namespace WheelSurfaceRuntime {float Friction(const Config&, UInt8 surface){return SurfaceFriction(surface);}}\n"
prefix += r'''
bool ProbeGroundSelected(float x,float y,float z,UInt32 filter,float* out,int* material,
 TESForm** base,TESObjectREFR* vehicle,TESObjectREFR* ignore,UInt32* owner,UInt8** body,
 NiVector3* normal,GroundContactTrace* trace,const GroundProbePolicy* policy){
 return SceneQueries::ProbeGroundSelected(CurrentSceneQueryContext(),
  {{x,y,z},filter,vehicle,ignore,policy},{out,material,base,owner,body,normal,trace});
}
bool ProbeGround(float x,float y,float z,UInt32 filter,float* out,int* material,
 TESForm** base,TESObjectREFR* vehicle,TESObjectREFR* ignore,UInt32* owner,UInt8** body){
 return ProbeGroundSelected(x,y,z,filter,out,material,base,vehicle,ignore,owner,body,nullptr,nullptr,nullptr);
}
using SceneQueries::ResolveGroundTraceMaterial;
}
namespace Drivables::SceneQueries {
bool ProbeGroundSelected(const Context& context,const GroundRequest& request,const GroundOutputs& out){
 ++queries;unsigned index=query++;
 Observe(context.frame);Observe(request.position);Observe(request.filterInfo);
 Observe(request.ignoreA?request.ignoreA->refID:0);Observe(request.ignoreB?request.ignoreB->refID:0);
 Observe(bool(request.policy));if(request.policy){Observe(request.policy->visualWheelSupport);Observe(request.policy->axleZ);Observe(request.policy->above);Observe(request.policy->below);}
 Observe(bool(out.material));Observe(bool(out.baseForm));Observe(bool(out.ownerRefID));Observe(bool(out.body));Observe(bool(out.normal));Observe(bool(out.trace));
 if(out.material)*out.material=-1;if(out.baseForm)*out.baseForm=nullptr;
 if(out.ownerRefID)*out.ownerRefID=0;if(out.body)*out.body=nullptr;if(out.trace)*out.trace={};
 bool hit=(frame+index)%7!=0;
 float ground=100+std::sin(request.position.x*.01f)*9+std::cos(request.position.y*.01f)*13;
 if(frame%29==0)ground+=180;
 if(request.policy&&request.policy->visualWheelSupport&&GroundHitSelection::ClassifyVisualWheelSupport(ground,request.policy->axleZ,false)!=GroundHitSelection::kAccept)hit=false;
 if(!hit)return false;
 int material=int((frame+index)%12)-1;
 UInt32 owner=100+index;UInt8* body=(UInt8*)(std::uintptr_t(256+index));
 *out.height=ground;if(out.material)*out.material=material;
 if(out.baseForm)*out.baseForm=&surfaces[(frame/11+index)%6];
 if(out.ownerRefID)*out.ownerRefID=owner;if(out.body)*out.body=body;
 if(out.trace){out.trace->valid=true;out.trace->frame=frame;out.trace->serial=index;
  out.trace->rayX=request.position.x;out.trace->rayY=request.position.y;out.trace->hitZ=ground;
  out.trace->normal={0,0,1};out.trace->ownerRefID=owner;out.trace->body=body;
  out.trace->material=material;out.trace->candidates=index+1;}
 return true;
}
void ResolveGroundTraceMaterial(GroundContactTrace& trace){Observe(trace.serial);trace.material=int(trace.serial%9);}
}
namespace Drivables {
'''
baseline = '\tconstexpr UInt32 kForm_MetroExtRailsStrait01=0x0006253C;\n\tconstexpr float kProbeOriginLimit=90.0f;\n'
for marker in ['\tstatic float ProbeLean(', '\tstatic bool IsRailTrackForm(', '\tstatic void UpdateSuspensionContactPlane(', '\tvoid SampleSuspensionContacts(']:
    baseline += block(old, marker) + '\n'
current = '}\n' + strip((ROOT / 'drivables/ContactSampling.cpp').read_text()) + '\nnamespace Drivables {\n'
for marker in ['\tstatic float ContactMaterialFriction(', '\tvoid SampleSuspensionContacts(']:
    current += block(core, marker) + '\n'


def fields(source, marker):
    text = block(source, marker)
    text = text[text.index('{') + 1:-1]
    result = []
    for line in text.splitlines():
        line = line.split('//')[0].strip()
        if not line:
            continue
        match = re.match(r'(?:float|bool|UInt32|UInt8\*?|SInt32|int|NiVector3|GroundContactTrace)\s+(.*);$', line)
        assert match, line
        declarations = re.sub(r'=\s*\{[^}]*\}', '', match[1])
        for declaration in declarations.split(','):
            result.append(re.match(r'\s*(\w+)', declaration).group(1))
    return result


observe = ''
for kind, source, marker in [
    ('GroundContactTrace', (ROOT / 'drivables/SceneQueries.h').read_text(), '\tstruct GroundContactTrace'),
    ('ContactSampling::State', header, '\t\tstruct State'),
    ('SuspensionContactFrame', header, '\tstruct SuspensionContactFrame')]:
    observe += 'void Observe(const ' + kind + '& value){' + ''.join('::Observe(value.' + field + ');' if field != 'groundTrace'
                else 'for(const auto& t:value.groundTrace)Observe(t);' for field in fields(source, marker)) + '}\n'
checks = r'''
void Replay(){
 TESObjectREFR vehicle,ignore;ignore.refID=43;
 for(frame=0;frame<10000;++frame){
  s_cur=&sessions[(frame/61)%3];if(frame%193==0)s_cur->contacts={};
  if(frame%227==0)std::swap(sessions[0],sessions[1]);
  s_cfg=Config();s_cfg.bicycle=(frame/67)%3==0;s_cfg.motorcycle=s_cfg.bicycle&&frame%2;
  s_cfg.tandemRear=(frame/71)%2;s_cfg.dynamicsTrace=(frame/97)%2;
  s_cfg.nodeWheels=frame%2;s_cfg.wheelHalfWidthF=8;s_cfg.wheelHalfWidthR=8;
  s_cfg.hkPatchSamples=frame%8;s_cfg.hkPatchFraction=float(frame%11)*.1f;
  s_cfg.wheelRadF=20+frame%12;s_cfg.wheelRadR=24+frame%8;
  s_cfg.probeRear2X=-80;s_cfg.restLenF=30+frame%7;s_cfg.restLenR=35+frame%9;
  s_cfg.gripSoft=.7f;s_cfg.gripHard=1.2f;s_cfg.gripWood=frame%3?1.1f:3;s_cfg.gripMetal=frame%3?.4f:0;
  s_fAlpha=frame*.07f;s_fAnchorF=60+frame%5;s_fAnchorR=55+frame%7;
  vehicle.position={float(frame%90),float(frame%110),100+float(frame%13)};
  if(frame%37==0)s_planePitchPrev=std::numeric_limits<float>::quiet_NaN();
  if(frame%41==0)s_planeRollPrev=3;
  query=0;SuspensionContactFrame result;
  SampleSuspensionContacts(&vehicle,&ignore,37,result);
  assert(query<=(s_cfg.tandemRear?14u:20u));
  Observe(result);for(auto& session:sessions)Observe(session.contacts);
  ::Observe(s_dbgMiss);::Observe(s_dbgGndStep);
  for(unsigned w=0;w<4;++w)s_fGndZ[w]=result.ground[w];
  if(frame%47==0){result.ground[0]+=3;UpdateSuspensionContactPlane(result,s_cfg,70,50,s_cfg.bicycle?0:40);Observe(result);Observe(s_cur->contacts);}
 }
 assert(queries>50000);printf("%llu %u\n",digest,queries);
}
}
int main(){Drivables::Replay();}
'''


prefix=prefix.replace('SUPPORTS',block((ROOT/'drivables/CarCrushClimb.cpp').read_text(),'bool Supports(const Config&'))

if __name__ == '__main__':
    native = '--native' in sys.argv
    def windows(path):
        return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()
    modes = [('Win32', [])] if native else [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])]
    for mode, flags in modes:
        results = []
        for name, production in [('baseline', baseline), ('current', current)]:
            cpp, exe = WORK / (name + '.cpp'), WORK / (name + '_' + mode)
            run_checks = checks if name == 'baseline' else checks.replace('UpdateSuspensionContactPlane(result,s_cfg,', 'ContactSampling::UpdatePlane(s_cur->contacts,result,s_cfg,')
            cpp.write_text(prefix + production + observe + run_checks)
            if native:
                exe = exe.with_suffix('.exe')
                bat = WORK / (name + '.bat')
                command = 'cl /nologo /std:c++17 /EHsc /O2 /I"' + windows(ROOT) + '" "' + windows(cpp) + '" /Fe:"' + windows(exe) + '"'
                bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
                subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', windows(bat)], cwd=WORK, check=True)
            else:
                subprocess.run(['g++', '-std=c++17', *flags, '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True)
            results.append(subprocess.check_output([str(exe)], text=True).strip())
        assert results[0] == results[1], results
        print(mode, '10000 frames: complete samples, histories, query/log order and statistics match', results[0], flush=True)
