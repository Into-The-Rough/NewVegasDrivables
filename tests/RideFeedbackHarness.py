"""Run the production mount, glider and crusher displays with controlled inputs."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def section(file, start, end):
    source = (root / 'drivables' / file).read_text()
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


load = section('RiderFitness.cpp', 'bool DescribeLoad(', 'static Profile ReadProfile(')
keys = section('HangGlider.cpp', 'struct GaugeKeys {', 'static GaugeKeys s_keys')
quote = section('ScrapyardCrusher.cpp', 'char parts[64]', 's_phase = Prompt;')
entry = section('RiderFitness.cpp', 'void AnnounceMount(', 'void ScaleConfig(')
core = (root / 'Drivables.cpp').read_text()
start = core.index('static unsigned warnedRide', core.index('static bool ProduceDrivingControls('))
ceiling = core[start:core.index('\n\t\t\t}', start)]
unit = r"""
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
using UInt32 = unsigned;
template<size_t N, class... T> void sprintf_s(char (&s)[N], const char* fmt, T... args) {
    int n = snprintf(s, N, fmt, args...);
    assert(n >= 0 && n < (int)N);
}
namespace RideControls {
    bool pad;
    bool PadUsedLast() {return pad;}
    enum class Action {MoveForward, MoveBack, Jump, Crouch};
}
namespace Hints {
    unsigned reads;
    void KeyLabel(RideControls::Action a, char (&out)[48], bool pad) {
        const char* names[2][4]={{"I","K","ALT","C"},{"UP","DOWN","RB","LB"}};
        strcpy(out, names[pad][(unsigned)a]);
        ++reads;
    }
}
""" + keys + r"""
struct Config { float maxRiderLoad,loadFree,cartStall,cartFree; } pack{2800,500,6000,1200};
struct Actor { unsigned refID=1; } mount;
struct PlayerCharacter:Actor {
    static PlayerCharacter* GetSingleton(){static PlayerCharacter player;return &player;}
};
struct Settings { bool load=true; } settings;
Settings ReadSettings(){return settings;}
namespace Trailer { float mass; float DrawnWeight(unsigned){return mass;} }
namespace RideContinuation {
    unsigned generation;
    unsigned Capture(Actor*){return generation;}
    bool Current(unsigned g){return g==generation;}
}
bool DescribeLoad(Actor*,const Config&,char*,UInt32);
unsigned interrupt, reads;
bool VehicleCargoWeight(Actor*,float& bags){
    bags=450;
    if(interrupt==1) ++RideContinuation::generation;
    if(interrupt==3) { char s[160]={};assert(!DescribeLoad(&mount,pack,s,sizeof(s))); }
    return interrupt!=4;
}
float CarriedWeight(Actor*){
    ++reads;
    if(interrupt==2) ++RideContinuation::generation;
    return 150;
}
""" + load + r"""
void Offer(unsigned count, unsigned fitted){
    char s_message[512],s_name[64];
    memset(s_name,'X',63);
    s_name[63]=0;
    struct {int caps,scrap;} total{120+(int)fitted,4};
""" + quote + r"""
    assert(strstr(s_message,"cannot be undone"));
    assert(strstr(s_message,"killed"));
    assert(strstr(s_message,fitted?"620 caps":"120 caps"));
    assert(bool(strstr(s_message,"Includes 500 caps for fitted parts"))==bool(fitted));
}
namespace Messages {
struct Config { bool livingMount=true, riderLimbs=true; float loadNoticeLoss=.1f; const char* mountNoun="Brahmin"; int driveArms=1; } config;
namespace RideTransitionAccess { const Config& DefaultConfig(){return config;} }
struct TESObjectREFR {struct {float z;} position;} vehicle;
struct Factors { float loadTop=1,cartTop=1;bool cartStalled=false,legHurt=false,armHurt=false; } factors;
Factors Evaluate(Actor*,TESObjectREFR*,const Config&){return factors;}
bool lame;
bool LameLegs(TESObjectREFR*,char* out,UInt32){strcpy(out,"its front leg");return lame;}
unsigned messages;
char last[512];
void CornerMessage(const char* text){++messages;strcpy(last,text);}
void Log(const char*, ...){}
template<size_t N> void strcpy_s(char (&s)[N],const char* text){assert(strlen(text)<N);strcpy(s,text);}
template<size_t N> void strcat_s(char (&s)[N],const char* text){assert(strlen(text)+strlen(s)<N);strcat(s,text);}
""" + entry + r"""
float climb(float height,unsigned s_playerRideGeneration,bool s_aiDriving=false){
    auto* veh=&vehicle;
    veh->position.z=height;
    bool bw=true;
    float topGu=1000, s_hoverVertCmd=1;
    """ + ceiling + r"""
    return s_hoverVertCmd;
}
void check(){
    AnnounceMount(&mount,&vehicle,config);
    assert(!messages);
    lame=true;
    factors={.75f,.35f,true,true,true};
    AnnounceMount(&mount,&vehicle,config);
    assert(messages==1&&strstr(last,"Brahmin")&&strstr(last,"Cart too heavy")&&strstr(last,"75%")&&strstr(last,"arm and leg"));
    messages=0;
    for(int i=0;i<1200;++i) assert(climb(601,1)==0);
    assert(messages==1&&climb(599,1)>0&&climb(601,1)==0&&messages==1);
    assert(climb(500,2,true)>0&&climb(601,2,true)==0&&messages==1);
    assert(climb(500,1)>0&&climb(601,1)==0&&messages==2);
    assert(climb(601,2)==0&&messages==3);
}
}
int main(){
    Messages::check();
    char out[160]={};
    auto describe=[&](){out[0]=0;return DescribeLoad(&mount,pack,out,sizeof(out));};
    assert(describe() && strstr(out,"600 / 2800") && strstr(out,"over 500") && strstr(out,"stalls at 6000"));
    Trailer::mass=1700;
    assert(describe() && strstr(out,"1700 / 6000"));
    reads=0;
    interrupt=1;
    assert(!describe() && !reads && !*out);
    interrupt=2;
    assert(!describe() && !*out);
    interrupt=3;
    assert(describe() && *out);
    interrupt=4;
    assert(describe() && !*out);
    interrupt=0;
    settings.load=false;
    assert(describe() && !*out);
    GaugeKeys g;
    g.Update(0.01f);
    assert(strstr(g.launch,"ALT") && strstr(g.pitch,"K PULL UP") && strstr(g.lift,"C AIRBRAKE"));
    g.Update(0.05f);
    assert(Hints::reads==4);
    RideControls::pad=true;
    g.Update(0.01f);
    assert(strstr(g.launch,"RB") && strstr(g.lift,"LB AIRBRAKE") && strstr(g.pitch,"DOWN PULL UP"));
    Offer(1,0); Offer(1,500); Offer(6,500); Offer(6,0);
}
"""
with tempfile.TemporaryDirectory() as temp:
    binary = Path(temp) / 'feedback'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-x', 'c++', '-', '-o', binary],
                   input=unit, text=True, check=True)
    subprocess.run([binary], check=True)
print('PASS mount loads and interrupted reads, glider key changes, crusher totals and warnings')
