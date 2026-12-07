"""Replay hull codecs, wire bytes and registry call order against 674ed851."""
from pathlib import Path
import argparse
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
BASE = '674ed851'
parser = argparse.ArgumentParser()
parser.add_argument('--native', action='store_true')
parser.add_argument('--output-dir', type=Path)
parser.add_argument('--core', type=Path, default=ROOT / 'Drivables.cpp')
args = parser.parse_args()
core = args.core.read_text()
old = subprocess.check_output(['git', 'show', BASE + ':Drivables.cpp'], cwd=ROOT, text=True)
assert 'HullPersistence::Save(ser);' in core


def block(source, marker):
    start = source.index(marker)
    end = source.index('{', start) + 1
    depth = 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def strip(source):
    return '\n'.join(line for line in source.splitlines() if not line.startswith(('#include', '#pragma')))


interface = block((ROOT / 'nvse/PluginAPI.h').read_text(), 'struct NVSESerializationInterface\n') + ';\n'
prefix = r'''
#ifdef _MSC_VER
#define NOMINMAX
#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#else
#include <cstring>
#define COPY_BYTES(a,b,n) std::memcpy(a,b,n)
using UInt8=unsigned char;using UInt16=unsigned short;using UInt32=unsigned;
using PluginHandle=UInt32;
INTERFACE
#endif
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <set>
#include "drivables/HullPersistence.h"
#include <map>
#include <vector>
#include <string>
#include <algorithm>
#ifdef NDEBUG
#error assertions must remain enabled
#endif
static_assert(sizeof(UInt32)==4&&sizeof(float)==4);
std::vector<std::string> trace;
void Log(const char* fmt,...){char b[256];va_list a;va_start(a,fmt);vsnprintf(b,sizeof b,fmt,a);va_end(a);trace.emplace_back(b);}
UInt32 Bits(float x){UInt32 b;std::memcpy(&b,&x,4);return b;}
float Float(UInt32 b){float x;std::memcpy(&x,&b,4);return x;}
std::vector<UInt8> input,output;UInt32 cursor=0,resolveMode=0;bool openOK=true;UInt32 recordVersion=0;
void Append(std::vector<UInt8>& b,UInt32 n){for(unsigned i=0;i<4;++i)b.push_back(UInt8(n>>(8*i)));}
bool Open(UInt32 t,UInt32 v){recordVersion=v;Log("open %08X %u",t,v);return openOK;}
void Write32(UInt32 n){Log("write %08X",n);Append(output,n);}
bool WriteData(const void* p,UInt32 n){Log("data %u",n);auto b=static_cast<const UInt8*>(p);output.insert(output.end(),b,b+n);return false;}
UInt32 Read32(){Log("read32");if(input.size()-cursor<4)return 0;UInt32 n=0;for(unsigned i=0;i<4;++i)n|=UInt32(input[cursor++])<<(8*i);return n;}
UInt32 ReadData(void* p,UInt32 n){Log("read-data %u",n);n=std::min(n,UInt32(input.size()-cursor));if(n)std::memcpy(p,input.data()+cursor,n);cursor+=n;return n;}
bool Resolve(UInt32 id,UInt32* out){Log("resolve %08X",id);if(resolveMode&(1u<<(id%4)))return false;*out=(resolveMode&16)?0:(id>>24)==0xFF?id:id+((resolveMode&32)?0x1000000:0);return true;}
NVSESerializationInterface Make(){NVSESerializationInterface s={};s.OpenRecord=Open;s.WriteRecord32=Write32;s.WriteRecordData=WriteData;s.ReadRecord32=Read32;s.ReadRecordData=ReadData;s.ResolveRefID=Resolve;return s;}
NVSESerializationInterface stream=Make();
namespace Drivables::OneBody {
struct HullState {UInt32 profileForm=0;float hp=-1;bool destroyPending=false,groundOnConfigure=false;};
std::map<UInt32,HullState> s_hulls;
GETTERS
MIGRATION_FIXTURE
struct Imported {UInt32 hull,profile,bits,legacy;UInt32 version;};
std::vector<Imported> imports;std::vector<std::pair<UInt32,UInt32>> pairs;
void ImportHull(UInt32 h,UInt32 b,float hp,UInt32 actor,UInt32 savedVersion){Log("hull %08X %08X %08X %08X",h,b,Bits(hp),actor);imports.push_back({h,b,Bits(hp),actor,savedVersion});REGISTER_HULL}
void ImportPair(UInt32 c,UInt32 h){Log("pair %08X %08X",c,h);pairs.emplace_back(c,h);REGISTER_PAIR}
}
'''.replace('INTERFACE', interface)
onebody = (ROOT / 'drivables/OneBody.cpp').read_text()
frozen_registry = subprocess.check_output(['git', 'show', BASE + ':drivables/OneBody.cpp'], cwd=ROOT, text=True)
getters = []
for marker, trace in [('UInt32 HullCount()', 'count'), ('void GetHullRecord(', 'row')]:
    body = block(onebody, marker)
    assert body == block(frozen_registry, marker)
    getters.append(body.replace('{', '{ ::Log("' + trace + '");', 1))
