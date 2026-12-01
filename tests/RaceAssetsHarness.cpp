#include <cassert>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <strings.h>
#include <vector>

using DWORD=unsigned;
constexpr unsigned MAX_PATH=260, INVALID_FILE_ATTRIBUTES=~0u, FILE_ATTRIBUTE_DIRECTORY=16;
constexpr unsigned kFormType_TESObjectSTAT=32, kFormType_TESObjectREFR=58;
#define _stricmp strcasecmp
template<size_t N, class... Args> int sprintf_s(char(&out)[N],const char* fmt,Args... args) {
    return std::snprintf(out,N,fmt,args...);
}
void Log(const char*,...) {}
std::string missing;
bool enabled=true;
unsigned fileChecks=0,lookups=0,detaches=0,queues=0;
unsigned GetModuleFileNameA(void*,char* out,unsigned) { std::strcpy(out,"D:\\Game\\FalloutNV.exe"); return std::strlen(out); }
unsigned GetPrivateProfileIntA(const char*,const char*,int,const char* path) {
    assert(std::string(path)=="D:\\Game\\Data\\config\\DrivablesRaceAssets.ini");return enabled;
}
DWORD GetFileAttributesA(const char* path) {
    ++fileChecks;return !missing.empty()&&std::string(path).find(missing)!=std::string::npos?INVALID_FILE_ATTRIBUTES:0;
}
struct TESForm { unsigned refID=0,typeID=0; virtual ~TESForm()=default; };
struct Model {
    std::string path;
    const char* GetModelPath() {return path.c_str();}
    void SetModelPath(const char* value) {path=value;}
};
struct TESObjectSTAT : TESForm { Model model; };
struct Cell { unsigned refID=100; } cell;
std::function<void()> onDetach,onQueue;
struct TESObjectREFR : TESForm {
    TESForm* baseForm=nullptr; Cell* parentCell=&cell; bool deleted=false,disabled=false; void* root=(void*)1;
    bool IsDeleted(){return deleted;} bool GetDisabled(){return disabled;} void* GetRefNiNode(){return root;}
    void Set3D(void* value,bool unload) {
        assert(!value&&unload&&root&&baseForm->refID==0x00171F02);
        root=nullptr;++detaches;
        if(onDetach)onDetach();
    }
};
std::map<unsigned,std::unique_ptr<TESForm>> forms;
TESForm* LookupForm(unsigned id) {++lookups;auto it=forms.find(id);return it==forms.end()?nullptr:it->second.get();}
struct DataHandler {
    std::vector<std::string> names;
    static DataHandler* GetSingleton();
    unsigned GetActiveModCount(){return names.size();}
    const char* GetNthModName(unsigned i){return names.at(i).c_str();}
} handler;
DataHandler* DataHandler::GetSingleton(){return &handler;}
struct ModelLoader {
    static ModelLoader* GetSingleton();
    void QueueReference(TESObjectREFR* ref) {
        assert(!ref->root&&ref->baseForm->refID==0x01000C69);
        ++queues;ref->root=(void*)2;
        if(onQueue)onQueue();
    }
} loader;
ModelLoader* ModelLoader::GetSingleton(){return &loader;}

std::map<std::string,TESForm*> editors;
template<class T>T CdeclCall(unsigned address,const char* edid) {assert(address==0x483A00);auto it=editors.find(edid);return it==editors.end()?nullptr:static_cast<T>(it->second);}

#define RACE_ASSETS_TEST
#include "../drivables/RaceAssets.cpp"

