"""Exercise stunt presentation gates against live preference changes."""
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

root = Path(__file__).resolve().parents[1]
show = (root / "drivables/Showtime.cpp").read_text()

def function(signature):
    start = show.index("\n\t" + signature) + 1
    end = show.index("\n\t}", start) + len("\n\t}")
    return show[start:end]

fixture = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
using UInt8 = unsigned char;
using UInt32 = unsigned;
#include "drivables/Showtime.h"
constexpr int _TRUNCATE = -1;
template<size_t N> void strncpy_s(char (&out)[N], const char* in, int) { snprintf(out,N,"%s",in); }
template<size_t N> void strcpy_s(char (&out)[N], const char* in) { snprintf(out,N,"%s",in); }
namespace Drivables {
 struct Config { bool ridePopups=true; } s_cfgGlobal;
 namespace StuntXP { unsigned cards=0; void Carded(){++cards;} }
}
namespace Drivables::Showtime {
 void Play(Cue) {}
'''
state = (show[show.index("constexpr float kBigJumpAir"):show.index("struct CueDef")]
         + "static Inputs s_in;\n"
         + show[show.index("static bool s_jumpScored"):show.index("static void LoadPaths")])
functions = "\n".join(function(sig) for sig in [
    "void ShowCard(", "void Countdown(", "bool CurrentBig(", "void Banner(",
    "bool CurrentBanner(", "void Update(", "bool HasCard(", "bool CurrentCard("])
checks = r'''
}
int main() {
 using namespace Drivables;
 using namespace Drivables::Showtime;
 Inputs in;
 in.calm=true;
 Card card;
 BannerView banner;
 Big countdown;
 ShowCard("Stunt","Original jump","");
 Banner("First combo","",Tone::Good,"");
 Update(in,.2f);
 assert(CurrentCard(card) && CurrentBanner(banner) && HasCard());
 s_cfgGlobal.ridePopups=false;
 in.calm=false;
 Update(in,0);
 ShowCard("Record","Muted jump","");
 Banner("Muted combo","",Tone::Good,"");
 in.calm=true;
 Update(in,.1f);
 assert(!HasCard() && !CurrentCard(card) && !CurrentBanner(banner));
 assert(StuntXP::cards==2);
 Countdown(3,false);
 assert(HasCard() && CurrentBig(countdown) && !strcmp(countdown.text,"3"));
 Update(in,1);
 s_cfgGlobal.ridePopups=true;
 Update(in,.1f);
 assert(!HasCard() && !CurrentCard(card) && !CurrentBanner(banner));
 ShowCard("Record","Next jump","");
 Banner("Next combo","",Tone::Good,"");
 Update(in,.2f);
 assert(CurrentCard(card) && !strcmp(card.title,"Next jump"));
 assert(CurrentBanner(banner) && !strcmp(banner.line,"Next combo"));
}
'''
with TemporaryDirectory() as temp:
    cpp = Path(temp) / "popups.cpp"
    exe = Path(temp) / "popups"
    cpp.write_text(fixture + state + functions + checks)
    subprocess.run(["g++", "-std=c++17", "-fsanitize=address,undefined", "-no-pie",
                    "-I", str(root), str(cpp), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
    print("PASS ride popup toggle, queue clearing, stunt XP eligibility and race countdown")
