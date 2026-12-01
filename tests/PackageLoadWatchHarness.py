"""Exercise load diagnostics and malformed-package cleanup contracts in Win32."""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "drivables/PackageLoadWatch.cpp").read_text()
source = source[source.index("namespace Drivables::PackageLoadWatch"):]


def windows(path):
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


stub = r'''
#include "drivables/WatchMemory.h"
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <string>
#include <vector>
#include <new>
using UInt8=uint8_t;using UInt32=uint32_t;using SInt32=int32_t;
#include "nvse/nvse/SafeWrite.h"
#include "internal/class_vtbls.h"
struct TESPackage {
    UInt32 vtable=0;char pad04[8]={};UInt32 refID=0;char pad10[16]={};
    char type=0;char rest[0x7C-0x21]={};LONG refs=0;
    enum {kPackageType_SearchForAttacker=0x1E};
    bool IsCreated() const {return (refID>>24)==0xFF;}
};
struct PackageInfo {
    TESPackage* package=nullptr;void* packageData=nullptr;void* target=nullptr;
    UInt32 index=0;float started=0;UInt32 flags=0;
};
struct BGSLoadFormBuffer {char pad[16]={};UInt32 refID=0;};
static_assert(sizeof(void*)==4&&sizeof(TESPackage)==0x80&&sizeof(PackageInfo)==0x18);
void __fastcall NativeClear(PackageInfo*,void*);
LONG stopCurrentCalls=0,stopInterruptCalls=0;
struct BaseProcess {
    virtual void StopStablePackage(){InterlockedIncrement(&stopCurrentCalls);NativeClear(&currentPackage,nullptr);}
    PackageInfo currentPackage;
};
struct MiddleHighProcess:BaseProcess {
    virtual void StopInterruptPackage(){InterlockedIncrement(&stopInterruptCalls);NativeClear(&interruptPackage,nullptr);}
    char padding[0xE4-sizeof(BaseProcess)];PackageInfo interruptPackage;
};
static_assert(offsetof(BaseProcess,currentPackage)==0x04);
static_assert(offsetof(MiddleHighProcess,interruptPackage)==0xE4);
CRITICAL_SECTION logLock;
std::vector<std::string> lines;
void Log(const char* fmt,...){
    char text[1024];va_list args;va_start(args,fmt);
    _vsnprintf_s(text,sizeof(text),_TRUNCATE,fmt,args);va_end(args);
    EnterCriticalSection(&logLock);lines.emplace_back(text);LeaveCriticalSection(&logLock);
}
bool logged(const char* text){for(auto& s:lines)if(s.find(text)!=std::string::npos)return true;return false;}
void __stdcall WriteRelCall(UInt32 at,UInt32 target){
    *(UInt8*)at=0xE8;*(SInt32*)(at+1)=(SInt32)(target-at-5);
}
'''
tests = r'''
using namespace Drivables::PackageLoadWatch;
LONG currentCalls=0,interruptCalls=0,arrived=0;
unsigned mode=0;
UInt32 resultVtable=kVtbl_TESPackage;
HANDLE gate;
TESPackage* __cdecl NativeFactory(int type){
    thread_local TESPackage packages[8];thread_local unsigned next=0;
    TESPackage* package=&packages[next++%8];
    package->vtable=resultVtable;package->refID=0xFF001F33;package->type=(char)type;
    return package;
}
void __fastcall NativeInterrupt(PackageInfo* info,void*,BGSLoadFormBuffer* buffer){
    InterlockedIncrement(&interruptCalls);
    assert(s_context&&s_context->actorID==buffer->refID);
    info->package=FactoryHook(TESPackage::kPackageType_SearchForAttacker);
}
void __fastcall NativeCurrent(PackageInfo* info,void*,BGSLoadFormBuffer* buffer){
    InterlockedIncrement(&currentCalls);
    assert(s_context&&s_context->actorID==buffer->refID);
    if(mode==3)RaiseException(0xE0420902,0,0,nullptr);
    if(mode==2){
        InterlockedIncrement(&arrived);
        assert(WaitForSingleObject(gate,10000)==WAIT_OBJECT_0);
        assert(s_context&&s_context->actorID==buffer->refID);
    }
    info->package=FactoryHook(TESPackage::kPackageType_SearchForAttacker);
    if(mode==1){
        PackageInfo nested;BGSLoadFormBuffer child;child.refID=0x0B001C70;
        InterruptHook(&nested,nullptr,&child);
        assert(s_context&&s_context->actorID==buffer->refID);
    }
}
bool EngineExceptionEscapes(PackageInfo* info,BGSLoadFormBuffer* buffer){
    __try {CurrentHook(info,nullptr,buffer);}
    __except(GetExceptionCode()==0xE0420902?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){return true;}
    return false;
}
DWORD WINAPI Worker(void* id){
    PackageInfo info;BGSLoadFormBuffer buffer;buffer.refID=(UInt32)id;
    CurrentHook(&info,nullptr,&buffer);assert(!s_context);return 0;
}
LONG finishCurrentCalls=0,finishInterruptCalls=0,clearCalls=0,dataReleases=0;
unsigned finishMode=0;
TESPackage* finalPackage=nullptr;
PackageInfo* nestedInfo=nullptr;
void* revoke=nullptr;size_t revokeBytes=0;
constexpr UInt32 finished=0x80000000;
void __fastcall NativeFinishCurrent(PackageInfo* info,void*,BGSLoadFormBuffer* buffer){
    InterlockedIncrement(&finishCurrentCalls);
    if(finishMode==1)RaiseException(0xE0420903,0,0,nullptr);
    if(!info)return;
    if(finishMode==2)info->package=finalPackage;
    info->flags|=finished;
}
void __fastcall NativeFinishInterrupt(PackageInfo* info,void*,BGSLoadFormBuffer* buffer){
    InterlockedIncrement(&finishInterruptCalls);
    assert(info);info->flags|=finished;
}
void __fastcall NativeClear(PackageInfo* info,void*){
    assert(info&&(info->flags&finished)&&info->package&&info->package->refs>0);
    --info->package->refs;InterlockedIncrement(&clearCalls);
    info->package=nullptr;
    if(info->packageData)InterlockedIncrement(&dataReleases);
    info->packageData=nullptr;info->target=nullptr;info->index=~0u;info->started=-1;info->flags=0;
    if(nestedInfo){
        PackageInfo* child=nestedInfo;nestedInfo=nullptr;
        BGSLoadFormBuffer buffer;buffer.refID=0x0B001C70;
        FinishInterruptHook(child,nullptr,&buffer);
    }
    if(revoke){DWORD old;assert(VirtualProtect(revoke,revokeBytes,PAGE_NOACCESS,&old));}
}
bool FinishExceptionEscapes(PackageInfo* info,BGSLoadFormBuffer* buffer){
    __try {FinishCurrentHook(info,nullptr,buffer);}
    __except(GetExceptionCode()==0xE0420903?EXCEPTION_EXECUTE_HANDLER:EXCEPTION_CONTINUE_SEARCH){return true;}
    return false;
}
void TestRepair(){
    UInt8 sites[2][6];memset(sites,0xCC,sizeof(sites));
    WriteRelCall((UInt32)sites[0],(UInt32)NativeFinishCurrent);
    WriteRelCall((UInt32)sites[1],(UInt32)NativeFinishInterrupt);
    assert(Install(s_finishCurrent,(UInt32)sites[0],(UInt32)FinishCurrentHook,"current","repair"));
    assert(Install(s_finishInterrupt,(UInt32)sites[1],(UInt32)FinishInterruptHook,"interrupt","repair"));
    assert(s_finishCurrent.GetOverwrittenAddr()==(UInt32)NativeFinishCurrent);
    assert(s_finishInterrupt.GetOverwrittenAddr()==(UInt32)NativeFinishInterrupt);
    for(auto& site:sites)assert(site[5]==0xCC);

    TESPackage bad;bad.vtable=kVtbl_TESPackage;bad.refID=0xFF001F33;bad.type=30;bad.refs=2;
    MiddleHighProcess process;
    PackageInfo& current=process.currentPackage;PackageInfo& interrupt=process.interruptPackage;
    current.package=interrupt.package=&bad;
    current.packageData=(void*)1;current.target=(void*)2;current.index=5;
    BGSLoadFormBuffer buffer;buffer.refID=0x0B001C6F;
    lines.clear();FinishCurrentHook(&current,nullptr,&buffer);
    assert(clearCalls==1&&bad.refs==1&&dataReleases==1);
    assert(!current.package&&!current.packageData&&!current.target&&current.index==~0u&&current.started==-1&&!current.flags);
    assert(interrupt.package==&bad&&logged("actor=0B001C6F slot=current package=FF001F33 cleared"));
    FinishInterruptHook(&interrupt,nullptr,&buffer);
    assert(clearCalls==2&&bad.refs==0&&!interrupt.package);
    assert(finishCurrentCalls==1&&finishInterruptCalls==1);
    assert(stopCurrentCalls==1&&stopInterruptCalls==1);

    for(unsigned kind=0;kind<4;kind++){
        TESPackage healthy=bad;healthy.refs=1;
        if(kind==0)healthy.vtable=kVtbl_SearchPackage;
        if(kind==1)healthy.vtable=0x12345678;
        if(kind==2)healthy.type=12;
        if(kind==3)healthy.refID=0x0B001F33;
        TESPackage snapshot=healthy;current.package=&healthy;
        FinishCurrentHook(&current,nullptr,&buffer);
        assert(clearCalls==2&&current.package==&healthy&&!memcmp(&healthy,&snapshot,sizeof(healthy)));
    }
    current.package=nullptr;FinishCurrentHook(&current,nullptr,&buffer);
    FinishCurrentHook(nullptr,nullptr,nullptr);assert(clearCalls==2);
    bad.refs=1;current.package=&bad;finishMode=1;
    assert(FinishExceptionEscapes(&current,&buffer)&&clearCalls==2&&bad.refs==1);
    finishMode=2;TESPackage replaced=bad;replaced.vtable=kVtbl_SearchPackage;
    finalPackage=&replaced;FinishCurrentHook(&current,nullptr,&buffer);
    assert(clearCalls==2&&current.package==&replaced&&bad.refs==1);
    finishMode=0;

    TESPackage child=bad;child.refs=1;interrupt.package=&child;current.package=&bad;
    nestedInfo=&interrupt;lines.clear();FinishCurrentHook(&current,nullptr,&buffer);
    assert(clearCalls==4&&!current.package&&!interrupt.package&&bad.refs==0&&child.refs==0);
    assert(logged("actor=0B001C70 slot=interrupt")&&logged("actor=0B001C6F slot=current"));

    SYSTEM_INFO system;GetSystemInfo(&system);unsigned page=system.dwPageSize;
    auto* memory=(UInt8*)VirtualAlloc(nullptr,page*2,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(memory);DWORD old;assert(VirtualProtect(memory+page,page,PAGE_NOACCESS,&old));
    auto* edge=(TESPackage*)(memory+page-sizeof(TESPackage));*edge=bad;edge->refs=1;
    auto* owner=new(memory)MiddleHighProcess();auto* owned=&owner->interruptPackage;owned->package=edge;
    revoke=memory;revokeBytes=page;FinishInterruptHook(owned,nullptr,&buffer);
    revoke=nullptr;assert(clearCalls==5);
    assert(VirtualProtect(memory,page,PAGE_READWRITE,&old));
    assert(!owned->package&&edge->refs==0);
    assert(stopCurrentCalls==2&&stopInterruptCalls==3);
    VirtualFree(memory,0,MEM_RELEASE);
}
int main(){
    SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
    InitializeCriticalSection(&logLock);
    UInt8 sites[3][6];memset(sites,0xCC,sizeof(sites));
    WriteRelCall((UInt32)sites[0],(UInt32)NativeFactory);
    WriteRelCall((UInt32)sites[1],(UInt32)NativeCurrent);
    WriteRelCall((UInt32)sites[2],(UInt32)NativeInterrupt);
    assert(Install(s_factory,(UInt32)sites[0],(UInt32)FactoryHook,"factory")==1);
    assert(Install(s_current,(UInt32)sites[1],(UInt32)CurrentHook,"current")==1);
    assert(Install(s_interrupt,(UInt32)sites[2],(UInt32)InterruptHook,"interrupt")==1);
    assert(s_factory.GetOverwrittenAddr()==(UInt32)NativeFactory);
    assert(s_current.GetOverwrittenAddr()==(UInt32)NativeCurrent);
    assert(s_interrupt.GetOverwrittenAddr()==(UInt32)NativeInterrupt);
    for(auto& site:sites)assert(site[5]==0xCC);
    UInt8 nonCall[5]={0xE9,0,0,0,0};CallDetour skipped;
    assert(!Install(skipped,(UInt32)nonCall,(UInt32)FactoryHook,"changed site"));
    assert(nonCall[0]==0xE9&&!skipped.GetOverwrittenAddr());

    PackageInfo info;BGSLoadFormBuffer buffer;buffer.refID=0x0B001C6F;
    mode=1;lines.clear();CurrentHook(&info,nullptr,&buffer);
    assert(currentCalls==1&&interruptCalls==1&&!s_context);
    assert(lines.size()==4&&logged("BASE_FOR_SEARCH"));
    assert(lines.front().find("factory actor=0B001C6F slot=current")!=std::string::npos);
    assert(lines[1].find("factory actor=0B001C70 slot=interrupt")!=std::string::npos);
    assert(lines.back().find("loaded actor=0B001C6F slot=current")!=std::string::npos);
    TESPackage snapshot=*info.package;
    LoadContext context{buffer.refID,"current",1,30};
    Note("probe",info.package,context);
    assert(!memcmp(&snapshot,info.package,sizeof(snapshot)));
    mode=0;resultVtable=kVtbl_SearchPackage;lines.clear();CurrentHook(&info,nullptr,&buffer);
    assert(logged("native-search")&&!logged("BASE_FOR_SEARCH"));
    resultVtable=0x12345678;lines.clear();CurrentHook(&info,nullptr,&buffer);
    assert(logged("unclassified")&&!logged("BASE_FOR_SEARCH"));
    resultVtable=kVtbl_TESPackage;lines.clear();FactoryHook(12);assert(lines.empty());

    SYSTEM_INFO system;GetSystemInfo(&system);unsigned page=system.dwPageSize;
    auto* memory=(UInt8*)VirtualAlloc(nullptr,page*2,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE);
    assert(memory);DWORD oldProtect;assert(VirtualProtect(memory+page,page,PAGE_NOACCESS,&oldProtect));
    auto* baseOnly=(TESPackage*)(memory+page-sizeof(TESPackage));
    *baseOnly=snapshot;lines.clear();Note("probe",baseOnly,context);
    assert(logged("BASE_FOR_SEARCH"));
    Note("probe",(TESPackage*)(memory+page),context);assert(logged("unreadable"));
    VirtualFree(memory,0,MEM_RELEASE);

    mode=3;assert(EngineExceptionEscapes(&info,&buffer));assert(!s_context);
    mode=2;gate=CreateEventA(nullptr,TRUE,FALSE,nullptr);assert(gate);
    HANDLE threads[2]={CreateThread(nullptr,0,Worker,(void*)0x0B001C6F,0,nullptr),
                      CreateThread(nullptr,0,Worker,(void*)0x0B001C70,0,nullptr)};
    assert(threads[0]&&threads[1]);
    for(unsigned n=0;n<10000&&InterlockedCompareExchange(&arrived,0,0)<2;n++)Sleep(1);
    assert(arrived==2);SetEvent(gate);
    assert(WaitForMultipleObjects(2,threads,TRUE,10000)==WAIT_OBJECT_0);
    for(HANDLE thread:threads)CloseHandle(thread);
    CloseHandle(gate);TestRepair();DeleteCriticalSection(&logLock);
    puts("package load: diagnostic chaining/TLS and repair ordering, ABI, ownership, scope, reentry and protected-memory tests passed");
}
'''
with tempfile.TemporaryDirectory(prefix=".package-watch-", dir=ROOT / "tests") as directory:
    work = Path(directory)
    cpp, binary, obj = work / "test.cpp", work / "test.exe", work / "test.obj"
    cpp.write_text(stub + source + tests)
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