using namespace Drivables::RaceAssets;
TESObjectSTAT* add(unsigned id,const char* path) {
    auto value=std::make_unique<TESObjectSTAT>();value->refID=id;value->typeID=kFormType_TESObjectSTAT;
    value->model.path=path;auto result=value.get();forms[id]=std::move(value);return result;
}
TESObjectREFR* finish() {return static_cast<TESObjectREFR*>(forms.at(0x01241FC3).get());}
void fixture() {
	forms.clear();
	handler.names = {"FalloutNV.esm", "New Vegas Drivables.esm", "IvanpahRaceway.esm", "IvanpahRace.esm", "MojaveCycleCircuit.esm", "MojaveOval.esm"};
	s_finishRef=s_finishBase=s_generation=0;s_frames=kPollFrames;s_busy=s_initialized=false;
    enabled=true;missing.clear();fileChecks=lookups=detaches=queues=0;onDetach=onQueue=nullptr;cell.refID=100;
    editors.clear();unsigned next=0x01001000;
    for(const auto& a:s_assets)editors[a.edid]=add(next++,a.source);
    add(0x00171F02,"clutter\\trackFlag.NIF");
    add(0x01000C69,"drivables\\race\\salvage\\finish_copy.nif");
    auto ref=std::make_unique<TESObjectREFR>();ref->refID=0x01241FC3;ref->typeID=kFormType_TESObjectREFR;
    ref->baseForm=forms.at(0x00171F02).get();forms[ref->refID]=std::move(ref);
}
int main() {
    fixture();Init();
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("NCSRaceAmber"))->model.path=="drivables\\race\\salvage\\gate_900_amber.nif");
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("IVCopyRaceAmber"))->model.path=="drivables\\race\\salvage\\gate_400_amber.nif");
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("MCCRaceFinish"))->model.path=="drivables\\race\\salvage\\finish_440.nif");
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("MOVRaceGreen"))->model.path=="drivables\\race\\salvage\\gate_900_green.nif");
    assert(Static(0x00171F02)->model.path=="clutter\\trackFlag.NIF");
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("DrvRepconnArenaAmber"))->model.path=="drivables\\race\\salvage\\gate_400_amber.nif");
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("DrvRepconnArenaGreen"))->model.path=="drivables\\race\\salvage\\gate_400_green.nif");
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("DrvRepconnArenaFinish"))->model.path=="drivables\\race\\salvage\\finish_440.nif");
    unsigned checks=fileChecks;Update();assert(detaches==1&&queues==1);
    for(unsigned i=0;i<600;++i)Update();assert(detaches==1&&queues==1&&fileChecks==checks);
    assert(finish()->baseForm->refID==0x01000C69);

    fixture();missing="gate_440_green.nif";Init();assert(!s_finishRef);
    assert(static_cast<TESObjectSTAT*>(FormByEditorID("IVCopyRaceAmber"))->model.path=="drivables\\ivanpah_buggy\\amber.nif");
    fixture();enabled=false;Init();Update();assert(!fileChecks&&!detaches);
    fixture();forms.erase(0x01000C69);Init();Update();assert(!detaches);
    fixture();handler.names[1]="unrelated.esm";Init();Update();assert(!s_finishRef&&!detaches);
    fixture();static_cast<TESObjectSTAT*>(FormByEditorID("IVCopyRaceAmber"))->model.path="custom.nif";Init();assert(static_cast<TESObjectSTAT*>(FormByEditorID("IVCopyRaceAmber"))->model.path=="custom.nif");
    fixture();Static(0x00171F02)->model.path="custom.nif";Init();Update();assert(!detaches);
    fixture();Init();finish()->root=nullptr;Update();assert(!detaches);finish()->root=(void*)1;Reset();Update();assert(queues==1);
    fixture();Init();finish()->disabled=true;Update();assert(!detaches);
    fixture();Init();finish()->deleted=true;Update();assert(!detaches);
    fixture();Init();finish()->baseForm=add(500,"other.nif");Update();assert(!detaches);

    fixture();Init();onDetach=[] {forms.erase(0x01241FC3);Update();};Update();assert(detaches==1&&!queues&&!s_busy);
    fixture();Init();onDetach=[] {Reset();Update();};Update();assert(detaches==1&&!queues&&!s_busy);
    fixture();Init();onDetach=[] {finish()->baseForm=add(500,"other.nif");};Update();assert(!queues);
    fixture();Init();onDetach=[] {finish()->root=(void*)3;};Update();assert(!queues);
    fixture();Init();onDetach=[] {static Cell other{200};finish()->parentCell=&other;};Update();assert(!queues);
    fixture();Init();onQueue=[] {forms.erase(0x01241FC3);Reset();Update();};Update();assert(detaches==1&&queues==1&&!s_busy);
    fixture();Init();Update();
    auto ref=std::make_unique<TESObjectREFR>();ref->refID=0x01241FC3;ref->typeID=kFormType_TESObjectREFR;
    ref->baseForm=forms.at(0x00171F02).get();forms[ref->refID]=std::move(ref);Reset();Update();
    assert(detaches==2&&queues==2);
    std::puts("RaceAssets: selection, optional content, streaming and callback lifetime passed");
}
