"""run the production route loader against references read from the installed esm."""
from pathlib import Path
from tempfile import TemporaryDirectory
import argparse
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT.parent / 'esp-mcp-server'))
from espfmt.parser import PluginFile

parser = argparse.ArgumentParser()
parser.add_argument('--source', type=Path, default=ROOT/'drivables/Racing.cpp')
parser.add_argument('--plugin', default='IvanpahRaceway.esm')
parser.add_argument('--route', default='ivanpah')
parser.add_argument('--course', type=Path, default=Path('/mnt/d/Modding/VNV/mods/Ivanpah Raceway'))
args = parser.parse_args()
source = args.source.read_text()
start = source.index('static bool LoadTrack()')
end = source.index('\n\tstatic bool InWorld()', start)
loader = source[start:end]
plugin = PluginFile(str(args.course/args.plugin))
route = (args.course/f'config/drivables/races/{args.route}.txt').read_text()
types = {'WRLD': 'kFormType_TESWorldSpace', 'STAT': 'kFormType_TESObjectSTAT',
         'ACTI': 'kFormType_TESObjectACTI', 'NPC_': 'kFormType_TESNPC'}
setup = []
#the route names its world, a merged plugin carries several
world_low = next(int(r.rsplit(None, 1)[1], 16) for r in route.splitlines() if r.startswith('world '))
world = next(fid for fid in plugin.type_index['WRLD'] if fid >> 24 == 1 and (fid & 0xffffff) == world_low)
persistent = next(fid for fid in plugin.worldspace_cells[world] if plugin.records[fid].flags & 0x400)
for record in sorted(plugin.records.values(), key=lambda r: r.offset):
    fid = record.form_id
    if record.type == 'NPC_':
        setup.append(f'npcs[{fid}].refID={fid};npcs[{fid}].typeID=kFormType_TESNPC;')
    elif record.type in types:
        setup.append(f'forms[{fid}]={{{fid},{types[record.type]}}};')
    elif record.type in ('REFR', 'ACHR') and fid in plugin.cell_children[persistent]:
        fields = {s.type: s.data for s in plugin.read_record(fid)[1]}
        base = struct.unpack('<I', fields['NAME'])[0]
        #the native reference loader looks up its base when it encounters NAME.
        setup.append(f'refs[{fid}]={{{fid},LookupForm({base}),&world}};')
course_checks = []
for line in route.splitlines():
    if line.startswith('course_ref '):
        _, ref, base, _, _ = line.split()
        ref, base = int(ref, 16)|0x01000000, int(base, 16)|0x01000000
        course_checks.append(f'assert(Ref({ref}) && Ref({ref})->baseForm && Ref({ref})->baseForm->refID=={base});')

