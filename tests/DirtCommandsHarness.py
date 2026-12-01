"""Exercise the real console handler's argument, selection and configuration gates."""

from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT/'commands/DirtCommands.cpp').read_text()
body = source[source.index('namespace Drivables'):]
fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
using UInt32=std::uint32_t;
struct TESObjectREFR {
 UInt32 refID=42;bool reference=true,deleted=false;
 bool GetIsReference(){return reference;}bool IsDeleted(){return deleted;}
};
struct ParamInfo {const char* name;unsigned type,optional;};
constexpr unsigned kParamType_Float=2,kInterface_Script=1;
#define COMMAND_ARGS TESObjectREFR* thisObj,double* result
#define EXTRACT_ARGS_EX 0
struct CommandInfo {unsigned needsRef;const ParamInfo* params;bool (*execute)(COMMAND_ARGS);};
#define DEFINE_COMMAND_PLUGIN(name,ref,params) bool Cmd_##name##_Execute(COMMAND_ARGS); CommandInfo kCommandInfo_##name={ref,params,Cmd_##name##_Execute}
float input=100;bool parsed=true,visible=true,configReady=true,dustEnabled=true,accepted=true;
unsigned sets=0;UInt32 target=0;float amount=0;std::string printed;
std::function<void()> onExtract;
struct NVSEScriptInterface {bool ExtractArgsEx(int,float* out){*out=input;if(onExtract)onExtract();return parsed;}} script;
unsigned opcode=0;CommandInfo* registered=nullptr;
struct NVSEInterface {
 void* QueryInterface(unsigned) const {return &script;}
 void SetOpcodeBase(unsigned value) const {opcode=value;}
 bool RegisterCommand(CommandInfo* info) const {registered=info;return true;}
};
struct ConsoleManager{} console;
template<class T>T CdeclCall(UInt32 address,bool create){assert(address==0x71B160&&!create);return &console;}
void ThisCall(UInt32 address,ConsoleManager* c,const char* fmt,va_list args){
 assert(address==0x71D0A0&&c==&console);char text[512];vsnprintf(text,sizeof(text),fmt,args);printed=text;
}
namespace Drivables {
 struct Config {unsigned vehicleDust=1;};
 namespace ConfigMenu {bool GetGlobalConfig(Config& c){c.vehicleDust=dustEnabled;return configReady;}}
 bool ConsoleVisible(){return visible;}
 void Log(const char*,...){}
 namespace VehicleDirt {bool SetForDebug(UInt32 id,float percent){++sets;target=id;amount=percent;return accepted&&id;}}
}
'''
tests = r'''
using namespace Drivables;
int main(){
 NVSEInterface nvse;assert(RegisterDirtCommands(&nvse));
 assert(opcode==0x40E4&&registered->needsRef==1&&registered->params[0].type==kParamType_Float&&!registered->params[0].optional);
 TESObjectREFR ref;double result=7;
 for(float value:{0.f,50.f,100.f}){
  input=value;assert(registered->execute(&ref,&result)&&result==1&&target==42&&amount==value);
 }
 unsigned before=sets;visible=false;registered->execute(&ref,&result);assert(!result&&sets==before);visible=true;
 for(float value:{-1.f,101.f,NAN,INFINITY}){
  input=value;registered->execute(&ref,&result);assert(!result&&sets==before);
 }
 input=100;parsed=false;registered->execute(&ref,&result);assert(!result&&sets==before);parsed=true;
 dustEnabled=false;registered->execute(&ref,&result);assert(!result&&sets==before&&printed.find("enable Dust")!=std::string::npos);dustEnabled=true;
 configReady=false;registered->execute(&ref,&result);assert(!result&&sets==before);configReady=true;
 registered->execute(nullptr,&result);assert(!result&&target==0);
 ref.deleted=true;registered->execute(&ref,&result);assert(!result&&target==0);ref.deleted=false;
 ref.reference=false;registered->execute(&ref,&result);assert(!result&&target==0);ref.reference=true;
 accepted=false;registered->execute(&ref,&result);assert(!result&&printed.find("dirt overlays")!=std::string::npos);accepted=true;
 //argument evaluation may invalidate the original pointer; only its captured id may survive
 auto* transient=new TESObjectREFR;transient->refID=99;
 onExtract=[&](){delete transient;transient=nullptr;accepted=false;};
 registered->execute(transient,&result);assert(!result&&target==99);onExtract={};
 puts("PASS dirt command: metadata, 0/50/100, finite/range/parse checks, console/config gates, invalid selection, unavailable target and argument callback lifetime");
}
'''
with TemporaryDirectory(prefix='dirt-command-') as temp:
    cpp, exe = Path(temp)/'test.cpp', Path(temp)/'test'
    cpp.write_text(fixture+body+tests)
    subprocess.run(['g++', '-std=c++17', '-O1', '-g', '-fsanitize=address,undefined',
                    str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
