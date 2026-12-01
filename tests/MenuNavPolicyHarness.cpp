//settings menu input table and focus model: every category reachable, windows keep focus on screen
#include "../drivables/MenuNavPolicy.h"

#include <cstdio>
#include <cstring>

using namespace Drivables::MenuNav;

static int failures = 0;

static void Check(bool ok, const char* name)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", name);
	if (!ok) failures++;
}

struct Input {
	uint8_t keys[256] = {}, prev[256] = {};
	Pad pad, prevPad;
	Repeat repeat;
	uint32_t now = 1000;

	Frame Step(float deadzone = kDefaultStickDeadzone)
	{
		Devices devices;
		devices.keys = keys;
		devices.prevKeys = prev;
		devices.pad = pad;
		devices.prevPad = prevPad;
		Frame frame = Read(devices, deadzone, now, repeat);
		memcpy(prev, keys, sizeof(prev));
		prevPad = pad;
		return frame;
	}
};

int main()
{
	{
		Input in;
		in.pad.buttons = kDpadDown;
		Frame f = in.Step();
		Check(f.Fired(Action::Down) && f.FromPad(Action::Down) && f.Vertical() == 1, "d-pad down fires once from the pad");
		in.now += 100;
		Check(!in.Step().Fired(Action::Down), "held d-pad waits for the repeat delay");
		in.now += kRepeatDelayMs;
		Check(in.Step().Fired(Action::Down), "held d-pad repeats after the delay");
		in.pad.buttons = 0;
		in.Step();
		in.keys[Bound(Action::Accept).key] = 0x80;
		f = in.Step();
		Check(f.Fired(Action::Accept) && !f.FromPad(Action::Accept), "space accepts from the keyboard");
		in.now += 2000;
		Check(!in.Step().Fired(Action::Accept), "accept never repeats");
	}
	{
		Input in;
		in.pad.stickY = 30000;
		Frame f = in.Step();
		Check(f.Fired(Action::Up) && f.FromPad(Action::Up), "left stick up feeds Up");
		in.pad.stickY = 0;
		in.Step();
		in.pad.stickX = -9000;
		Check(!in.Step().Fired(Action::Left), "stick inside the deadzone is ignored");
		in.pad.stickX = 0;
		in.Step();
		in.pad.stickX = -9000;
		Check(in.Step(0.2f).Fired(Action::Left), "a smaller deadzone tunable lets the same push through");
		in.pad = {};
		in.Step();
		in.pad.stickX = 26000;
		in.pad.stickY = 20000;
		f = in.Step();
		Check(f.Fired(Action::Right) && !f.Fired(Action::Up), "a diagonal fires only its dominant axis");
	}
	{
		Input in;
		in.keys[0x0F] = 0x80;
		Frame f = in.Step();
		Check(f.Fired(Action::NextPage) && !f.Fired(Action::PrevPage), "tab is next page");
		in.keys[0x0F] = 0;
		in.Step();
		in.keys[kKeyShiftL] = 0x80;
		in.keys[0x0F] = 0x80;
		f = in.Step();
		Check(f.Fired(Action::PrevPage) && !f.Fired(Action::NextPage), "shift tab is previous page");
		in = Input();
		in.pad.leftTrigger = 200;
		f = in.Step();
		Check(f.Page() == -1 && f.FromPad(Action::PrevPage), "left trigger is previous page");
		in.pad.leftTrigger = 0;
		in.pad.buttons = kButtonRB;
		Check(in.Step().Zone() == 1, "right bumper is next category");
	}
	{
		Check(KeepVisible(0, 20, 17, 27) == 4, "window scrolls down to the focused entry");
		Check(KeepVisible(10, 3, 17, 27) == 3, "window scrolls up to the focused entry");
		Check(KeepVisible(9, 26, 17, 27) == 10 && KeepVisible(30, 26, 17, 27) == 10, "window never runs past the end");
		Check(KeepVisible(5, 2, 17, 8) == 0, "a short list never scrolls");
		bool onScreen = true;
		uint32_t first = 0;
		for (uint32_t focus = 0; focus < 27; focus++) {
			first = KeepVisible(first, focus, 17, 27);
			onScreen &= focus >= first && focus < first + 17;
		}
		for (uint32_t focus = 27; focus-- > 0;) {
			first = KeepVisible(first, focus, 17, 27);
			onScreen &= focus >= first && focus < first + 17;
		}
		Check(onScreen, "every one of 27 categories stays inside a 17 entry window");
	}
	//the 27 settings categories and their row counts
	const uint32_t counts[27] = {5, 5, 5, 5, 5, 5, 5, 4, 5, 5, 5, 5, 5, 1, 5, 1, 5, 3, 3, 2, 1, 5, 4, 1, 4, 5, 3};
	Shape settings;
	settings.list = true;
	settings.categories = 27;
	settings.rows = counts;
	settings.adjustable = true;
	settings.prompts = 4;
	{
		Focus focus;
		bool seen[27] = {};
		seen[0] = true;
		unsigned steps = 0;
		while (focus.zone == Zone::Rows && steps < 200) {
			Navigate(focus, settings, Action::Down);
			if (focus.zone == Zone::Rows) seen[focus.category] = true;
			steps++;
		}
		bool all = true;
		for (bool s : seen) all &= s;
		Check(all, "down alone walks every row of every category");
		Check(focus.zone == Zone::Prompts && steps == 107, "down past the last row of the last category lands on the prompts");
		Check(Navigate(focus, settings, Action::Down).effect == Effect::None && focus.zone == Zone::Prompts, "the prompts never wrap back to the top");
		Navigate(focus, settings, Action::Up);
		Check(focus.zone == Zone::Rows && focus.category == 26 && focus.row == 2, "up from the prompts returns to the last row");
		focus.category = 8;
		focus.row = 0;
		Navigate(focus, settings, Action::Up);
		Check(focus.category == 7 && focus.row == 3, "up past the first row continues into the previous category");
		focus.category = 0;
		focus.row = 0;
		Check(Navigate(focus, settings, Action::Up).effect == Effect::None && focus.category == 0 && focus.zone == Zone::Rows,
			"up at the very top stays put without tabs");
	}
	{
		Focus focus;
		Result r = Navigate(focus, settings, Action::Right);
		Check(r.effect == Effect::Adjust && r.direction == 1, "right adjusts an adjustable row");
		Shape keyRow = settings;
		keyRow.adjustable = false;
		Navigate(focus, keyRow, Action::Left);
		Check(focus.zone == Zone::List, "left on a key row crosses to the category list");
		for (int i = 0; i < 40; i++) Navigate(focus, keyRow, Action::Down);
		Check(focus.zone == Zone::List && focus.category == 26 && focus.row == 0, "d-pad walks the list to MACHINERY and stops there");
		Navigate(focus, keyRow, Action::Right);
		Check(focus.zone == Zone::Rows && focus.category == 26, "right enters the rows of the chosen category");
		Navigate(focus, keyRow, Action::Left);
		Navigate(focus, keyRow, Action::Accept);
		Check(focus.zone == Zone::Rows, "accept on the list enters the rows");
		Check(Navigate(focus, keyRow, Action::Accept).effect == Effect::Activate, "accept on a row activates it");
		Navigate(focus, keyRow, Action::NextZone);
		Check(focus.category == 0 && focus.row == 0 && focus.zone == Zone::Rows, "the bumper shortcut wraps the category");
		Navigate(focus, keyRow, Action::PrevZone);
		Check(focus.category == 26, "the bumper shortcut wraps backwards");
	}
	{
		Focus focus;
		focus.zone = Zone::Prompts;
		Navigate(focus, settings, Action::Right);
		Navigate(focus, settings, Action::Right);
		Navigate(focus, settings, Action::Right);
		Navigate(focus, settings, Action::Right);
		Check(focus.prompt == 3, "left and right walk the prompts and stop at the end");
		Check(Navigate(focus, settings, Action::Accept).effect == Effect::Prompt, "accept on a prompt presses it");
	}
	{
		const uint32_t tuning[7] = {5, 5, 5, 5, 5, 5, 5};
		Shape tabs;
		tabs.categoryTabs = true;
		tabs.categories = 7;
		tabs.rows = tuning;
		tabs.adjustable = true;
		tabs.prompts = 4;
		Focus focus;
		Navigate(focus, tabs, Action::Up);
		Check(focus.zone == Zone::Tabs, "up from the top row reaches the category tabs");
		Navigate(focus, tabs, Action::Right);
		Navigate(focus, tabs, Action::Right);
		Check(focus.category == 2 && focus.zone == Zone::Tabs, "left and right on the tabs change category");
		Navigate(focus, tabs, Action::Down);
		Check(focus.zone == Zone::Rows && focus.row == 0, "down from the tabs enters the rows");
	}
	{
		const uint32_t rides[4] = {12, 0, 8, 3};
		Shape controls;
		controls.tabs = 3;
		controls.list = true;
		controls.categories = 4;
		controls.rows = rides;
		controls.prompts = 4;
		Focus focus;
		focus.row = 11;
		Navigate(focus, controls, Action::Down);
		Check(focus.category == 2 && focus.row == 0, "down skips a ride with no rows");
		Navigate(focus, controls, Action::Right);
		Check(focus.zone == Zone::Rows, "right with no adjustable row stays on the rows");
		Navigate(focus, controls, Action::Left);
		Navigate(focus, controls, Action::Up);
		Check(focus.zone == Zone::List && focus.category == 1, "the ride list moves with up and down");
		Navigate(focus, controls, Action::Right);
		Check(focus.zone == Zone::List, "an empty ride keeps focus on the list");
		focus = Focus();
		Navigate(focus, controls, Action::Up);
		Navigate(focus, controls, Action::Right);
		Navigate(focus, controls, Action::Right);
		Navigate(focus, controls, Action::Right);
		Check(focus.zone == Zone::Tabs && focus.tab == 2, "up from the first row reaches the view tabs");
	}
	{
		Focus focus;
		focus.zone = Zone::List;
		focus.category = 40;
		focus.row = 9;
		Shape small;
		small.categories = 3;
		const uint32_t rows[3] = {2, 2, 2};
		small.rows = rows;
		Normalise(focus, small);
		Check(focus.zone == Zone::Rows && focus.category == 2 && focus.row == 1, "a stale focus is pulled back onto the shape");
	}
	printf("%s\n", failures ? "MENU NAV FAIL" : "MENU NAV PASS");
	return failures ? 1 : 0;
}
