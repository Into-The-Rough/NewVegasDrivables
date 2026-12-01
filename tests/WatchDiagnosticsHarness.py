"""Run production watch helpers against real Win32 memory faults, without the game."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
heap = (ROOT / "drivables/HeapWatch.cpp").read_text()
refs = (ROOT / "drivables/RefDeleteWatch.cpp").read_text()


def function(source, name):
    start = source.rfind("\n", 0, source.index(name)) + 1
    brace = source.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def windows(path):
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


stub = r'''
#include "drivables/WatchMemory.h"
#include "drivables/RetiredReferences.h"
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <string>
#include <vector>
#include <mutex>
#include <unordered_map>
#include <intrin.h>
using UInt8=uint8_t;using UInt32=uint32_t;
using namespace Drivables;
namespace Drivables::HeapWatch{unsigned destroyed=0;void Destroyed(unsigned id){destroyed=id;}}
namespace Drivables::HeapAllocationHistory {
unsigned capturedPredecessor=0;
void Capture(unsigned,unsigned,unsigned previous,unsigned,unsigned,const char*){capturedPredecessor=previous;}
}
template<class R, class... Args> R ThisCall(UInt32 address,void* object,Args... args){
    return ((R(__thiscall*)(void*,Args...))address)(object,args...);
}
std::vector<std::string> lines;
void Log(const char* fmt,...){
    char text[1024];va_list args;va_start(args,fmt);
    _vsnprintf_s(text,sizeof(text),_TRUNCATE,fmt,args);va_end(args);lines.emplace_back(text);
}
bool logged(const char* text){for(auto& s:lines)if(s.find(text)!=std::string::npos)return true;return false;}
unsigned invalidParameters=0;
void InvalidParameter(const wchar_t*,const wchar_t*,const wchar_t*,unsigned,uintptr_t){++invalidParameters;}
BOOL FakeGetModuleHandleExA(DWORD,LPCSTR,HMODULE* module){*module=(HMODULE)0x400000;return TRUE;}
DWORD FakeGetModuleFileNameA(HMODULE,char* out,DWORD size){memset(out,'x',size);return size;}
#define GetModuleHandleExA FakeGetModuleHandleExA
#define GetModuleFileNameA FakeGetModuleFileNameA
struct TESForm { char pad[12];UInt32 refID=0; };
struct TESObjectCELL:TESForm {};
struct TESObjectREFR;
struct ExtraLinkedRef { TESObjectREFR* linkedRef=nullptr; };
constexpr UInt8 kXData_ExtraLinkedRef=0x51;
struct ExtraDataList {
    char storage[32];
    ExtraLinkedRef* GetByType(UInt32);
    void RemoveByType(UInt8);
};
std::unordered_map<ExtraDataList*,ExtraLinkedRef> links;
unsigned linkRemovals=0;
ExtraLinkedRef* ExtraDataList::GetByType(UInt32 type){
    assert(type==kXData_ExtraLinkedRef);auto it=links.find(this);
    return it==links.end()?nullptr:&it->second;
}
void ExtraDataList::RemoveByType(UInt8 type){assert(type==kXData_ExtraLinkedRef);links.erase(this);++linkRemovals;}
#define GetExtraType(list,Type) ((list)->GetByType(kXData_ ## Type))
struct TESObjectREFR:TESForm {
    TESForm* baseForm=nullptr;TESObjectCELL* parentCell=nullptr;ExtraDataList extraDataList;char rest[0x68-56];
};
struct TESActorBase:TESForm {
    struct {TESForm* templateActor=nullptr;} baseData;char rest[0x10C-20];
};
static_assert(sizeof(TESObjectREFR)==0x68&&sizeof(TESActorBase)==0x10C);
namespace RefTest {
struct Target { const char* name; bool reference; };
constexpr Target kTargets[]={{"Character",true},{"Creature",true},{"TESNPC",false},{"TESCreature",false},{"TESObjectREFR",true}};
using Dtor=void* (__thiscall*)(void*,UInt32);
Dtor s_original[5];
unsigned installCalls=0,failInstall=4,restores=0;
struct CallDetour {
    UInt32 address=0;
    UInt32 GetOverwrittenAddr(){return address;}
    bool ReplaceCall(UInt32,UInt32){address=0x1000+installCalls;return installCalls++!=failInstall;}
};
CallDetour s_obstacleHooks[4];
void WriteRelCall(UInt32,UInt32 original){assert(original==0x1000+restores);++restores;}
void* expectedList=nullptr;
TESObjectREFR** expectedEntry=nullptr;
unsigned listCalls[4]={};
void* entryPage=nullptr;
unsigned entryPageBytes=0;
template<unsigned N> UInt32 __fastcall ListOriginal(void* list,void*,TESObjectREFR** entry){
    assert(list==expectedList&&entry==expectedEntry);++listCalls[N];
    if(entryPage){DWORD old;assert(VirtualProtect(entryPage,entryPageBytes,PAGE_NOACCESS,&old));}
    return 0xABCDEF80+N;
}
constexpr UInt8 kPoison=0xDD;
constexpr UInt32 kDeleteFlag=1;
bool s_quarantine=true;
volatile LONG s_quarantined=0,s_poisonedBytes=0;
std::mutex s_retiredMutex;
RetiredReferences s_retiredRefs;
unsigned calls=0,lastFlags=0;
void (*duringDestroy)(void*)=nullptr;
void* __fastcall Original(void* object,void*,UInt32 flags){
    ++calls;lastFlags=flags;if(duringDestroy)duringDestroy(object);return object;
}
'''
code = stub + "\n".join(function(refs, name) for name in
    ("void Caller(", "void CallerChain(", "UInt32 FormID(", "void Note(", "void RepairRetiredLink(", "void* Destroy(",
     "void* __fastcall Hook4(", "UInt32 __fastcall QueueObstacleHook(", "UInt32 __fastcall RemoveObstacleHook(",
     "void InstallObstacleWatch("))
code += "\n}\nnamespace HeapTest {\n"
code += heap[heap.index("\tconstexpr UInt32 kMemoryManager"):heap.index("\n\tstatic void Load()")]
code += "\n".join(function(heap, name) for name in
    ("bool InExe(", "void ClassName(", "void Dump(", "void Report(", "bool CursorValid(", "UInt32* Resync(", "void Walk(", "void WalkBins("))
code += r'''
}
int main(){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    _set_invalid_parameter_handler(InvalidParameter);
    char caller[96];RefTest::Caller((void*)0x401234,caller,sizeof(caller));
    assert(strlen(caller)==sizeof(caller)-1);
    struct {char chain[200];char guard[8];} output;
    memset(&output,'!',sizeof(output));
    void* frames[6]={(void*)1,(void*)2,(void*)3,(void*)4,(void*)5,(void*)6};
    RefTest::CallerChain(frames,6,output.chain,sizeof(output.chain));
    assert(strlen(output.chain)==sizeof(output.chain)-1);
    for(char c:output.guard)assert(c=='!');
    assert(invalidParameters==0);

    SYSTEM_INFO info;GetSystemInfo(&info);unsigned page=info.dwPageSize;
    auto* memory=(UInt8*)VirtualAlloc(nullptr,page*2,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(memory);DWORD oldProtect;
    assert(VirtualProtect(memory+page,page,PAGE_NOACCESS,&oldProtect));
    UInt32 value=0x12345678;
    assert(!WatchMemory::Read((UInt32*)(memory+page-2),value));
    assert(value==0x12345678);
    assert(!WatchMemory::Contains(0xFFFFFFF0,64,0xFFFFFFF4,8));
    assert(!WatchMemory::Contains(0x1000,32,0xFFFFFFFC,8));
    assert(WatchMemory::Contains(0x1000,32,0x1018,8));

    UInt32 heap[2200]={};
    using namespace HeapTest;
    heap[kBase]=(UInt32)memory;heap[kTop]=page*2;
    Watch watch{heap,nullptr,0,false,false,0};
    lines.clear();Report(watch,(UInt32*)0xDDDDDDDD,"outside probe");
    assert(watch.knownCount==1&&!watch.reported&&lines.front().find("outside probe")!=std::string::npos);
    assert(logged("header unavailable"));
    lines.clear();Report(watch,(UInt32*)0xDDDDDDDD,"outside probe");assert(lines.empty()&&watch.knownCount==1);
    lines.clear();Report(watch,(UInt32*)(memory+page),"unreadable probe");
    assert(logged("header unavailable"));
    lines.clear();Report(watch,(UInt32*)memory,"arena boundary probe");
    assert(logged("arena boundary probe")&&!logged("unreadable"));
    auto* nearEnd=(UInt32*)(memory+page-16);nearEnd[0]=0;nearEnd[1]=8;
    lines.clear();Report(watch,nearEnd,"dump crosses inaccessible page");
    assert(logged("unreadable"));
    s_exeLow=(UInt32)memory;s_exeHigh=(UInt32)memory+page*2;
    char name[128];ClassName((UInt32)memory+page+4,name,sizeof(name));assert(!name[0]);
    watch.cursor=(UInt32*)(memory+page);assert(!CursorValid(watch));
    heap[kBinFirst]=(UInt32)memory+page;heap[kFreeCount]=1;
    watch.knownCount=0;lines.clear();WalkBins(watch);
    assert(watch.knownCount==1&&logged("unreadable node"));
    //a damaged header is reported once and walked past, damage beyond it is still found
    {UInt32 arena[2200]={};InitializeCriticalSection((CRITICAL_SECTION*)((UInt8*)arena+kLockOffset));
     auto* b=(UInt32*)memory;
     for(unsigned i=0;i<4;i++){b[i*6]=i?(UInt32)(b+(i-1)*6):0;b[i*6+1]=16;}
     arena[kGranularity]=8;arena[kBase]=(UInt32)memory;arena[kTop]=96;arena[kFirst]=(UInt32)b;arena[kLast]=(UInt32)(b+18);arena[kCount]=4;
     Watch walked{arena};
     lines.clear();Walk(walked,100);assert(lines.size()==1&&logged("first pass complete")&&!walked.knownCount);
     b[6]=0x29EC000E;b[7]=0x491A3000;
     lines.clear();walked.announced=false;Walk(walked,100);
     assert(walked.knownCount==1&&walked.known[0]==(UInt32)(b+6)&&logged("prev link does not point back")&&logged("first pass complete")&&!walked.reported);
     assert(HeapAllocationHistory::capturedPredecessor==(UInt32)b&&logged("preceding block"));
     b[18]=0xDEAD0000;
     lines.clear();Walk(walked,100);assert(walked.knownCount==2&&walked.known[1]==(UInt32)(b+18)&&logged("prev link does not point back"));
     lines.clear();Walk(walked,100);assert(lines.empty()&&walked.knownCount==2);}

    TESObjectREFR ref;ref.refID=0xFF001F32;
    ref.baseForm=(TESForm*)(memory+page);ref.parentCell=(TESObjectCELL*)0x3A;
    lines.clear();RefTest::Note(0,&ref,(void*)0x401234);
    assert(logged("FF001F32")&&logged("base 00000000")&&Drivables::HeapWatch::destroyed==0xFF001F32);
    TESActorBase base;base.baseData.templateActor=(TESForm*)0xDDDDDDDD;
    RefTest::Note(2,&base,(void*)0x401234);
    assert(logged("template 00000000"));
    UInt8 storage[sizeof(TESActorBase)+64];
    for(unsigned i=0;i<4;i++){
        RefTest::s_original[i]=(RefTest::Dtor)RefTest::Original;
        memset(storage,0x5A,sizeof(storage));
        //a corrupt allocation header cannot influence how much gets poisoned
        memset(storage,0xFF,8);
        assert(RefTest::Destroy(i,storage+8,3)==storage+8);
        assert(RefTest::lastFlags==2);
        //a retained leveled base stays readable for the load teardown's later leveled extra reads
        unsigned extent=i<2?sizeof(TESObjectREFR):0;
        for(unsigned j=0;j<8;j++)assert(storage[j]==0xFF);
        for(unsigned j=8;j<8+extent;j++)assert(storage[j]==0xDD);
        for(unsigned j=8+extent;j<sizeof(storage);j++)assert(storage[j]==0x5A);
    }
    memset(storage,0x5A,sizeof(storage));
    RefTest::Destroy(0,storage,0);assert(RefTest::lastFlags==0&&storage[0]==0x5A);
    RefTest::s_quarantine=false;
    RefTest::Destroy(0,storage,1);assert(RefTest::lastFlags==1&&storage[0]==0x5A);
    assert(RefTest::calls==6&&RefTest::s_quarantined==4&&invalidParameters==0);

    using namespace RefTest;
    s_retiredRefs=RetiredReferences{};s_quarantine=true;
    TESObjectREFR target,child,live,reusedID;
    target.refID=0xFF002356;child.refID=0xFF002854;live.refID=7;reusedID.refID=target.refID;
    Destroy(0,&target,1);
    UInt32 retiredID=0;assert(s_retiredRefs.Find(&target,retiredID)&&retiredID==0xFF002356);
    links[&child.extraDataList]={&target};
    duringDestroy=[](void* object){
        assert(!((TESObjectREFR*)object)->extraDataList.GetByType(kXData_ExtraLinkedRef));
        std::lock_guard<std::mutex> lock(s_retiredMutex);
        UInt32 ignored;assert(!s_retiredRefs.Find(object,ignored));
    };
    lines.clear();Destroy(1,&child,1);duringDestroy=nullptr;
    assert(linkRemovals==1&&logged("cleared retired link FF002854 -> FF002356"));
    TESObjectREFR another;
    for(auto* valid:{&live,&reusedID}){
        links[&another.extraDataList]={valid};RepairRetiredLink(&another);
        assert(links.at(&another.extraDataList).linkedRef==valid&&linkRemovals==1);
    }
    //unreadable unknown targets must never be inspected or treated as proven retired
    links[&another.extraDataList]={(TESObjectREFR*)(memory+page)};
    RepairRetiredLink(&another);assert(linkRemovals==1);
    //retirement identity suffices even if the retained target is inaccessible
    assert(s_retiredRefs.Add((void*)(memory+page),0xFF000123));
    RepairRetiredLink(&another);assert(linkRemovals==2);
    //the non-deleting destructor still needs cleanup, but must not publish retirement
    links[&another.extraDataList]={&target};Destroy(0,&another,0);
    assert(linkRemovals==3&&!s_retiredRefs.Find(&another,retiredID));
    //no quarantine means no claim that target storage has been retained
    s_quarantine=false;links[&another.extraDataList]={&target};Destroy(0,&another,1);
    assert(linkRemovals==3);s_quarantine=true;
    //a nested destructor must not deadlock or publish the outer object early
    TESObjectREFR outer,nested;
    outer.refID=19;nested.refID=20;
    links[&nested.extraDataList]={&outer};
    duringDestroy=[](void* object){
        duringDestroy=nullptr;
        TESObjectREFR temp;temp.refID=21;
        links[&temp.extraDataList]={(TESObjectREFR*)object};
        Destroy(1,&temp,0);
        assert(links.at(&temp.extraDataList).linkedRef==object);
        links.erase(&temp.extraDataList);
    };
    Destroy(0,&outer,1);
    RepairRetiredLink(&nested);assert(linkRemovals==4);
    static RetiredReferences bounded;
    for(unsigned i=1;i<=32768;++i)assert(bounded.Add((void*)(i*4),i));
    assert(bounded.Full()&&!bounded.Add((void*)(32769*4),32769));
    for(unsigned i=1;i<=32768;++i){unsigned id=0;assert(bounded.Find((void*)(i*4),id)&&id==i);}
    assert(!bounded.Find((void*)(32769*4),retiredID));
    assert(!bounded.Add(nullptr,1)&&!bounded.Find(nullptr,retiredID));

    TESObjectREFR ordinary;ordinary.refID=0x1234;
    s_original[4]=(Dtor)Original;
    auto retainedBefore=s_quarantined;
    auto callsBefore=calls;
    Dtor ordinaryHook=(Dtor)Hook4;
    assert(ordinaryHook(&ordinary,3)==&ordinary);
    assert(calls==callsBefore+1&&lastFlags==3&&ordinary.refID==0x1234);
    assert(s_quarantined==retainedBefore&&!s_retiredRefs.Find(&ordinary,retiredID));

    for(unsigned failure=0;failure<=4;++failure){
        installCalls=restores=0;failInstall=failure;
        InstallObstacleWatch();
        assert(installCalls==(failure<4?failure+1:4));
        assert(restores==(failure<4?failure:0));
    }
    s_obstacleHooks[0].address=(UInt32)ListOriginal<0>;
    s_obstacleHooks[1].address=(UInt32)ListOriginal<1>;
    s_obstacleHooks[2].address=(UInt32)ListOriginal<2>;
    s_obstacleHooks[3].address=(UInt32)ListOriginal<3>;
    using ListCall=UInt32(__thiscall*)(void*,TESObjectREFR**);
    ListCall bridges[]={(ListCall)QueueObstacleHook,(ListCall)RemoveObstacleHook<1>,
        (ListCall)RemoveObstacleHook<2>,(ListCall)RemoveObstacleHook<3>};
    TESForm door;door.refID=0x5678;ordinary.baseForm=&door;
    expectedList=&ordinary;
    expectedEntry=(TESObjectREFR**)memory;
    for(unsigned bridge=0;bridge<4;++bridge){
        *expectedEntry=&ordinary;
        entryPage=memory;entryPageBytes=page;
        assert(bridges[bridge](expectedList,expectedEntry)==0xABCDEF80+bridge);
        assert(VirtualProtect(memory,page,PAGE_READWRITE,&oldProtect));
        entryPage=nullptr;
        assert(listCalls[bridge]==1);
    }
    for(unsigned repeat=0;repeat<1000;++repeat){
        for(unsigned bridge=0;bridge<4;++bridge)
            assert(bridges[bridge](expectedList,expectedEntry)==0xABCDEF80+bridge);
    }
    VirtualFree(memory,0,MEM_RELEASE);
    puts("watch diagnostics: memory faults, lifetime, x86 hook arguments, return values, chaining and rollback passed");
}
'''

with tempfile.TemporaryDirectory(prefix=".watch-diagnostics-", dir=ROOT / "tests") as directory:
    work = Path(directory)
    cpp, binary, obj = work / "test.cpp", work / "test.exe", work / "test.obj"
    cpp.write_text(code)
    batch = work / "build.cmd"
    vcvars = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat"
    for flags in ("/O2", "/Od /RTC1"):
        batch.write_text(
            f'@echo off\ncall "{vcvars}" >nul\n'
            f'cl /nologo /std:c++17 /EHsc {flags} /I "{windows(ROOT)}" '
            f'"{windows(cpp)}" /Fe"{windows(binary)}" /Fo"{windows(obj)}"\n'
            'if errorlevel 1 exit /b %errorlevel%\n'
            f'"{windows(binary)}"\n', newline="\r\n")
        subprocess.run(["/mnt/c/Windows/System32/cmd.exe", "/d", "/c", windows(batch)],
                       cwd=work, check=True)
