"""Exercise the production lookup against vanilla and extended engine call contracts."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
fixture = r'''
#include <cassert>
#include <cstring>
#include <strings.h>
using UInt8 = unsigned char;
using UInt32 = unsigned;
struct ModInfo { const char* name; UInt8 modIndex; };
struct DataHandler {
    static DataHandler* current;
    static DataHandler* GetSingleton() { return current; }
};
DataHandler data;
DataHandler* DataHandler::current = &data;
ModInfo files[] = {{"FalloutNV.esm", 0}, {"New Vegas Drivables.esm", 0x83},
    {"Last.esp", 0xFE}, {"Previous.esp", 0xFD}, {"Inactive.esp", 0xFF},
    {"SmallA.esp", 0xFE}, {"SmallB.esp", 0xFE}, {"Medium.esp", 0xFD}};
bool extended = false;
template<class T> T ThisCall(UInt32 addr, DataHandler* handler, const char* name) {
    assert(addr == 0x462F40 && handler == &data);
    for (auto& file : files) if (!strcasecmp(name, file.name)) return &file;
    return nullptr;
}
template<class T> T ThisCall(UInt32 addr, DataHandler* handler, UInt32 index) {
    assert(addr == 0x465010 && handler == &data);
    if (extended && (index >> 24) == 0xFE) {
        switch ((index >> 12) & 0xfff) {
            case 0: return &files[5];
            case 1: return &files[6];
            default: return nullptr;
        }
    }
    if (extended && (index >> 16) == 0xFD01) return &files[7];
    if (extended && index >= 0xFD) return nullptr;
    for (unsigned i = 0; i < 4; ++i)
        if (index == files[i].modIndex) return &files[i];
    return nullptr;
}
'''
checks = r'''
#include "drivables/PluginFiles.cpp"
int main() {
    using namespace Drivables::PluginFiles;
    for (bool mode : {false, true}) {
        extended = mode;
        assert(FullIndex("falloutnv.ESM") == 0);
        assert(FullIndex("New Vegas Drivables.esm") == 0x83);
        assert(FullIndex("Unavailable.esp") == 0xFF);
        assert(FullIndex("Inactive.esp") == 0xFF);
        assert(FullIndex("") == 0xFF && FullIndex(nullptr) == 0xFF);
        assert(!strcmp(NameForForm(0x83001234), "New Vegas Drivables.esm"));
        assert(!*NameForForm(0xFF123456));
    }
    extended = false;
    assert(FullIndex("Last.esp") == 0xFE && FullIndex("Previous.esp") == 0xFD);
    assert(!strcmp(NameForForm(0xFE001234), "Last.esp"));
    assert(!strcmp(NameForForm(0xFD011234), "Previous.esp"));
    extended = true;
    assert(FullIndex("SmallA.esp") == 0xFF && FullIndex("SmallB.esp") == 0xFF);
    assert(FullIndex("Medium.esp") == 0xFF);
    assert(!strcmp(NameForForm(0xFE000234), "SmallA.esp"));
    assert(!strcmp(NameForForm(0xFE001234), "SmallB.esp"));
    assert(!strcmp(NameForForm(0xFD011234), "Medium.esp"));
    assert(!*NameForForm(0xFE999234));
    DataHandler::current = nullptr;
    assert(FullIndex("FalloutNV.esm") == 0xFF && !*NameForForm(0x00001234));
}
'''
with tempfile.TemporaryDirectory() as temp:
    work = Path(temp)
    (work / 'nvse').mkdir()
    (work / 'nvse/GameData.h').touch()
    (work / 'nvse/GameAPI.h').write_text('#include <initializer_list>\n' + fixture)
    source = work / 'main.cpp'
    source.write_text(checks)
    binary = work / 'lookup'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror', '-I', str(work),
                    '-I', str(root), str(source), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True)
print('Plugin lookup passed for vanilla and extended file lists')
