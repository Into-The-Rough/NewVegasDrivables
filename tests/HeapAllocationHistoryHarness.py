"""Exercise production allocator bridges and capture in a standalone Win32 process."""

from pathlib import Path
import importlib.util
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("heap_report", ROOT / "tools/analyze_heap_history.py")
reporter = importlib.util.module_from_spec(spec)
spec.loader.exec_module(reporter)


def windows(path):
    return subprocess.check_output(["wslpath", "-w", str(path)], text=True).strip()


source = (ROOT / "src/HeapAllocationHistory.cpp").read_text()
source = source.replace("(void**)0x10A2904", "&allocateSlot")
source = source.replace("(void**)0x10A2908", "&freeSlot")
code = r'''
#include <windows.h>
#include <cassert>
#include <cstdio>
#include <cstdarg>
#include <thread>
#include <vector>
void* allocateSlot=nullptr;
void* freeSlot=nullptr;
void Log(const char* format,...){va_list args;va_start(args,format);vprintf(format,args);puts("");va_end(args);}
'''
code += source
code += r'''
using namespace Drivables::HeapAllocationHistory;
static unsigned char storage[128];
static unsigned allocated=0,freed=0;
static void* expectedHeap=(void*)0x12345678;
void* __fastcall OriginalAllocate(void* heap,void*,unsigned size,unsigned alignment){
    assert(heap==expectedHeap&&size==32&&alignment==16);++allocated;return storage;
}
void __fastcall OriginalFree(void* heap,void*,void* address,unsigned alignment){
    assert(heap==expectedHeap&&address==storage&&alignment==64);++freed;
    //a chained target can re-enter after the recorder has released its lock
    if(freed==1) ((Allocate)AllocateHook)(heap,32,16);
}
int main(int argc,char** argv){
    assert(argc==2);
    Records<1,4> records={};Event event={};event.stack[0]=0x12345678;
    records.Record(1,0,16,false,event);assert(!records.sequence);
    records.Record(1,100,16,false,event);
    records.Record(1,100,0,true,event);
    records.Record(1,100,32,false,event);
    auto* record=records.Find(1,100);
    assert(record&&record->size==32&&record->state==1&&record->allocated.sequence==3&&record->freed.sequence==2);
    records.Record(2,100,8,false,event);assert(records.Find(2,100)&&records.Find(1,100));
    records.Record(1,200,0,true,event);assert(records.unknownFrees==1);
    records.Record(1,200,0,true,event);assert(records.repeatedFrees==1);
    records.Record(1,300,8,false,event);records.Record(1,400,8,false,event);
    assert(records.evictions==1&&!records.liveEvictions&&!records.Find(1,200));
    records.Record(1,500,8,false,event);assert(records.liveEvictions==1);
    for(unsigned i=0;i<4;++i)assert(records.recent[i].event.sequence>records.sequence-4);
    records.sequence=0xFFFFFFFFULL;records.Record(1,600,8,false,event);
    assert(records.Find(1,600)->allocated.sequence==0x100000000ULL);

    allocateSlot=(void*)OriginalAllocate;freeSlot=(void*)OriginalFree;
    Init(argv[1]);
#if DRIVABLES_BUILD_MODE != 0
    assert(!s_history&&allocateSlot==(void*)OriginalAllocate&&freeSlot==(void*)OriginalFree);
    puts("non-developer mode: no history allocation or hooks");return 0;
#endif
    assert(s_history&&s_allocInstalled&&s_freeInstalled);
    Allocate alloc=(Allocate)allocateSlot;Free release=(Free)freeSlot;
    assert(alloc(expectedHeap,32,16)==storage);
    release(expectedHeap,storage,64);
    assert(allocated==2&&freed==1);
    record=s_history->Find((unsigned)expectedHeap,(unsigned)storage);
    assert(record&&record->allocated.sequence==3&&record->freed.sequence==2&&record->allocated.stack[0]);
    unsigned stackFrames=0;for(auto address:record->allocated.stack)if(address)++stackFrames;
    printf("retained allocation stack: %u of %u frames\n",stackFrames,kStackDepth);
    assert(stackFrames>1);
    s_recording=true;Note(expectedHeap,storage,8,false,nullptr);s_recording=false;
    assert(s_skipped==1&&s_history->sequence==3);
    std::vector<std::thread> workers;
    for(unsigned thread=0;thread<4;++thread)workers.emplace_back([thread]{
        for(unsigned i=0;i<2000;++i){
            auto* pointer=(void*)(0x100000+thread*0x100000+i*32);
            Note(expectedHeap,pointer,24,false,(void*)0x401234);
            Note(expectedHeap,pointer,0,true,(void*)0x405678);
        }
    });
    for(auto& worker:workers)worker.join();
    assert(s_history->sequence==16003);
    LARGE_INTEGER frequency,began,ended;
    QueryPerformanceFrequency(&frequency);QueryPerformanceCounter(&began);
    for(unsigned i=0;i<10000;++i){alloc(expectedHeap,32,16);release(expectedHeap,storage,64);}
    QueryPerformanceCounter(&ended);
    printf("standalone recorder cost: %.3f us per alloc/free pair (mock allocator, not gameplay)\n",
        (ended.QuadPart-began.QuadPart)*1000000.0/frequency.QuadPart/10000);
    auto* arena=(unsigned char*)VirtualAlloc(nullptr,8192,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);assert(arena);
    memset(arena,0x5A,8192);DWORD previous;
    assert(VirtualProtect(arena+4096,4096,PAGE_NOACCESS,&previous));
    Note(expectedHeap,arena+8,3000,false,(void*)0x401111);
    Capture((unsigned)expectedHeap,(unsigned)arena+3008,(unsigned)arena,(unsigned)arena,8192,"test damage");
    assert(s_frozen&&s_pending==1&&s_snapshot.preceding==(unsigned)arena);
    assert(s_snapshot.windows[0].readable[0]);
    assert(!s_snapshot.windows[0].readable[63]);
    auto frozenSequence=s_history->sequence;
    Note(expectedHeap,storage,32,false,(void*)0x400000);
    Capture(0,0,0,0,0,"must not replace");
    assert(s_history->sequence==frozenSequence&&strcmp(s_snapshot.reason,"test damage")==0);
    Flush();assert(s_pending==2);Flush();
    assert(VirtualProtect(arena+4096,4096,previous,&previous));
    VirtualFree(arena,0,MEM_RELEASE);
    puts("history: reuse, bounded retention, unknown origins, x86 ABI, reentry, concurrency, inaccessible memory and freeze passed");
}
'''

