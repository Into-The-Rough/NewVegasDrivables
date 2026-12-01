from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

root = Path(__file__).resolve().parents[1]
#exercise the production adapter against the virtual stream contract verified in ida
stub = r'''
#pragma once
#include <cassert>
#include <cstdint>
using UInt32 = uint32_t;
struct BSFile {
    UInt32 m_trueFilePos = 0;
    virtual void Destructor(bool) = 0;
    virtual bool IsReadable() = 0;
    virtual UInt32 GetSize() = 0;
    virtual UInt32 ReadBuf(void*, UInt32) = 0;
};
extern BSFile* nextFile;
template<class T> T CdeclCall(UInt32 address, const char* path, UInt32 mode, UInt32 buffer, UInt32 archive) {
    assert(address == 0xAFDF20 && path && mode == 0 && buffer == 0x4000 && archive == 2);
    return static_cast<T>(nextFile);
}
'''
harness = r'''
#include "nvse/GameAPI.h"
#include "drivables/GameFiles.h"
#include <cstdarg>
#include <sys/mman.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
BSFile* nextFile = nullptr;
std::string messages;
void Log(const char* format, ...) {
    char text[1024]; va_list args; va_start(args, format);
    vsnprintf(text, sizeof(text), format, args); va_end(args);
    messages += text;
}
struct File : BSFile {
    bool readable = true;
    UInt32 size = 8, returned = 8, reads = 0, closes = 0;
    void Destructor(bool free) override { assert(free); ++closes; }
    bool IsReadable() override { return readable; }
    UInt32 GetSize() override { assert(readable); return size; }
    UInt32 ReadBuf(void* output, UInt32 bytes) override {
        assert(bytes == 8); ++reads;
        memcpy(output, "decoded!", returned);
        return returned;
    }
};
int main() {
    using Drivables::GameFiles::Read;
    std::vector<uint8_t> output{1,2,3};
    assert(!Read(nullptr, 2, output) && output.empty());
    assert(!Read("", 2, output) && output.empty());
    assert(!Read("missing", 2, output) && output.empty());
    assert(messages.find("open failed") != std::string::npos);
    File good; nextFile = &good;
    assert(Read("archive", 2, output));
    assert(std::string(output.begin(), output.end()) == "decoded!");
    assert(good.reads == 1 && good.closes == 1);
    File bad; bad.readable = false; nextFile = &bad;
    assert(!Read("unreadable", 2, output) && output.empty());
    assert(bad.reads == 0 && bad.closes == 1);
    for (UInt32 size : {0u, (64u << 20) + 1}) {
        File invalid; invalid.size = size; nextFile = &invalid;
        assert(!Read("invalid-size", 2, output) && output.empty());
        assert(invalid.reads == 0 && invalid.closes == 1);
    }
    File decoded; decoded.m_trueFilePos = 60; nextFile = &decoded;
    assert(Read("decoded-length", 2, output));
    assert(output.size() == 8 && decoded.closes == 1);
    File shortRead; shortRead.returned = 3; nextFile = &shortRead;
    assert(!Read("truncated", 2, output) && output.empty());
    assert(shortRead.reads == 1 && shortRead.closes == 1);
    assert(messages.find("expected 8, got 3") != std::string::npos);
    //the known archive vtable selects its physical-position contract in the production adapter
    void* page = mmap(reinterpret_cast<void*>(0x10A4000), 4096,
        PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    assert(page != MAP_FAILED);
    File embedded; embedded.size = 55; embedded.m_trueFilePos = 47;
    void** original = *reinterpret_cast<void***>(&embedded);
    void* archiveTable = reinterpret_cast<void*>(0x10A45FC);
    memcpy(archiveTable, original, 4 * sizeof(void*));
    *reinterpret_cast<void**>(&embedded) = archiveTable;
    nextFile = &embedded;
    assert(Read("embedded-name", 2, output));
    assert(std::string(output.begin(), output.end()) == "decoded!");
    assert(embedded.reads == 1 && embedded.closes == 1);
    embedded.returned = 3;
    assert(!Read("truncated-archive", 2, output) && output.empty());
    assert(embedded.closes == 2);
    embedded.m_trueFilePos = 56;
    assert(!Read("bad-position", 2, output) && output.empty());
    assert(embedded.reads == 2 && embedded.closes == 3);
    embedded.m_trueFilePos = 55;
    assert(!Read("empty-payload", 2, output) && output.empty());
    assert(embedded.reads == 2 && embedded.closes == 4);
    *reinterpret_cast<void***>(&embedded) = original;
    munmap(page, 4096);
    puts("game files contract adapter passed");
}
'''
with TemporaryDirectory() as temporary:
    temp = Path(temporary)
    (temp / 'nvse').mkdir()
    (temp / 'nvse/GameAPI.h').write_text(stub)
    (temp / 'test.cpp').write_text(harness)
    exe = temp / 'test'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-I', str(temp), '-I', str(root),
                    str(root / 'drivables/GameFiles.cpp'), str(temp / 'test.cpp'),
                    '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
