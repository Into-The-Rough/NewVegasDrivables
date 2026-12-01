from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'drivables/SupportDiagnostics.cpp').read_text()
body = source[source.index('\tvoid RecordRay('):source.rfind('}')]
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <string>
using UInt8=uint8_t;using UInt32=uint32_t;using SInt32=int32_t;
struct NiVector3 {float x=0,y=0,z=0;NiVector3()=default;NiVector3(float a,float b,float c):x(a),y(b),z(c){}};
#include "drivables/SceneQueries.h"
#include "drivables/SupportDiagnostics.h"
static bool enabled=true,reenter=false;
static unsigned rays=0,grounds=0,logs=0;
static std::string last;
void Log(const char* format,...) {
 char text[2048];va_list args;va_start(args,format);vsnprintf(text,sizeof(text),format,args);va_end(args);
 ++logs;last=text;
}
namespace Drivables::SceneQueries {
 GroundQueryStats stats;UInt32 rejects=19;
 const GroundQueryStats& Stats(){return stats;}
 UInt32 RejectCount(){return rejects;}
 void RestoreTelemetry(const GroundQueryStats& value,UInt32 r){stats=value;rejects=r;}
 bool ProbeRay(const Context& context,const RayRequest& request,const RayOutputs& out) {
  ++rays;++stats.rays;++rejects;
  assert(request.from.x==request.to.x && request.from.y==request.to.y);
  assert(request.from.z==12680 && request.to.z==12580 && request.filterInfo==37);
  if(reenter)SupportDiagnostics::RecordRay(context,request,{99,0});
  *out.fraction=.24f;*out.complete=true;*out.support=true;
  return true;
 }
 bool ProbeGroundSelected(const Context& context,const GroundRequest& request,const GroundOutputs& out) {
  ++grounds;++stats.rays;++rejects;
  assert(request.policy && request.policy->above==0 && request.policy->below==100);
  assert(request.position.x==348040 && request.position.y==325182 && request.position.z==12680);
  assert(request.ignoreA==nullptr && request.ignoreB==nullptr);
  if(reenter)SupportDiagnostics::RecordRay(context,{{348040,325182,12680},{348041,325183,12580},37},{99,1});
  *out.height=12656;out.trace->candidates=1;
  out.trace->body=reinterpret_cast<UInt8*>(uintptr_t(0x12345678));
  return true;
 }
}
namespace Drivables::SupportDiagnostics {
 bool Enabled(){return enabled;}
'''
fixture += body + r'''
}
int main() {
 using namespace Drivables;using namespace SceneQueries;
 Context c;RayRequest r{{348040,325182,12680},{348041,325183,12580},37};
 SupportDiagnostics::RaySample sample;sample.vehicle=1;
 stats.rays=71;reenter=true;
 for(unsigned frame=0;frame<180;++frame)for(unsigned wheel=0;wheel<4;++wheel) {
  c.frame=frame;sample.wheel=wheel;SupportDiagnostics::RecordRay(c,r,sample);
  assert(stats.rays==71 && rejects==19);
 }
 assert(rays==8 && grounds==8 && logs==8);
 assert(last.find("hit/complete/support 0/0/0")!=std::string::npos);
 assert(last.find("vertical hit/complete/support 1/1/1")!=std::string::npos);
 assert(last.find("selected 1 z 12656.00000 body 12345678")!=std::string::npos);
 assert(r.to.x==348041 && sample.fraction==1 && !sample.hit);
 enabled=false;c.frame=300;SupportDiagnostics::RecordRay(c,r,sample);assert(rays==8);
 enabled=true;sample.wheel=4;SupportDiagnostics::RecordRay(c,r,sample);assert(rays==8);
 sample.wheel=0;c.frame=1;SupportDiagnostics::RecordRay(c,r,sample);assert(rays==9);
 sample.vehicle=2;SupportDiagnostics::RecordRay(c,r,sample);assert(rays==10);
 sample.vehicle=3;r.to.z=r.from.z;SupportDiagnostics::RecordRay(c,r,sample);assert(rays==10);
 puts("PASS production support-ray diagnostics: exact vertical endpoints, cadence, disabled gate, frame reset, reentry, unchanged result and telemetry");
}
'''
with tempfile.TemporaryDirectory() as folder:
    cpp = Path(folder) / 'diagnostics.cpp'
    cpp.write_text(fixture)
    for flags in (['-O2'], ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer']):
        exe = Path(folder) / 'diagnostics'
        subprocess.run(['g++', '-std=c++17', *flags, '-I', str(root), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