prefix = prefix.replace('GETTERS', '\n'.join(getters))

migration_fixture = r'''
bool testMigration = false;
struct TESForm { UInt32 refID=0,typeID=0; bool actor=false; bool IsActor() const { return actor; } };
struct TESObjectREFR : TESForm { TESForm* baseForm=nullptr; };
struct Actor : TESObjectREFR {
 bool dead=false; bool GetDead() const { return dead; }
 struct { float current=0, maximum=0;
  float GetActorValue(int) const { return current; }
  float GetBaseActorValue(int) const { return maximum; }
 } avOwner;
};
Actor actor;
TESForm actorBase;
constexpr UInt32 kFormType_TESObjectREFR=1, savedHull=0xFF001234, variant=0x03000D91;
TESForm hullBase;
TESObjectREFR hullRef;
std::map<UInt32,float> maxima;
TESForm* LookupForm(UInt32 id) {
 if (id==actor.refID) return &actor;
 if (id==savedHull) return &hullRef;
 return maxima.count(id)||id==variant ? &actorBase : nullptr;
}
constexpr int kAVCode_Health=16;
std::set<UInt32> s_pendingCfg, s_condemned;
std::map<UInt32, UInt32> s_migratedHull;
UInt32 s_destroyPending=0;
bool s_destroyPoll=false;
UInt32 ProfileFormForHullBase(UInt32 id) { return id==variant ? 0x03000B49 : maxima.count(id) ? id : 0; }
const float* ProfileForForm(UInt32 id) { auto it=maxima.find(id); return it==maxima.end()?nullptr:&it->second; }
float ProfileHealth(UInt32 id) { return maxima.at(id); }
UInt32 BuiltinVehicleLow(UInt32 id) { return id>>24==3 ? (id&0xFFFFFF) : 0; }
'''
migration_fixture += block(onebody, 'static UInt32 HealProfileForm(') + '\n'
for marker in ['ImportHull', 'ImportPair']:
    migration_fixture += block(onebody, 'void ' + marker + '(').replace('void ' + marker, 'void Register' + marker[6:], 1) + '\n'


