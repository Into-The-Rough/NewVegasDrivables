#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using UInt8 = uint8_t;

struct ImDrawList {};

struct ImVec2 { float x, y; };

struct Rect {
	float x, y, w, h;

	bool Contains(float px, float py) { return px >= x && px <= x + w && py >= y && py <= y + h; }
};

struct Canvas {
	float scale, x, y;

	Rect Box(float px, float py, float w, float h) const { return {x + px * scale, y + py * scale, w * scale, h * scale}; }
};

struct OSInputGlobals { UInt8 keyBinds[28] = {}; };

struct Pad { unsigned wButtons = 0; };

static bool active = false, acknowledged = false, claimed = false, back = false, consumed = false;
static bool horsePostponed = false;
static std::string footer;
static int chosen = -1, postponed = 0;
static float panelHeight;
static std::vector<std::string> titles, buttons;
static bool s_choiceOpen = false, s_choiceVehicle = false, s_choiceArmed = false;
static bool s_open = false, s_renderQueued = false, s_usingPad = false, s_blockPadRelease = false, padBack = false;
template<size_t N> static void strcpy_s(char (&out)[N], const char* text) { std::snprintf(out, N, "%s", text); }
#include "Notice.inc"
static unsigned s_choiceSelected = 0;
static float s_openAmount = 1, s_mouseX = 0, s_mouseY = 0, s_choiceMouseX = 0, s_choiceMouseY = 0;
static bool s_mouseDown[3] = {}, s_mousePressed[3] = {};
static UInt8 s_keys[256] = {}, previousKeys[256] = {};
static Pad s_pad, previousPad;
static Rect s_choiceButtons[2];
constexpr unsigned kKeyEnter = 28, kXboxMask_BUTTON_A = 4096;
constexpr int kGlowFutura = 0, kLarge = 1;

struct Navigation {
	int horizontal = 0;

	int Horizontal() { return horizontal; }
} s_nav;

namespace MenuNav {
	enum class Action {
		Back
	};
}

static bool Nav(MenuNav::Action) { return back; }

static void ConsumeBack()
{
	consumed = true;
	s_blockPadRelease = padBack;
}

static bool KeyPressed(unsigned key) { return s_keys[key] && !previousKeys[key]; }

static bool PadButtonPressed(unsigned button) { return (s_pad.wButtons & button) && !(previousPad.wButtons & button); }

static float Clamp(float value, float low, float high) { return std::clamp(value, low, high); }

static float Hud(float alpha) { return alpha; }

static void Panel(ImDrawList*, const Canvas&, float, float, float, float height) { panelHeight = height; }

static void Text(ImDrawList*, const Canvas&, int, float, float, float, float, const char* text) { titles.emplace_back(text); }

static void TextWrapped(ImDrawList*, const Canvas&, int, float, float, float, float, float, float, const char*) {}

//the title is fitted at 44, the footer at 18
static void TextFit(ImDrawList*, const Canvas&, int, float, float, float size, float, float, const char* text)
{
	if (size > 40) titles.emplace_back(text);
	else footer = text;
}

static void Cursor(ImDrawList*, float, float, float) {}

namespace NativeUI {
	struct Mouse {
		float x, y;
		bool down, click;
	};

	void BeginFrame(float, Mouse, bool) {}

	void Button(ImDrawList*, const Canvas&, float, float, float, float, const char* label, bool, bool) { buttons.emplace_back(label); }
}

namespace FeatureGuides {
	struct Card {
		const char* title;
		const char* text;
	};
	static bool showing, read, postponed;
	const Card* Open(bool, bool)
	{
		static Card card{"WINGSUIT", "Jump from a ledge."};
		showing = true;
		return &card;
	}
	bool Active() { return showing; }
	void Dismiss(bool ack, bool later)
	{
		if (!showing) return;
		showing = false;
		read = ack;
		postponed = later;
	}
}

namespace HorseIntroduction {
	enum class Reason {
		Acknowledged,
		Postponed,
		Interrupted
	};

	bool Active() { return active; }

	const char* Open() { return active ? "Steering explanation" : nullptr; }

