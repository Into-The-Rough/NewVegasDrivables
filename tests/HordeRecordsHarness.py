"""Exercise the production score store against real files and failed atomic replacement."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/HordeRecords.cpp').read_text()
source='\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture=r'''
#include "drivables/HordeRecords.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <limits>
#include <string>
#include <algorithm>
#include <fstream>
#include <filesystem>
using DWORD=unsigned;
constexpr unsigned MAX_PATH=260,MOVEFILE_REPLACE_EXISTING=1,MOVEFILE_WRITE_THROUGH=8;
static std::string root;
static bool renameFails=false,longPath=false;
DWORD GetModuleFileNameA(void*,char* out,unsigned size){if(longPath)return size;const char* s="Z:\\FalloutNV.exe";assert(strlen(s)<size);strcpy(out,s);return unsigned(strlen(s));}
int strcat_s(char* out,size_t size,const char* tail){if(strlen(out)+strlen(tail)>=size)return ERANGE;strcat(out,tail);return 0;}
template<size_t N>int strcat_s(char(&out)[N],const char* tail){return strcat_s(out,N,tail);}
template<size_t N>int strcpy_s(char(&out)[N],const char* text){if(strlen(text)>=N)return ERANGE;strcpy(out,text);return 0;}
static std::string Native(const char* path){assert(std::string(path).find("Z:\\")==0);std::string p=root+"/"+std::string(path+3);std::replace(p.begin(),p.end(),'\\','/');return p;}
int fopen_s(FILE** file,const char* path,const char* mode){*file=fopen(Native(path).c_str(),mode);return *file?0:errno;}
#define fscanf_s fscanf
bool MoveFileExA(const char* from,const char* to,unsigned flags){assert(flags==(MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH));return !renameFails&&rename(Native(from).c_str(),Native(to).c_str())==0;}
bool DeleteFileA(const char* path){return remove(Native(path).c_str())==0;}
namespace Drivables {void Log(const char*,...){} }
'''
tests=r'''
using namespace Drivables::HordeRecords;
static std::string File(){return root+"/Data/config/DrivablesHorde.ini";}
static std::string Contents(){std::ifstream file(File());return std::string(std::istreambuf_iterator<char>(file),{});}
static void Reload(){s_board={};s_loaded=false;s_writable=true;}
int main(int argc,char** argv){
 assert(argc==2);root=argv[1];std::filesystem::create_directories(root+"/Data/config");
 assert(Current().runs==0);
 assert(!Record({kMaxKills+1,10,1,Result::Died}));assert(!Record({1,10,1,Result::Survived}));assert(!Record({1,10,1,Result::Unavailable}));assert(!std::filesystem::exists(File()));
 Run runs[]={{12,20000,1,Result::Wrecked},{50,70000,2,Result::Died},{50,300000,7,Result::Survived},{2,1000,1,Result::Retired},{99,100000,3,Result::Wrecked},{1,1000,1,Result::Died},{50,90000,3,Result::Retired}};
 unsigned total=0;for(const auto& run:runs){assert(Record(run));total+=run.kills;}
 assert(Current().runs==7&&Current().wins==1&&Current().totalKills==total&&Current().bestTime==300000&&Current().count==5);
 assert(Current().top[0].kills==99&&Current().top[1].result==Result::Survived&&Current().top[2].milliseconds==90000&&Current().top[3].milliseconds==70000&&Current().top[4].kills==12);
 Reload();assert(Current().runs==7&&Current().count==5&&Current().last.kills==50&&Current().totalKills==total);
 std::string before=Contents();renameFails=true;assert(!Record({200,150000,4,Result::Wrecked}));assert(Contents()==before&&!std::filesystem::exists(File()+".tmp"));
 renameFails=false;Reload();assert(Current().runs==7&&Current().top[0].kills==99);assert(Record({200,150000,4,Result::Wrecked}));Reload();assert(Current().runs==8&&Current().top[0].kills==200);
 for(const std::string& bad:{std::string("[Horde]\nVersion=2\n"),std::string("[Horde]\nVersion=1\nRuns=10\nWins=0\nTotalKills=100\nBestTimeMs=300000\nTopCount=6\nLast=1 10 1 2\n"),std::string("[Horde]\nVersion=1\nRuns=1\nWins=0\nTotalKills=1\nBestTimeMs=10\nTopCount=1\nLast=1 10 1 2\nRun0=1 300001 1 2\n")}){
  {std::ofstream out(File());out<<bad;}Reload();assert(Current().runs==0);assert(!Record({1,10,1,Result::Died}));assert(Contents()==bad);
 }
 remove(File().c_str());Reload();assert(Record({0,0,1,Result::Died}));Reload();assert(Current().runs==1&&Current().count==1&&Current().top[0].kills==0);
 assert(Record({33,42000,1,Result::Abandoned}));Reload();assert(Current().runs==2&&Current().last.result==Result::Abandoned&&Current().top[0].kills==33);assert(!Record({1,10,1,static_cast<Result>(7)}));
 longPath=true;Reload();assert(Current().runs==0&&!Record({1,10,1,Result::Died}));
 puts("horde records: top five, ties, totals, last run, disk reload, atomic-write failure, corrupt/versioned files and zero-score death passed");
}
'''
with TemporaryDirectory(prefix='horde-records-') as tmp:
    path=Path(tmp)/'records.cpp';path.write_text(fixture+source+tests);exe=Path(tmp)/'records'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(root),str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe),str(Path(tmp)/'game')],check=True)