tail = r'''
unsigned cases=0;
void Reset(){trace.clear();input.clear();output.clear();cursor=resolveMode=0;openOK=true;OneBody::s_hulls.clear();OneBody::imports.clear();OneBody::pairs.clear();}
void Emit(){printf("case %u cursor %u\n",cases++,cursor);for(auto& s:trace)puts(s.c_str());for(UInt8 b:output)printf("%02X",unsigned(b));puts("");}
void SaveCases(){
 for(unsigned count=0;count<=64;++count)for(bool allowed:{false,true}){
  Reset();openOK=allowed;
  for(unsigned n=0;n<count;++n){UInt32 id=100+count-n;OneBody::s_hulls[id]={id+0x1000000,Float(0x3F012300+n)};}
  TestSave(&stream);assert(output.size()==(allowed?4+16*count:0));
  if(allowed){std::vector<UInt8> expected;Append(expected,count);for(auto& [id,row]:OneBody::s_hulls){Append(expected,id);Append(expected,row.profileForm);Append(expected,Bits(row.hp));Append(expected,0);}assert(expected==output);}else assert(trace.size()==1);
  Emit();
 }
 for(UInt32 bits:{0u,0x80000000u,0xBF800000u,0x7F800000u,0xFF800000u,0x7FC12345u}){Reset();OneBody::s_hulls[0xFF123456]={0,Float(bits)};TestSave(&stream);assert(output.size()==20&&std::memcmp(output.data()+12,&bits,4)==0);Emit();}
}
std::vector<UInt8> HullBytes(UInt32 version,UInt32 count){std::vector<UInt8> b;Append(b,count);for(UInt32 i=0;i<count;++i){Append(b,5+i);Append(b,10+i);Append(b,0x42C80000+i);if(version>=2)Append(b,15+i);}return b;}
void LoadCases(){
 for(UInt32 type:{UInt32('DRVO'),UInt32('DRVH'),UInt32('NONE')})for(UInt32 version=0;version<=HullPersistence::kRecordVersion+1;++version)for(resolveMode=0;resolveMode<64;++resolveMode){
  UInt32 mode=resolveMode;Reset();resolveMode=mode;input=HullBytes(version,3);TestLoad(&stream,type,version,UInt32(input.size()));
  bool valid=(type=='DRVO'&&version==1)||(type=='DRVH'&&version>=1&&version<=HullPersistence::kRecordVersion);
  if(!valid)assert(trace.empty()&&cursor==0&&OneBody::imports.empty()&&OneBody::pairs.empty());
  else assert(cursor==(type=='DRVO'?28:UInt32(input.size())));
  for(const auto& row:OneBody::imports)assert(row.version==version);
  Emit();
 }
 for(UInt32 version=1;version<=HullPersistence::kRecordVersion;++version)for(unsigned n=0;n<=60;++n){
  Reset();input=HullBytes(version,3);input.resize(n);
  TestLoad(&stream,'DRVH',version,UInt32(input.size()));
  assert(cursor<=input.size());
  UInt32 need=4+3*(version>=2?16u:12u);
  if(n<need)assert(OneBody::imports.empty());
  else assert(OneBody::imports.size()==3);
  Emit();
 }
 for(unsigned n=0;n<=36;++n){
  Reset();input=HullBytes(2,3);input.resize(n);
  TestLoad(&stream,'DRVO',1,UInt32(input.size()));
  assert(cursor<=input.size());
  if(n<28)assert(OneBody::pairs.empty());
  Emit();
 }
 //corrupt truncated counts must be rejected without spinning
 for(UInt32 badCount:{4097u,0xFFFFFFFFu}){
  Reset();Append(input,badCount);Append(input,5);Append(input,10);Append(input,0x42C80000);Append(input,0);
  TestLoad(&stream,'DRVH',2,UInt32(input.size()));
  assert(OneBody::imports.empty());
  Reset();Append(input,badCount);Append(input,5);Append(input,10);
  TestLoad(&stream,'DRVO',1,UInt32(input.size()));
  assert(OneBody::pairs.empty());
 }
 //a complete record above 4096 entries written by Save must round-trip cleanly on Load
 {
  Reset();
  constexpr UInt32 kLarge=4097;
  for(UInt32 i=0;i<kLarge;++i) OneBody::s_hulls[0xFF000001u+i]={0x01000001u+i,100.0f+float(i%10)};
  TestSave(&stream);
  assert(output.size()==4+16*kLarge);
  input=output;
  assert(recordVersion==HullPersistence::kRecordVersion);
  TestLoad(&stream,'DRVH',recordVersion,UInt32(input.size()));
  assert(OneBody::imports.size()==kLarge);
  assert(OneBody::imports[0].hull==0xFF000001u&&OneBody::imports[kLarge-1].hull==0xFF000001u+kLarge-1);
  Reset();
  Append(input,kLarge);
  for(UInt32 i=0;i<kLarge;++i){Append(input,0xFF010001u+i);Append(input,0xFF020001u+i);}
  TestLoad(&stream,'DRVO',1,UInt32(input.size()));
  assert(OneBody::pairs.size()==kLarge);
 }
 for(UInt32 id:{0u,1u,0xFF123456u})for(UInt32 actor:{0u,3u})for(UInt32 bits:{0u,0x80000000u,0xBF800000u,0x7F800000u,0xFF800000u,0x7FC12345u}){
  Reset();Append(input,2);for(unsigned row=0;row<2;++row){Append(input,id);Append(input,8);Append(input,bits);Append(input,actor);}
  TestLoad(&stream,'DRVH',2,UInt32(input.size()));
  assert(OneBody::imports.size()==2);
  UInt32 expectedBits=std::isfinite(Float(bits))?bits:Bits(-1.0f);
  for(auto& r:OneBody::imports)assert(r.hull==id&&r.profile==8&&r.bits==expectedBits&&r.legacy==actor);
  Emit();
 }
 //unresolved base passes 0 so HealProfileForm rebuilds it instead of aliasing an unrelated plugin form
 Reset();resolveMode=1u<<2;input=HullBytes(2,1);TestLoad(&stream,'DRVH',2,UInt32(input.size()));
 assert(OneBody::imports.size()==1&&OneBody::imports[0].profile==0);Emit();
 Reset();resolveMode=1u<<1;input=HullBytes(2,1);TestLoad(&stream,'DRVH',2,UInt32(input.size()));
 assert(OneBody::imports.empty());assert(std::find(trace.begin(),trace.end(),"resolve 0000000A")==trace.end());Emit();
 Reset();Append(input,1);Append(input,5);Append(input,10);resolveMode=1u<<1;TestLoad(&stream,'DRVO',1,UInt32(input.size()));
 assert(OneBody::pairs.empty()&&std::find(trace.begin(),trace.end(),"resolve 0000000A")==trace.end());Emit();
}
MIGRATION_CASES
}
int main(){Drivables::SaveCases();if(RUN_LOAD){Drivables::LoadCases();Drivables::MigrationCases();}printf("%u hull codec cases\n",Drivables::cases);}
'''