	void Dismiss(Reason reason)
	{
		if (active && reason == Reason::Acknowledged) acknowledged = true;
		if (active && reason == Reason::Postponed) horsePostponed = true;
		active = false;
	}
}

namespace Thunderdome {
	static bool arena = false, showing = false, welcomed = false, put_off = false;

	const char* OpenWelcome(bool)
	{
		if (!arena) return nullptr;
		showing = true;
		return "Welcome text";
	}

	bool WelcomeActive() { return showing && arena; }

	void WelcomeEnded(bool acknowledged, bool postponed)
	{
		if (!showing) return;
		showing = false;
		welcomed |= acknowledged;
		put_off |= postponed;
	}
}

namespace Hints {
	void MenuLabel(char (&out)[48], bool pad) { std::snprintf(out, sizeof(out), "%s", pad ? "L3 + R3" : "F8"); }

	void Choose(bool value) { chosen = value; }

	void PostponeChoice() { ++postponed; }
}

namespace PadOwnership {
	void SetClaimed(bool value) { claimed = value; }
}

namespace HordeChallenge {
	enum class Action {
		None,
		Start
	};
	static unsigned queued = 0;
	void Queue(Action action) { queued += action == Action::Start; }
}

static bool s_raceAfterChoice = false, s_hordeAfterChoice = false, s_raceStartPending = false;

#include "../drivables/MountNoun.h"
namespace MountNoun = Drivables::MountNoun;
static unsigned GetPlayerVehicle() { return 1; }
static const char* noun = "horse";
static const char* MountNounOf(unsigned ride)
{
	assert(ride == 1);
	return noun;
}
#include "Choice.inc"

static OSInputGlobals input;

static void Reset(bool horse, bool welcome = false)
{
	active = horse;
	Thunderdome::arena = welcome;
	Thunderdome::showing = Thunderdome::welcomed = Thunderdome::put_off = false;
	acknowledged = back = consumed = horsePostponed = s_blockPadRelease = padBack = false;
	chosen = -1;
	postponed = 0;
	s_notice = {};
	if (horse || welcome) OpenNotice();
	s_choiceOpen = s_open = s_renderQueued = claimed = true;
	s_choiceVehicle = s_choiceArmed = false;
	s_choiceSelected = 0;
	s_nav.horizontal = 0;
	s_pad = previousPad = {};
	std::memset(s_keys, 0, sizeof(s_keys));
	std::memset(previousKeys, 0, sizeof(previousKeys));
	std::memset(s_mouseDown, 0, sizeof(s_mouseDown));
	std::memset(s_mousePressed, 0, sizeof(s_mousePressed));
	s_mouseX = s_mouseY = s_choiceMouseX = s_choiceMouseY = 0;
	input.keyBinds[5] = 44;
	titles.clear();
	buttons.clear();
	DrawChoice(nullptr, {1600, 1000});
}

static void Frame(bool toggle = false)
{
	UpdateChoiceInput(&input, toggle);
	std::memcpy(previousKeys, s_keys, sizeof(s_keys));
	previousPad = s_pad;
	s_mousePressed[0] = false;
}