course_rows=[r.split() for r in route.splitlines() if r.startswith('course_ref ')]
hazard_count=sum(r.startswith('hazard ') for r in route.splitlines())
base_id=(int(course_rows[0][2],16)|0x01000000) if course_rows else 0
fixture = r'''
#include "dynamics/RaceCore.h"
#include "dynamics/PluginWord.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdarg>
#include <map>
#include <strings.h>
#define _stricmp strcasecmp
using namespace RaceCore;
namespace PluginWord = Drivables::PluginWord;
using UInt32=unsigned;
constexpr UInt32 kGetRefWorldspace=0x575D70;
enum {kFormType_TESWorldSpace=1,kFormType_TESObjectSTAT,kFormType_TESObjectACTI,kFormType_TESNPC};
struct TESForm {UInt32 refID=0,typeID=0;};
struct TESNPC:TESForm {struct {struct {const char* m_data="Racer";}name;}fullName;};
struct TESWorldSpace:TESForm {};
struct TESObjectREFR {UInt32 refID=0;TESForm* baseForm=nullptr;TESWorldSpace* world=nullptr;};
struct Config {bool havokDrive=true,bicycle=false,motorcycle=false,hoverBike=false,livingMount=false;};
struct Owned {UInt32 id=0,base=0;};
struct CourseRef {Owned ref;unsigned category=0,tier=1;};
constexpr unsigned kCourseRefs=96,kMaxCourseLevel=3;
bool s_attempted=false,s_loaded=false;
struct Course {const char* plugin;const char* route;const char* name;unsigned world;};
const Course kCourses[]={{"COURSE_PLUGIN","unused","test",COURSE_WORLD_LOW}};
constexpr unsigned kCourseCount=1;unsigned s_courseIndex=0;
Track s_track;
unsigned s_vehicleCount=0,s_driverCount=0,s_graphicCount=0,s_courseCount=0,s_defaultLaps=2;
UInt32 s_playerVehicle=0,s_world=0,s_forms[4]={},s_vehicles[16]={},s_drivers[16]={};
char s_driverNames[16][48]={};
Owned s_graphics[kMaxGates][2];
CourseRef s_course[kCourseRefs];
std::map<UInt32,TESForm> forms;
std::map<UInt32,TESNPC> npcs;
std::map<UInt32,TESObjectREFR> refs;
TESWorldSpace world;
TESForm* LookupForm(UInt32 id){
 auto n=npcs.find(id);if(n!=npcs.end())return &n->second;
 auto f=forms.find(id);return f!=forms.end()?&f->second:nullptr;
}
TESObjectREFR* Ref(UInt32 id){auto r=refs.find(id);return r!=refs.end()?&r->second:nullptr;}
//vehicle bases live below the world blocks when the course plugin is New Vegas Drivables.esm itself
UInt32 Resolve(const char* mod,unsigned low){
 if(low>0xffffff)return 0;
 if(!strcmp(mod,"New Vegas Drivables.esm")&&low<0x10000)return 0x02000000|low;
 return !strcmp(mod,"COURSE_PLUGIN")?0x01000000|low:0;
}
enum VehicleKind {InvalidVehicle,Cars,Bicycles};
VehicleKind VehicleForBase(UInt32 id){return (id>>24)==2?Cars:InvalidVehicle;}
Config* ProfileForForm(UInt32 id){static Config c;return (id>>24)==2?&c:nullptr;}
template<class R> R ThisCall(unsigned address,TESObjectREFR* ref){assert(address==0x575D70);return ref->world;}
void Log(const char* fmt,...){va_list a;va_start(a,fmt);vprintf(fmt,a);va_end(a);putchar('\n');}
struct LogScope{};
const char* routePath=nullptr;
int fopen_s(FILE** file,const char*,const char* mode){*file=fopen(routePath,mode);return !*file;}
template<class... A> int sscanf_s(const char* line,const char* fmt,A... args){return sscanf(line,fmt,args...);}
int sscanf_s(const char* line,const char* fmt,char* mod,unsigned size,unsigned* id){
 assert(size==128);return sscanf(line,fmt,mod,id);
}
int sscanf_s(const char* line,const char* fmt,unsigned* a,unsigned* b,unsigned* c,unsigned* d){
 return sscanf(line,!strcmp(fmt,"forms %lx %lx %lx %lx")?"forms %x %x %x %x":fmt,a,b,c,d);
}
constexpr int _TRUNCATE=0;
template<size_t N> void strncpy_s(char(&dest)[N],const char* from,int){snprintf(dest,N,"%s",from);}
'''
tests = r'''
int main(int argc,char** argv){
 setvbuf(stdout,nullptr,_IONBF,0);
 assert(argc==3);routePath=argv[1];world.refID=COURSE_WORLD_FULL;
 SETUP
 COURSE_CHECKS
 if(!strcmp(argv[2],"missing-base"))forms.erase(COURSE_BASE);
 if(!strcmp(argv[2],"wrong-type"))forms[COURSE_BASE].typeID=kFormType_TESObjectACTI;
 bool loaded=LoadTrack();
 printf("RESULT loaded=%u course=%u\n",loaded,s_courseCount);
 if(strcmp(argv[2],"valid")){assert(!loaded);puts("PASS invalid config rejected");return 0;}
 assert(loaded && s_courseCount==COURSE_COUNT && s_track.hazardCount==HAZARD_COUNT);
 puts("PASS production loader accepts all installed course entries");
 auto authored=refs;
 for(unsigned i=0;i<s_courseCount;++i)refs.erase(s_course[i].ref.id);
 assert(LoadTrack());
 puts("PASS course references unavailable at startup do not invalidate static config");
 refs=authored;
 for(unsigned i=0;i<s_courseCount;++i)refs[s_course[i].ref.id].world=nullptr;
 assert(LoadTrack());
 puts("PASS unattached course references do not invalidate static config");
 refs=authored;
 unsigned visible=0;while(visible<s_graphicCount && !s_graphics[visible][0].id)++visible;
 assert(visible<s_graphicCount);
 if(visible)assert(!s_forms[2] && !s_graphics[0][0].id && !s_graphics[0][1].id
   && !s_graphics[0][0].base && !s_graphics[0][1].base);
 TESObjectREFR checkpoint=refs[s_graphics[visible][0].id];refs.erase(checkpoint.refID);
 assert(!LoadTrack() && s_attempted);
 refs[checkpoint.refID]=checkpoint;
 bool started=false;
 auto CornerMessage=[](const char*){};
 auto start=[&](){START_GUARD started=true;};
 start();assert(started && s_loaded);
 puts("PASS race start retries an earlier failed startup load after references arrive");
}
'''.replace('SETUP', '\n'.join(setup)).replace('COURSE_CHECKS', '\n'.join(course_checks))
fixture=fixture.replace('COURSE_PLUGIN',args.plugin).replace('COURSE_WORLD_LOW', str(world & 0xffffff))
tests=tests.replace('COURSE_WORLD_FULL', str(world))
tests=tests.replace('COURSE_BASE',str(base_id)).replace('COURSE_COUNT',str(len(course_rows))).replace('HAZARD_COUNT',str(hazard_count))
start_guard = source.split('static void Start()\n\t{', 1)[1].split('if (!RaceWeapons::InitHooks()', 1)[0]
tests = tests.replace('START_GUARD', start_guard)
with TemporaryDirectory(prefix='race-load-') as tmp:
    cpp, exe, config = [Path(tmp)/p for p in ('test.cpp', 'test', 'ivanpah.txt')]
    cpp.write_text(fixture+loader+tests)
    config.write_text(route)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    '-fno-omit-frame-pointer', '-I'+str(ROOT), str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe), str(config), 'valid'], check=True)
    for case in (('missing-base', 'wrong-type') if course_rows else ()):
        subprocess.run([str(exe), str(config), case], check=True)
    malformed=[('bad-line', route+'not_a_route_command\n')]
    banks=[r for r in route.splitlines() if r.startswith('bank ')]
    if banks:
        malformed += [('missing-bank', route.replace(banks[-1]+'\n', '', 1)),
                      ('bad-bank', route.replace(banks[0], 'bank nan', 1)),
                      ('steep-bank', route.replace(banks[0], 'bank 2', 1))]
    graphic_rows=[r for r in route.splitlines() if r.startswith('graphics ')]
    malformed.append(('missing-checkpoint', route.replace(graphic_rows[1], 'graphics 000000 000000', 1)))
    if graphic_rows[0]=='graphics 000000 000000':
        malformed.append(('half-finish', route.replace(graphic_rows[0], 'graphics 000000 '+graphic_rows[1].split()[2], 1)))
    else:
        malformed.append(('missing-finish', route.replace(graphic_rows[0], 'graphics 000000 000000', 1)))
    if course_rows:
        malformed += [('duplicate', route+' '.join(course_rows[0])+'\n'),
                      ('bad-tier', route.replace(' '.join(course_rows[0]), ' '.join(course_rows[0][:-1]+['4'])))]
    for case, text in malformed:
        config.write_text(text)
        subprocess.run([str(exe), str(config), case], check=True)