migration_cases = r'''
void MigrationCases(){
 using namespace OneBody;
 testMigration=true;
 const UInt32 apc=0x03000C72, vertibird=0x03000B49, other=0x04000C72, cleaner=0x03000D40, jet=0x03000DA0, hull=savedHull;
 const UInt32 interceptor=0x03000C8A;
 hullRef.typeID=kFormType_TESObjectREFR;hullRef.baseForm=&hullBase;hullBase.refID=variant;
 maxima={{interceptor,4800},{vertibird,8000},{apc,9600},{other,9600},{cleaner,1600},{jet,4000}};
 const auto read=[&](UInt32 type,UInt32 version){cursor=0;TestLoad(&stream,type,version,UInt32(input.size()));};
 const auto check=[&](float hp){
  assert(s_hulls.at(hull).hp==hp);
  assert(s_hulls.at(hull).destroyPending==(hp>=0&&hp<1));
  TestSave(&stream);assert(recordVersion==HullPersistence::kRecordVersion);
  s_hulls.clear();input=output;resolveMode=0;read('DRVH',recordVersion);
  assert(s_hulls.at(hull).hp==hp);
  assert(s_hulls.at(hull).destroyPending==(hp>=0&&hp<1));
  ++cases;
 };
 for(UInt32 version:{1u,2u}){
  struct Sample { UInt32 profile; float saved,expected; };
  for(const auto& sample:std::vector<Sample>{{interceptor,800,2400},{apc,1600,9600},{apc,400,2400},{apc,0,0},{apc,.5f,.5f},
    {apc,-1,-1},{apc,2000,2000},{other,400,400},{cleaner,200,400},{jet,1200,2000},{0,400,2000},{variant,400,2000}}){
   Drivables::Reset();
   Append(input,1);Append(input,hull);Append(input,sample.profile);Append(input,Bits(sample.saved));
   if(version==2)Append(input,5);
   read('DRVH',version);check(sample.expected);
  }
  Drivables::Reset();resolveMode=32;
  Append(input,1);Append(input,hull);Append(input,apc-0x01000000);Append(input,Bits(400));
  if(version==2)Append(input,0);
  read('DRVH',version);check(2400);
  Drivables::Reset();maxima[apc]=10000;
  Append(input,1);Append(input,hull);Append(input,apc);Append(input,Bits(400));
  if(version==2)Append(input,0);
  read('DRVH',version);check(400);maxima[apc]=9600;
 }
 for(const auto& sample:std::vector<std::pair<UInt32,float>>{{interceptor,1200},{interceptor,2400},{interceptor,0},{interceptor,-1},{apc,1200}}){
  Drivables::Reset();Append(input,1);Append(input,hull);Append(input,sample.first);Append(input,Bits(sample.second));Append(input,0);
  read('DRVH',3);check(sample.first==interceptor&&sample.second>0?sample.second*2:sample.second);
 }
 actor.refID=7;actor.actor=true;actor.baseForm=&actorBase;actorBase.refID=apc;
 for(float hp:{150.0f,0.0f,-1.0f}){
  Drivables::Reset();actor.avOwner.current=hp;actor.avOwner.maximum=600;
  Append(input,1);Append(input,actor.refID);Append(input,hull);read('DRVO',1);
  assert(s_condemned.count(actor.refID)&&s_migratedHull[actor.refID]==hull);
  check(hp>0?2400.0f:hp);
 }
 Drivables::Reset();actorBase.refID=variant;actor.avOwner.current=150;actor.avOwner.maximum=600;
 Append(input,1);Append(input,actor.refID);Append(input,hull);read('DRVO',1);check(2000);
 assert(s_hulls.at(hull).profileForm==vertibird);actorBase.refID=apc;
 Drivables::Reset();actor.dead=true;actor.avOwner.current=200;
 Append(input,1);Append(input,actor.refID);Append(input,hull);read('DRVO',1);check(0);
 Drivables::Reset();actor.dead=false;actor.avOwner.current=1;actor.avOwner.maximum=12000;
 Append(input,1);Append(input,actor.refID);Append(input,hull);read('DRVO',1);check(1);
 Drivables::Reset();Append(input,1);Append(input,actor.refID+1);Append(input,hull);read('DRVO',1);check(-1);
 for(UInt32 version:{1u,2u}){
  Drivables::Reset();Append(input,1);Append(input,hull);Append(input,apc);Append(input,Bits(12000));
  if(version==2)Append(input,0);
  read('DRVH',version);check(9600);
 }
 Drivables::Reset();Append(input,1);Append(input,hull);Append(input,interceptor);Append(input,Bits(5000));Append(input,0);
 read('DRVH',3);check(4800);
 Drivables::Reset();actorBase.refID=apc;actor.avOwner.current=15000;actor.avOwner.maximum=12000;
 Append(input,1);Append(input,actor.refID);Append(input,hull);read('DRVO',1);check(9600);
 using HullPersistence::UpgradeHealth;
 for(UInt32 version=1;version<=HullPersistence::kRecordVersion+2;++version){
  const bool migrates=version<4;
  assert(UpgradeHealth(version,0xC8A,1200,4800)==(migrates?(version<3?3600.0f:2400.0f):1200.0f));
  assert(UpgradeHealth(version,0xC72,12000,9600)==(migrates?9600.0f:12000.0f));
  assert(UpgradeHealth(version,0xC72,12000,9600,9600)==(migrates?9600.0f:12000.0f));
  assert(UpgradeHealth(version,0xC72,900,9600,9600)==900.0f);
  assert(UpgradeHealth(version,0xC72,2000,9600)==2000.0f);
  assert(UpgradeHealth(version,0xC72,12000,10000)==12000.0f);
  ++cases;
 }
 testMigration=false;
}
'''

