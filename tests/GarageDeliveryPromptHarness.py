"""Exercise the garage panel with a recording UI and simulated cap balances."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
garage = (root / "drivables/GarageManage.cpp").read_text()
header = (root / "drivables/GarageManage.h").read_text()
fixture = r'''
#include "drivables/GarageManagePolicy.h"
#include "tests/msvc_compat.h"
#include <cassert>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using UInt32 = unsigned;
struct ImDrawList {};
struct ImVec2 {};
struct PlayerCharacter { static int GetSingleton() { return 1; } };
struct { float mass; } profile;
auto ProfileForForm(unsigned) { return &profile; }
int LookupForm(unsigned id) { return id; }
int balance, reads;
int RefItemCount(int player, int item)
{
    assert(player == 1 && item == 0xF);
    ++reads;
    return balance;
}
template<size_t N, class... A> int sprintf_s(char (&out)[N], const char* fmt, A... args)
{
    return snprintf(out, N, fmt, args...);
}
#define strcpy_s(dst,src) strncpy_s(dst,src,_TRUNCATE)
int sprintf_s(char* out, size_t n, const char* fmt, unsigned amount) { return snprintf(out, n, fmt, amount); }
namespace GameFonts { enum Face { kGlowFutura, kGlowLarge, kLarge }; }
namespace NativeUI {
    struct Canvas {};
    enum class Align { Left, Centre };
    bool pad, click;
    std::string text;
    std::vector<std::string> buttons;
    float Hud(float alpha) { return alpha; }
    bool PadGlyphs() { return pad; }
    void SetLive(bool) {}
    void Backdrop(ImDrawList*, ImVec2, float) {}
    void Panel(ImDrawList*, Canvas, float, float, float, float) {}
    void Rule(ImDrawList*, Canvas, float, float, float) {}
    void TextFit(ImDrawList*, Canvas, GameFonts::Face, float x, float, float size,
                 float, float, const char* label, Align align = Align::Left)
    {
        if (!strcmp(label, "NOT ENOUGH CAPS")) assert(size >= 40 && x == 800 && align == Align::Centre);
        text += label;
        text += '\n';
    }
    template<class... A> void TextWrapped(A...) {}
    bool Button(ImDrawList*, Canvas, float, float, float, float, const char* label, bool live, bool)
    {
        if (live) buttons.push_back(label);
        return live && click;
    }
}
void Log(const char*, ...) {}
namespace VehicleGarage {
    unsigned SendAllToGarage() { assert(false); return 0; }
    bool SendToGarage(unsigned, const char*&) { assert(false); return false; }
    unsigned ScrapBonus(unsigned) { assert(false); return 0; }
    bool Scrap(unsigned, const char*&, bool) { assert(false); return false; }
}
'''
fixture += header[header.index("namespace Drivables"):header.index("bool OfferDelivery")] + "}\n"
fixture += garage[garage.index("namespace Drivables"):garage.index("static bool AnyParked")]
fixture += garage[garage.index("void Configure("):garage.index("uint32_t Deliver(")]
fixture += garage[garage.index("bool IsOpen()"):]
fixture += r'''
int main()
{
    using namespace NativeUI;
    using namespace Drivables::GarageManage;
    Outcome outcome;
    auto show = [&] {
        text.clear();
        buttons.clear();
        int before = reads;
        assert(!Draw(nullptr, {}, {}, outcome));
        assert(before == reads);
    };
    for (unsigned fee : {250u, 500u, 1000u}) {
        profile.mass = fee == 250 ? 500 : fee == 500 ? 1500 : 2100;
        for (int have : {0, (int)fee - 1}) {
            balance = have;
            pad = have != 0;
            assert(OfferDelivery(11, 22, "Old Rusty", 0));
            show();
            assert(text.find("NOT ENOUGH CAPS") != std::string::npos);
            assert(text.find("Old Rusty") != std::string::npos);
            assert(text.find("Delivery costs " + std::to_string(fee) + " caps. You have " + std::to_string(have) + ".") != std::string::npos);
            assert(text.find("YOU NEED " + std::to_string(fee - have) + (have ? " MORE CAP\n" : " MORE CAPS\n")) != std::string::npos);
            assert(buttons.size() == 1 && buttons.front() == "BACK");
            assert(!Input(1, true, false, outcome) && !IsOpen() && !outcome.delivery);
        }
        balance = fee;
        assert(OfferDelivery(11, 22, "Old Rusty", fee + 1));
        assert(!Input(0, true, false, outcome) && !IsOpen() && !outcome.delivery);
        assert(OfferDelivery(11, 22, "Old Rusty", 0));
        show();
        assert(buttons.size() == 2 && buttons.front() == "PAY & DELIVER");
        assert(Input(-1, true, false, outcome) && outcome.delivery == 11 && outcome.fee == fee);
        assert(!OfferDelivery(11, 22, "Old Rusty", fee));
        --balance;
        outcome = {};
        assert(OfferDelivery(11, 22, "Old Rusty", fee));
        click = true;
        show();
        assert(!IsOpen() && !outcome.delivery);
        click = false;
        assert(OfferDelivery(11, 22, "Old Rusty", 0));
        assert(!Input(0, false, true, outcome) && !IsOpen());
    }
    Configure(0.5f, false);
    profile.mass = 1500;
    balance = 250;
    assert(OfferDelivery(11, 22, "Old Rusty", 0));
    show();
    assert(buttons.size() == 2 && buttons.front() == "PAY & DELIVER");
    assert(Input(-1, true, false, outcome) && outcome.delivery == 11 && outcome.fee == 250);
    assert(!OfferDelivery(11, 22, "Old Rusty", 250));
    Configure(1.0f, true);
    balance = 0;
    assert(!OfferDelivery(11, 22, "Old Rusty", 0));
    Configure(1.0f, false);
}
'''
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / "garage"
    subprocess.run(["g++", "-I", str(root), "-std=c++17", "-x", "c++", "-", "-o", str(exe)],
                   input=fixture, text=True, check=True)
    subprocess.run([exe], cwd=d, check=True)
print("PASS all delivery fees, shortfall display, exact funds, balance change and back controls")