int main()
{
	noun = "brahmin";
	Reset(true);
	assert(titles[0] == "BRAHMIN STEERING");
	noun = "horse";
	Reset(true);
	assert(titles[0] == "HORSE STEERING" && buttons == std::vector<std::string>{"CONTINUE"});
	assert(footer.find("F8") != std::string::npos && footer.find("Esc shows this again next ride") != std::string::npos
		&& footer.find("F10") == std::string::npos);
	assert(panelHeight > 340);
	s_nav.horizontal = 1;
	Frame();
	assert(s_choiceSelected == 0 && s_open);
	for (unsigned key : {kKeyEnter, 44u}) {
		Reset(true);
		s_keys[key] = previousKeys[key] = 1;
		Frame();
		s_keys[key] = 0;
		Frame();
		assert(s_open && !acknowledged);
		s_keys[key] = 1;
		Frame();
		assert(s_open && !acknowledged);
		s_keys[key] = 0;
		Frame();
		assert(!s_open && acknowledged && !claimed && chosen == -1 && postponed == 0);
	}
	Reset(true);
	s_pad.wButtons = previousPad.wButtons = kXboxMask_BUTTON_A;
	Frame();
	s_pad.wButtons = 0;
	Frame();
	assert(s_open && !acknowledged);
	s_pad.wButtons = kXboxMask_BUTTON_A;
	Frame();
	assert(s_open);
	s_pad.wButtons = 0;
	Frame();
	assert(acknowledged && !s_open && chosen == -1);
	Reset(true);
	s_mouseX = s_choiceButtons[0].x + 5;
	s_mouseY = s_choiceButtons[0].y + 5;
	s_mouseDown[0] = s_mousePressed[0] = true;
	Frame();
	assert(s_open);
	s_mouseDown[0] = false;
	Frame();
	assert(acknowledged && !s_open);
	for (bool toggle : {false, true}) {
		Reset(true);
		back = !toggle;
		Frame(toggle);
		assert(!s_open && !acknowledged && horsePostponed && consumed && !postponed && chosen == -1 && !claimed);
	}
	//a held pad back keeps the pad until its release, so the press never reaches the game
	Reset(true);
	back = padBack = true;
	Frame();
	assert(!s_open && horsePostponed && consumed && claimed);
	Reset(true);
	active = false;
	s_keys[kKeyEnter] = 1;
	Frame();
	assert(s_open && !acknowledged);
	s_keys[kKeyEnter] = 0;
	Frame();
	assert(!s_open && !acknowledged && !horsePostponed && chosen == -1 && !claimed);
	for (int selection : {0, 1}) {
		Reset(false);
		assert(titles[0] == "TIPS AS YOU GO?" && panelHeight == 340);
		assert((buttons == std::vector<std::string>{"SHOW ME TIPS", "NO TIPS"}));
		s_nav.horizontal = selection ? 1 : -1;
		s_keys[kKeyEnter] = 1;
		Frame();
		assert(s_open && chosen == -1);
		s_keys[kKeyEnter] = 0;
		Frame();
		assert(!s_open && chosen == !selection && !acknowledged);
	}
	Reset(false);
	s_choiceVehicle = true;
	titles.clear();
	DrawChoice(nullptr, {1600, 1000});
	assert(titles[0] == "DRIVABLES: SHOW TIPS?");
	back = true;
	Frame();
	assert(postponed == 1 && chosen == -1 && !s_open);
	Reset(false);
	FeatureNotice(false);
	titles.clear();
	DrawChoice(nullptr, {1600, 1000});
	assert(titles[0] == "WINGSUIT" && panelHeight == 540 && footer.find("Guides") != std::string::npos);
	s_keys[kKeyEnter] = 1;
	Frame();
	assert(!FeatureGuides::read && s_open);
	s_keys[kKeyEnter] = 0;
	Frame();
	assert(!s_open && FeatureGuides::read);
	Reset(false);
	FeatureNotice(true);
	back = true;
	Frame();
	assert(s_open && !s_choiceOpen && claimed && FeatureGuides::postponed);
	//the arena's welcome is the same card with its own words, remembered only when it is acknowledged
	Reset(false, true);
	assert(titles[0] == "WELCOME TO THE THUNDERDOME" && buttons == std::vector<std::string>{"CONTINUE"} && panelHeight > 340);
	assert(footer.find("next visit") != std::string::npos);
	s_keys[kKeyEnter] = 1;
	Frame();
	s_keys[kKeyEnter] = 0;
	Frame();
	assert(!s_open && Thunderdome::welcomed && !Thunderdome::put_off && !acknowledged && chosen == -1);
	Reset(false, true);
	back = true;
	Frame();
	assert(!s_open && !Thunderdome::welcomed && Thunderdome::put_off && !postponed);
	//leaving the arena while it is up closes it unremembered
	Reset(false, true);
	Thunderdome::arena = false;
	s_keys[kKeyEnter] = 1;
	Frame();
	s_keys[kKeyEnter] = 0;
	Frame();
	assert(!s_open && !Thunderdome::welcomed && !Thunderdome::put_off);
	//a steering guide due at the same moment goes first
	Reset(true, true);
	assert(titles[0] == "HORSE STEERING" && !Thunderdome::showing);
	std::puts("PASS original tips choices, single guide button, fresh input, release, cancellation and invalidation");
}