work = args.output_dir or ROOT / 'build/core_to_10000/hull_persistence' / ('native' if args.native else 'host')
work.mkdir(parents=True, exist_ok=True)
sources = []
for label, source in [('before', old), ('after', core)]:
    code = prefix
    after = label == 'after'
    code = code.replace('MIGRATION_FIXTURE', migration_fixture if after else '')
    code = code.replace('REGISTER_HULL', 'if(testMigration)RegisterHull(h,b,hp,actor,savedVersion);' if after else '')
    code = code.replace('REGISTER_PAIR', 'if(testMigration)RegisterPair(c,h);' if after else '')
    if not after:
        code = code.replace('UInt32 actor,UInt32 savedVersion)', 'UInt32 actor,UInt32 savedVersion=2)')
    if label == 'after':
        code += '#ifdef _MSC_VER\n#include "drivables/HullPersistence.cpp"\n#else\n'
        code += strip((ROOT / 'drivables/HullPersistence.cpp').read_text()) + '\n#endif\n'
    code += 'namespace Drivables {\nvoid TestSave(NVSESerializationInterface* ser){\n'
    if label == 'before':
        code += block(source, "if (ser->OpenRecord('DRVH', 2))")
    else:
        save = block(source, 'void SerSave(')
        assert save.count('HullPersistence::Save(ser);') == 1
        assert save.index('CaptureParkedPose(') < save.index('HullPersistence::Save(') < save.index('RestingVehicle::Save(')
        code += 'HullPersistence::Save(ser);'
    code += '\n}\nvoid TestLoad(NVSESerializationInterface* ser,UInt32 type,UInt32 version,UInt32 length){(void)length;if(false){}\n'
    if label == 'before':
        code += block(source, "else if (type == 'DRVO'") + '\n' + block(source, "else if (type == 'DRVH'")
    else:
        branch = "else if (type == 'DRVO' || type == 'DRVH')\n\t\t\t\tHullPersistence::Load(ser, type, version, length);"
        assert branch in source
        load = block(source, 'void SerLoad(')
        assert load.index('Dynamite::Load(') < load.index(branch) < load.index('RestingVehicle::Load(')
        code += branch
    code += '\n}\n' + tail.replace('RUN_LOAD', 'false' if label == 'before' else 'true')
    code = code.replace('MIGRATION_CASES', migration_cases if after else 'void MigrationCases(){}')
    path = work / (label + '.cpp')
    path.write_text(code)
    sources.append(path)


