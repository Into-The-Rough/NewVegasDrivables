"""Capture the real result page's labels, rows and enabled action prompts."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root=Path(__file__).resolve().parents[1]
source=(root/'drivables/HordeChallengePage.cpp').read_text()
source='\n'.join(line for line in source.splitlines() if not line.startswith('#include'))
fixture=r'''
#include "drivables/HordeChallenge.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <string>
#include <vector>
struct ImDrawList {};
struct ImVec2 {float x=0,y=0;};
template<size_t N,class... A>int sprintf_s(char(&s)[N],const char* f,A... a){return snprintf(s,N,f,a...);}
template<class... A>int sprintf_s(char* s,size_t n,const char* f,A... a){if constexpr(sizeof...(a)==0)return snprintf(s,n,"%s",f);else return snprintf(s,n,f,a...);}
namespace Drivables {
 namespace GameFonts {enum {kGlowLarge,kLarge};}
 namespace NativeUI {
 struct Canvas {float scale=1;};enum class Align {Centre};
 struct Prompt {const char* pad;const char* key;const char* text;bool enabled;};
 std::vector<std::string> labels;std::vector<Prompt> prompts;int picked=-1;
 int Hud(float){return 0;}
 void Text(ImDrawList*,const Canvas&,int,float,float y,float height,int,const char* text){assert(y+height<796);labels.emplace_back(text);}
 void Text(ImDrawList* d,const Canvas& c,int f,float x,float y,float h,int color,const char* t,Align){Text(d,c,f,x,y,h,color,t);}
 void TextFit(ImDrawList* d,const Canvas& c,int f,float x,float y,float h,float,int color,const char* t){Text(d,c,f,x,y,h,color,t);}
 void TextWrapped(ImDrawList* d,const Canvas& c,int f,float x,float y,float h,float,float,int color,const char* t){Text(d,c,f,x,y,h,color,t);}
 void Rule(ImDrawList*,const Canvas&,float,float,float,float){}
 void Frame(ImDrawList*,const Canvas&,float,float,float,float,float){}
 int Prompts(ImDrawList*,const Canvas&,float,float,const Prompt* p,unsigned n){prompts.assign(p,p+n);return picked>=0&&unsigned(picked)<n&&p[picked].enabled?picked:-1;}
 }
}
'''
tests=r'''
using namespace Drivables;
using namespace HordeChallenge;
static bool Has(const char* wanted){for(auto& label:NativeUI::labels)if(label.find(wanted)!=std::string::npos)return true;return false;}
static Action Draw(Status& s){NativeUI::labels.clear();return HordeChallengePage::Draw(nullptr,{},s);}
int main(){
 Status s;s.available=s.here=s.canReturn=true;s.phase=Phase::Failed;s.result=Result::Wrecked;s.kills=123;s.remaining=180;
 s.records.runs=5;s.records.count=5;s.records.totalKills=999;s.records.bestTime=300000;s.records.wins=1;s.newBest=true;
 for(unsigned i=0;i<5;++i)s.records.top[i]={100-i,300000,7,Result::Survived};
 Draw(s);assert(Has("BUGGY DESTROYED")&&Has("123 KILLS")&&Has("2:00 SURVIVED")&&Has("NEW HIGH SCORE")&&Has("999 TOTAL KILLS")&&Has("5.   96 KILLS"));
 assert(std::string(NativeUI::prompts[0].text)=="GO AGAIN"&&NativeUI::prompts[0].enabled&&!NativeUI::prompts[1].enabled&&std::string(NativeUI::prompts[2].text)=="GO HOME"&&NativeUI::prompts[2].enabled);
 NativeUI::picked=0;assert(Draw(s)==Action::Start);NativeUI::picked=2;assert(Draw(s)==Action::Home);
 s.phase=Phase::Survived;s.result=Result::Survived;s.remaining=0;Draw(s);assert(Has("5:00 SURVIVED"));
 s.result=Result::Abandoned;s.phase=Phase::Failed;Draw(s);assert(Has("LEFT THE BUGGY")&&NativeUI::prompts[0].enabled&&NativeUI::prompts[2].enabled&&!NativeUI::prompts[1].enabled);
 s.saved=false;Draw(s);assert(Has("could not be saved"));
 s.phase=Phase::Idle;s.result=Result::None;s.records.last={42,61000,2,Result::Died};Draw(s);assert(Has("LAST RUN: 42 KILLS")&&Has("YOU DIED"));
 s.available=false;NativeUI::picked=0;assert(Draw(s)==Action::None);
 puts("horde result page: summary, five scores, saved totals, retry/home, unavailable action and normal-death history passed");
}
'''
with TemporaryDirectory(prefix='horde-page-') as tmp:
    path=Path(tmp)/'page.cpp';path.write_text(fixture+source+tests);exe=Path(tmp)/'page'
    subprocess.run(['g++','-std=c++17','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-omit-frame-pointer','-I',str(root),str(path),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
