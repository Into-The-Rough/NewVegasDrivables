"""Load the real pilot through the production reader with unloaded persistent stop doubles."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess
import shutil

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/JourneyContent.cpp').read_text()
source='\n'.join(s for s in source.splitlines() if not s.startswith('#include'))
fixture=r'''
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <sstream>
#include <map>
#include <string>
#include "drivables/JourneyContent.h"
#include "drivables/JourneyLedger.h"
#include "drivables/UserSettings.h"
constexpr unsigned MAX_PATH=260;
int sprintf_s(char* out,const char* fmt,...){va_list a;va_start(a,fmt);int n=vsprintf(out,fmt,a);va_end(a);return n;}
#define sscanf_s sscanf
std::string native(const char*p){std::string s(p);for(char&c:s)if(c=='\\')c='/';return s;}
void fopen_s(FILE** f,const char*p,const char*m){*f=fopen(native(p).c_str(),m);}
unsigned GetPrivateProfileStringA(const char* sec,const char* key,const char* def,char*out,unsigned size,const char*path){
 std::ifstream file(native(path));std::string line,section,value=def;
 while(std::getline(file,line)){if(!line.empty()&&line.back()=='\r')line.pop_back();if(line.empty()||line[0]==';')continue;
 if(line[0]=='['){section=line.substr(1,line.find(']')-1);continue;}
 auto equal=line.find('=');if(section==sec&&line.substr(0,equal)==key)value=line.substr(equal+1);}
 std::snprintf(out,size,"%s",value.c_str());return std::strlen(out);}
unsigned GetPrivateProfileIntA(const char*s,const char*k,int def,const char*p){char b[256];GetPrivateProfileStringA(s,k,"",b,sizeof b,p);return *b?std::strtol(b,nullptr,10):def;}
bool WritePrivateProfileStringA(const char*,const char*,const char*,const char*){return true;}
enum{kFormType_TESQuest=1,kFormType_TESWorldSpace=2};
struct TESForm{unsigned refID=0,typeID=0;virtual bool GetIsReference(){return false;}};
struct TESWorldSpace:TESForm{};
struct Cell{unsigned refID=0;TESWorldSpace*worldSpace=nullptr;bool IsInterior(){return false;}};
struct TESObjectREFR:TESForm{Cell*parentCell=nullptr;Cell*persistentCell=nullptr;bool disabled=false,deleted=false;
 struct{float x=0,y=0,z=0;}position;bool GetIsReference()override{return true;}
 bool IsDeleted(){return deleted;}bool GetDisabled(){return disabled;}
 TESWorldSpace*GetParentWorld(){Cell*c=parentCell?parentCell:persistentCell;return c?c->worldSpace:nullptr;}};
std::map<unsigned,TESForm*> forms;
TESForm*LookupForm(unsigned id){auto i=forms.find(id);return i==forms.end()?nullptr:i->second;}
//the player's switch lives in the user layer, the population keys stay in the shipped file under the game folder
namespace Drivables::UserSettings{std::map<std::string,std::string> user;unsigned flushes=0;
 bool ConfigPath(const char*name,char*path,size_t size){std::snprintf(path,size,"Data\\config\\%s",name);return true;}
 int ReadInt(const Key&k){auto i=user.find(k.key);if(i!=user.end())return std::atoi(i->second.c_str());
  char path[MAX_PATH];ConfigPath(k.shipped,path);return (int)GetPrivateProfileIntA(k.section,k.key,std::atoi(k.fallback),path);}
 void Set(const Key&k,const char*v){user[k.key]=v;}
 bool Flush(){++flushes;return true;}}
namespace Drivables{template<class...T>void Log(const char*,T...){}
 namespace Racing{unsigned ResolveForm(const char*name,unsigned low){return !strcmp(name,"FalloutNV.esm")?low:!strcmp(name,"New Vegas Drivables.esm")?0x2B000000|low:0;}}}
'''
#the production secure scanner has one extra size argument for %c; the portable scanner ignores it.
checks=r'''
int main(){using namespace Drivables::JourneyContent;
 TESForm quest;quest.refID=0x2B47B41E;quest.typeID=kFormType_TESQuest;forms[quest.refID]=&quest;
 TESWorldSpace world,other;world.refID=0xDA726;world.typeID=kFormType_TESWorldSpace;other.refID=77;forms[world.refID]=&world;
 Cell cell;cell.refID=99;cell.worldSpace=&world;Cell wrong;wrong.worldSpace=&other;
 TESObjectREFR stops[4];float x[]={22208,22289.105f,29760,29614.335f},y[]={-32608,-32864.558f,31040,30813.766f},z[]={6966.631f,6955.632f,5508.174f,5516.679f};
 for(unsigned i=0;i<4;++i){stops[i].refID=0x2B47B41F+i;stops[i].position={x[i],y[i],z[i]};stops[i].persistentCell=&cell;
 if(i<2)stops[i].parentCell=&cell;forms[stops[i].refID]=&stops[i];}
 assert(Get().valid&&!Get().approved&&Get().roads[0].ready&&Get().roads[1].ready&&!Failure());
 for(auto&stop:stops)stop.parentCell=nullptr;Reset();assert(Get().valid);
 stops[2].persistentCell=&wrong;Reset();assert(!Get().valid&&strstr(Failure(),"another world"));stops[2].persistentCell=&cell;
 stops[3].disabled=true;Reset();assert(!Get().valid&&strstr(Failure(),"disabled"));stops[3].disabled=false;
 forms.erase(stops[2].refID);Reset();assert(!Get().valid&&strstr(Failure(),"missing"));forms[stops[2].refID]=&stops[2];
 const char*path="Data/config/drivables/journeys/novac188-auto-0.txt";const char*backup="road.backup";
 assert(!std::rename(path,backup));Reset();assert(!Get().valid&&strstr(Failure(),"opened"));assert(!std::rename(backup,path));
 stops[2].position.x+=1000;Reset();assert(!Get().valid&&strstr(Failure(),"parking"));stops[2].position.x-=1000;
 //a generated catalogue for the same world takes over from the pilot manifest; its stops are places
 TESObjectREFR anchors[2];anchors[0].refID=0x90A7B;anchors[1].refID=0x90A7C;
 for(auto&a:anchors){a.persistentCell=&cell;forms[a.refID]=&a;}
 Reset();auto&catalogue=Load(0xDA726);assert(catalogue.valid&&catalogue.count==2&&catalogue.revision==1234&&!catalogue.approved);
 assert(At(0).valid&&At(0).stops[0].anchor==0x90A7B&&At(0).stops[1].anchor==0x90A7C&&At(0).stops[0].parking==0x2B47B41F&&At(0).stops[1].activity==0x2B47B422);
 assert(!At(1).valid&&!At(2).valid);
 assert(std::fabs(At(0).stops[1].parkingAt[0]-29760)<.1f&&std::fabs(At(0).stops[0].activityAt[1]+32877.0f)<.1f);
 assert(!At(0).roads[0].ready&&Select(0)&&Get().roads[0].ready&&Get().roads[1].ready&&Get().index==0&&!strcmp(Get().name.c_str(),"Novac to the 188"));
 assert(!Select(1)&&!Select(5));
 //roads load per trip on demand, the marker graph lists the trips at a settlement, settings clamp
 assert(Roads(0).valid&&Roads(0).roads[1].ready&&!Roads(1).valid&&!Roads(9).valid);
 unsigned edges[8];assert(Edges(0x90A7B,edges,8)==1&&edges[0]==0&&Edges(0x90A7C,edges,8)==1&&Edges(0,edges,8)==0&&Edges(12345,edges,8)==0);
 assert(Population().journeys==8&&Population().loaded==2&&Population().legsMin==2&&Population().legsMax==4);
 assert(Enabled()&&SetEnabled(false)&&!Enabled()&&Drivables::UserSettings::user["bJourneys"]=="0"&&Drivables::UserSettings::flushes==1);
 ReloadSettings();assert(!Enabled());Drivables::UserSettings::user.clear();ReloadSettings();assert(Enabled());
 //a second catalogue rides its own quest at its own pace, its trips follow the first catalogue's and keep to their own line
 TESForm courier;courier.refID=0x2B000123;courier.typeID=kFormType_TESQuest;forms[courier.refID]=&courier;
 Reset();assert(Load(0xDA726).quest==0x2B47B41E&&Load(0xDA726).first==0&&Load(0xDA726).count==2&&Load(0xDA726).cruise==4);
 const auto&line=Load(0xDA726,0x2B000123);assert(line.valid&&line.quest==0x2B000123&&line.first==2&&line.count==1&&line.cruise==8&&line.revision==77);
 assert(At(2).valid&&At(2).line==1&&At(2).cruise==8&&At(2).quest==0x2B000123&&At(2).stops[0].seconds==45&&!strcmp(At(2).name.c_str(),"Goodsprings to Primm"));
 assert(Roads(2).valid&&Roads(0).valid&&Roads(2).travelSeconds[0].back()<Roads(0).travelSeconds[0].back()*.6);
 assert(Edges(0x90A7B,edges,8,0x2B000123)==1&&edges[0]==2&&Edges(0x90A7B,edges,8,0x2B47B41E)==1&&edges[0]==0&&Edges(0x90A7B,edges,8)==2);
 assert(!Load(0xDA726,0x999).valid&&!Load(0xDA726,0x999).quest&&ForQuest(0x2B000123)&&!ForQuest(0x999));
 forms.erase(courier.refID);Reset();assert(Load(0xDA726).valid&&!Load(0xDA726,0x2B000123).valid);forms[courier.refID]=&courier;
 //a catalogue with no usable trip gives way to the pilot manifest
 anchors[1].persistentCell=&wrong;Reset();assert(Load(0xDA726).valid&&Load(0xDA726).count==1&&Get().stops[0].anchor==0);anchors[1].persistentCell=&cell;
 //a world without a catalogue gets the pilot manifest, which names its own world
 Reset();assert(Load(77).count==1&&Load(77).world==0xDA726&&Load(77).valid&&Load(0xDA726).count==2);
 //Prebuild reads catalogues and every valid trip road once and keeps them cached across world switches
 Reset();Prebuild();
 assert(Load(0xDA726).valid&&At(0).roads[0].ready&&At(0).roads[1].ready&&At(2).roads[0].ready&&At(2).roads[1].ready&&!At(1).valid);
 assert(Load(77).count==1&&Load(0xDA726).count==2&&At(0).roads[0].ready&&At(2).roads[1].ready);
 puts("journey reader accepts unloaded persistent stops and reports invalid content precisely");}
'''
with TemporaryDirectory() as tmp:
    folder=Path(tmp)
    shutil.copytree(root/'config/drivables/journeys',folder/'Data/config/drivables/journeys')
    journeys=folder/'Data/config/drivables/journeys'
    catalogue=journeys/'falloutnv_esm-0DA726'
    #the installed Mojave catalogue is replaced by the small test catalogue
    shutil.rmtree(catalogue,ignore_errors=True)
    catalogue.mkdir()
    for d in (0,1):
        shutil.copy(journeys/f'novac188-auto-{d}.txt',catalogue/f'trip-000-{d}.txt')
    (catalogue/'catalogue.ini').write_text('[Catalogue]\nsWorld=FalloutNV.esm:0DA726\niTrips=2\nbApproved=0\niRevision=1234\n'
        '[Trip0]\nsName=Novac to the 188\nsStart=FalloutNV.esm:090A7B\nsEnd=FalloutNV.esm:090A7C\nsOutward=trip-000-0.txt\nsReturn=trip-000-1.txt\n'
        'fParkingStart=22208.0,-32608.0,6975.2\nfParkingEnd=29760.0,31040.0,5527.3\nfActivityStart=22201.1,-32877.0,6975.8\nfActivityEnd=29616.4,30812.5,5516.8\niStopSeconds=90\n'
        '[Trip1]\nsName=Broken\nsStart=FalloutNV.esm:090A7B\nsEnd=FalloutNV.esm:090A7C\nsOutward=trip-001-0.txt\nsReturn=trip-001-1.txt\nfParkingStart=1,2\n')
    line=journeys/'courier_test'
    line.mkdir()
    for d in (0,1):
        rows=[]
        for row in (journeys/f'novac188-auto-{d}.txt').read_text().splitlines():
            parts=row.split()
            if len(parts)==7 and not row.startswith(('#',';')) and float(parts[5])==4:
                parts[5]='8.00'
            rows.append(' '.join(parts) if len(parts)==7 and not row.startswith(('#',';')) else row)
        (line/f'trip-000-{d}.txt').write_text('\n'.join(rows)+'\n')
    (line/'catalogue.ini').write_text('[Catalogue]\nsWorld=FalloutNV.esm:0DA726\niTrips=1\nbApproved=1\niRevision=77\nfCruise=8\n'
        '[Trip0]\nsName=Goodsprings to Primm\nsStart=FalloutNV.esm:090A7B\nsEnd=FalloutNV.esm:090A7C\nsOutward=trip-000-0.txt\nsReturn=trip-000-1.txt\n'
        'fParkingStart=22208.0,-32608.0,6975.2\nfParkingEnd=29760.0,31040.0,5527.3\nfActivityStart=22201.1,-32877.0,6975.8\nfActivityEnd=29616.4,30812.5,5516.8\niStopSeconds=45\n')
    (journeys/'catalogues.ini').write_text('[Catalogue0]\nsWorld=FalloutNV.esm:0DA726\nsDirectory=falloutnv_esm-0DA726\n'
        '[Catalogue1]\nsWorld=FalloutNV.esm:0DA726\nsDirectory=courier_test\nsQuest=New Vegas Drivables.esm:000123\n')
    (folder/'Data/config/DrivablesTraffic.ini').write_text('[Journeys]\nbJourneys=1\niJourneys=8\niLoadedJourneys=2\niLegsMin=2\niLegsMax=4\n')
    cpp,exe=folder/'test.cpp',folder/'test'
    cpp.write_text(fixture+source+checks)
    for flags in [['-O2'],['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer']]:
        subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-Wno-format-extra-args','-Wno-misleading-indentation','-Wno-multichar',*flags,'-I',str(root),str(cpp),'-o',str(exe)],check=True)
        subprocess.run([str(exe)],cwd=tmp,check=True)