def win(path):
    return subprocess.check_output(['wslpath', '-w', str(path)], text=True).strip()


modes = ([('optimized', ['/O2', '/fp:precise']), ('rtc', ['/Od', '/RTC1', '/fp:precise'])] if args.native else
         [('optimized', ['-O2']), ('sanitized', ['-O1', '-g', '-fsanitize=address,undefined', '-fno-omit-frame-pointer', '-no-pie'])])
for mode, flags in modes:
    outputs = []
    for source in sources:
        exe = work / (source.stem + '_' + mode + ('.exe' if args.native else ''))
        if args.native:
            bat = work / (source.stem + '_' + mode + '.bat')
            command = subprocess.list2cmdline(['cl', '/nologo', '/std:c++20', '/EHsc', '/DRUNTIME', '/DRUNTIME_VERSION=0x040020D0', *flags,
                '/I' + win(ROOT), '/I' + win(ROOT / 'internal'), '/I' + win(ROOT / 'nvse'), win(source), '/Fe:' + win(exe)])
            bat.write_text('@echo off\ncall "C:\\Program Files\\Microsoft Visual Studio\\2022\\Community\\VC\\Auxiliary\\Build\\vcvars32.bat" >nul\n' + command + '\nexit /b %errorlevel%\n')
            subprocess.run(['/mnt/c/Windows/System32/cmd.exe', '/c', win(bat)], cwd=work, stdin=subprocess.DEVNULL, check=True)
        else:
            subprocess.run(['g++', '-std=c++17', '-Wno-multichar', *flags, '-I', str(ROOT), str(source), '-o', str(exe)], check=True)
        output = subprocess.check_output([str(exe)], stdin=subprocess.DEVNULL)
        (work / (source.stem + '_' + mode + '.out')).write_bytes(output)
        outputs.append(output)
    #the current record retains the v2 payload layout
    before_lines = outputs[0].decode().splitlines()[:-1]
    after_lines = outputs[1].decode().splitlines()[:len(before_lines)]
    header = f"open {int.from_bytes(b'DRVH', 'big'):08X}"
    declaration = (ROOT / 'drivables/HullPersistence.h').read_text()
    version = re.search(r'kRecordVersion\s*=\s*(\d+)', declaration).group(1)
    current_header = header + ' ' + version
    assert before_lines.count(header + ' 2') == 136 and after_lines.count(current_header) == 136
    assert [current_header if line == header + ' 2' else line for line in before_lines] == after_lines, mode
    print(mode, outputs[1].decode().splitlines()[-1], len(outputs[1]), 'validated trace bytes', flush=True)
