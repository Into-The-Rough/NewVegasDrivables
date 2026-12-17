"""Exercise the production overlay order with NativeUI's real frame/colour state."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]


def function(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    depth = 1
    end = brace + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


native = (root / 'drivables/NativeUI.cpp').read_text()
overlays = (root / 'drivables/Overlays.cpp').read_text()
fixture = r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include "drivables/HordeHudTrace.h"
using UInt32=uint32_t; using UInt8=uint8_t; using ImU32=uint32_t;
constexpr unsigned IM_COL32_A_SHIFT=24;
struct ImVec2 {float x=1920,y=1080;};
struct ImDrawList {struct {int Size=0;} VtxBuffer;};
float Clamp(float v,float lo,float hi){return v<lo?lo:v>hi?hi:v;}
ImU32 Color(UInt8 r,UInt8 g,UInt8 b,UInt8 a){return r|(UInt32(g)<<8)|(UInt32(b)<<16)|(UInt32(a)<<24);}
namespace Drivables {
namespace NativeUI {
struct Pointer {float x=0,y=0;bool down=false,pressed=false;};
static float s_fade=1;
static Pointer s_pointer;
static bool s_live=true,s_padGlyphs=false;
constexpr UInt32 kHudColorDefault=0xFFB642FF;
static UInt32 s_hud=kHudColorDefault;
static UInt32 setting[2]={0,kHudColorDefault};
static uintptr_t kHudColorSetting=reinterpret_cast<uintptr_t>(setting);
'''
fixture += '\n'.join(function(native, signature) for signature in (
    'void BeginFrame(', 'void SetLive(', 'float Fade()', 'ImU32 Hud('))
fixture += r'''
}
static float transientAlpha=-1;
struct Card {float alpha=0;bool pad=false;unsigned serial=0;};
void Fading(const Card& card,bool pad){NativeUI::BeginFrame(card.alpha,{},pad);transientAlpha=float(NativeUI::Hud(1)>>24)/255;}
namespace HordeBoundary {void Draw(ImDrawList* d,const ImVec2&){d->VtxBuffer.Size+=8;}}
namespace HordePickups {void Draw(ImDrawList* d,const ImVec2&){d->VtxBuffer.Size+=12;}}
namespace HordeChallengePage {
unsigned alpha=0;bool live=true,pad=false;
void DrawHUD(ImDrawList* d,const ImVec2&,int){
 alpha=NativeUI::Hud(1)>>24;live=NativeUI::s_live;pad=NativeUI::s_padGlyphs;
 if(alpha)d->VtxBuffer.Size+=24;
}
}
namespace SightView {void Draw(ImDrawList*,const ImVec2&) {}}
namespace Balloon {void DrawGauge(ImDrawList*,const ImVec2&) {}}
namespace HangGlider {void DrawGauge(ImDrawList*,const ImVec2&) {}}
namespace SeatGauge {void Draw(ImDrawList*,const ImVec2&) {}}
namespace TrainHud {void Draw(ImDrawList*,const ImVec2&) {}}
namespace TrafficDraw {void Draw(ImDrawList*,const ImVec2&) {}}
namespace RaceStandings {void Draw(ImDrawList*,const ImVec2&,const Card& c,bool pad){Fading(c,pad);}}
namespace HorseAffinityFeedback {void Draw(ImDrawList*,const ImVec2&,const Card& c,bool pad,float,float){Fading(c,pad);}}
namespace AwardNotification {void Draw(ImDrawList*,const ImVec2&,const Card& c,bool pad){Fading(c,pad);}void Rendered(unsigned){}}
namespace Overlays {
struct Frame {
 bool hordeShown=true,sightShown=false,standingsShown=false,hintShown=false,showShown=false,
 bannerShown=false,bigShown=false,affinityShown=false,balloonShown=false,gliderShown=false,trainShown=false,seatShown=false,trafficShown=false,awardShown=false;
 unsigned alertCount=0;
 Card hint,alerts[2],standings,show,banner,big,affinity,award;
 int horde=0;
};
void HintAnchor(const ImVec2&,float& right,float& bottom){right=0;bottom=0;}
void DrawHintCard(ImDrawList*,const ImVec2&,const Card& c,bool pad,unsigned){Fading(c,pad);}
void DrawShowCard(ImDrawList*,const ImVec2&,const Card& c,bool pad){Fading(c,pad);}
void DrawBanner(ImDrawList*,const ImVec2&,const Card& c,bool pad){Fading(c,pad);}
void DrawCountdown(ImDrawList*,const ImVec2&,const Card& c){Fading(c,false);}
'''
fixture += function(overlays, 'void Draw(ImDrawList* draw, const ImVec2& display, const Frame& frame, bool pad)')
fixture += r'''
}}
using namespace Drivables;
int main(){
 ImDrawList draw;
 Overlays::Frame frame;
 //a closed menu or the last fading card can leave any opacity in the shared state.
 for(float old : {0.0f,0.001f,0.25f,1.0f}) {
  NativeUI::BeginFrame(old,{50,50,true,true},false);
  Overlays::Draw(&draw,{},frame,true);
  assert(HordeChallengePage::alpha==255);
  assert(!HordeChallengePage::live && HordeChallengePage::pad);
  assert(!NativeUI::s_pointer.pressed);
 }
 bool Overlays::Frame::* flags[]={&Overlays::Frame::hintShown,&Overlays::Frame::showShown,
  &Overlays::Frame::bannerShown,&Overlays::Frame::bigShown,&Overlays::Frame::standingsShown,
  &Overlays::Frame::affinityShown,&Overlays::Frame::awardShown};
 for(auto flag:flags) {
  frame.*flag=true;
  Overlays::Draw(&draw,{},frame,false);
  assert(HordeChallengePage::alpha==255 && transientAlpha==0);
  frame.*flag=false;
  Overlays::Draw(&draw,{},frame,false);
  assert(HordeChallengePage::alpha==255);
 }
 frame.alertCount=2;frame.alerts[1].alpha=0.25f;
 Overlays::Draw(&draw,{},frame,false);
 assert(HordeChallengePage::alpha==255 && transientAlpha>0.24f && transientAlpha<0.26f);
 frame.alertCount=0;
 for(unsigned i=0;i<1000;++i) {
  Overlays::Draw(&draw,{},frame,false);
  assert(HordeChallengePage::alpha==255);
 }
 puts("horde overlays: prior menu fade, fading cards, alert opacity and persistent counter passed");
}
'''
with TemporaryDirectory(prefix='horde-fade-') as tmp:
    path = Path(tmp) / 'fade.cpp'
    path.write_text(fixture)
    exe = Path(tmp) / 'fade'
    subprocess.run(['g++', '-std=c++17', '-Wall', '-Wextra', '-Werror',
                    '-fsanitize=address,undefined', '-fno-omit-frame-pointer',
                    '-I', str(root), str(path), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