with tempfile.TemporaryDirectory(prefix=".heap-history-", dir=ROOT / "tests") as directory:
    work = Path(directory)
    cpp, binary, obj = work / "test.cpp", work / "test.exe", work / "test.obj"
    cpp.write_text(code)
    batch = work / "build.cmd"
    vcvars = r"C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars32.bat"
    for mode, flags in ((0, "/O2"), (0, "/Od /RTC1"), (1, "/O2"), (2, "/O2")):
        target = work / f"capture-{mode}-{flags[1:3]}"
        target.mkdir(exist_ok=True)
        batch.write_text(
            f'@echo off\ncall "{vcvars}" >nul\n'
            f'cl /nologo /std:c++17 /EHsc {flags} /DDRIVABLES_BUILD_MODE={mode} '
            f'/I "{windows(ROOT)}" /I "{windows(ROOT / "src")}" '
            f'"{windows(cpp)}" /Fe"{windows(binary)}" /Fo"{windows(obj)}"\n'
            'if errorlevel 1 exit /b %errorlevel%\n'
            f'"{windows(binary)}" "{windows(target)}"\n', newline="\r\n")
        subprocess.run(["/mnt/c/Windows/System32/cmd.exe", "/d", "/c", windows(batch)], cwd=work, check=True)
        captures = list(target.rglob("*.bin"))
        assert len(captures) == (1 if mode == 0 else 0)
        if captures:
            import struct
            header = struct.unpack("<6I", captures[0].read_bytes()[:24])
            assert header[:2] == (0x48565044, 1)
            assert captures[0].stat().st_size == header[2] + header[3]
            report = captures[0].with_suffix(".txt").read_text()
            assert "predecessor reached by forward walk" in report and "module " in report
            analysis = reporter.analyze(captures[0])
            assert analysis["coverage"]["events"] == 36004
            assert len(analysis["allocations"]) == 1
            assert analysis["allocations"][0]["requested_size"] == 3000
            assert any(not chunk["readable"] for chunk in analysis["windows"][0]["chunks"])
            assert analysis["coverage"]["module_table_available"]
            truncated = captures[0].with_name("truncated.bin")
            truncated.write_bytes(captures[0].read_bytes()[:-1])
            try:
                reporter.analyze(truncated)
                raise AssertionError("truncated capture accepted")
            except ValueError:
                pass
