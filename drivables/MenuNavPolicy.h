#pragma once

#include <cstdint>

//the settings menu's one input table and focus model, keyboard and pad alike
namespace Drivables::MenuNav {
	enum class Action : uint8_t {
		Up,
		Down,
		Left,
		Right,
		Accept,
		Back,
		PrevZone,
		NextZone,
		PrevPage,
		NextPage,
		Count
	};
	constexpr unsigned kActionCount = (unsigned)Action::Count;

	enum class Shift : uint8_t {
		Any,
		Without,
		With
	};
	enum class Trigger : uint8_t {
		None,
		Left,
		Right
	};
	enum class Stick : uint8_t {
		None,
		Up,
		Down,
		Left,
		Right
	};

	struct Binding {
		uint8_t key;
		Shift shift;
		const char* keyName;
		uint16_t button;
		Trigger trigger;
		const char* glyph;
		const char* padName;
		Stick stick;
		bool repeats;
	};

	//xinput wButtons bits
	constexpr uint16_t kDpadUp = 0x0001, kDpadDown = 0x0002, kDpadLeft = 0x0004, kDpadRight = 0x0008;
	constexpr uint16_t kButtonLB = 0x0100, kButtonRB = 0x0200, kButtonA = 0x1000, kButtonB = 0x2000;
	constexpr uint8_t kKeyShiftL = 0x2A, kKeyShiftR = 0x36;
	constexpr uint8_t kTriggerPress = 128;
	constexpr uint32_t kRepeatDelayMs = 380, kRepeatRateMs = 55;
	constexpr float kDefaultStickDeadzone = 0.37f;

	constexpr Binding kBindings[kActionCount] = {
		{0xC8, Shift::Any, "UP", kDpadUp, Trigger::None, nullptr, "UP", Stick::Up, true},
		{0xD0, Shift::Any, "DOWN", kDpadDown, Trigger::None, nullptr, "DOWN", Stick::Down, true},
		{0xCB, Shift::Any, "LEFT", kDpadLeft, Trigger::None, nullptr, "LEFT", Stick::Left, true},
		{0xCD, Shift::Any, "RIGHT", kDpadRight, Trigger::None, nullptr, "RIGHT", Stick::Right, true},
		{0x39, Shift::Any, "SPACE", kButtonA, Trigger::None, "a", "A", Stick::None, false},
		{0x01, Shift::Any, "ESC", kButtonB, Trigger::None, "b", "B", Stick::None, false},
		{0x10, Shift::Any, "Q", kButtonLB, Trigger::None, "lb", "LB", Stick::None, false},
		{0x12, Shift::Any, "E", kButtonRB, Trigger::None, "rb", "RB", Stick::None, false},
		{0x0F, Shift::With, "SHIFT TAB", 0, Trigger::Left, "lt", "LT", Stick::None, false},
		{0x0F, Shift::Without, "TAB", 0, Trigger::Right, "rt", "RT", Stick::None, false},
	};

	constexpr const Binding& Bound(Action action) { return kBindings[(unsigned)action]; }

	struct Pad {
		uint16_t buttons = 0;
		uint8_t leftTrigger = 0, rightTrigger = 0;
		int16_t stickX = 0, stickY = 0;
	};

	struct Devices {
		const uint8_t* keys = nullptr;
		const uint8_t* prevKeys = nullptr;
		Pad pad, prevPad;
	};

	struct Repeat {
		uint32_t at[kActionCount] = {};
	};

	struct Frame {
		bool fired[kActionCount] = {};
		bool pad[kActionCount] = {};

		bool Fired(Action action) const { return fired[(unsigned)action]; }

		bool FromPad(Action action) const { return pad[(unsigned)action]; }

		int Axis(Action negative, Action positive) const { return (int)Fired(positive) - (int)Fired(negative); }

		int Vertical() const { return Axis(Action::Up, Action::Down); }

		int Horizontal() const { return Axis(Action::Left, Action::Right); }

		int Zone() const { return Axis(Action::PrevZone, Action::NextZone); }

		int Page() const { return Axis(Action::PrevPage, Action::NextPage); }
	};

	//the dominant stick axis past the deadzone, so a diagonal never fires two directions
	inline bool StickHeld(const Pad& pad, Stick stick, float deadzone)
	{
		if (stick == Stick::None) return false;
		float x = pad.stickX / 32767.0f, y = pad.stickY / 32767.0f;
		float ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
		bool vertical = ay >= ax;
		if ((vertical ? ay : ax) <= deadzone) return false;
		switch (stick) {
			case Stick::Up: return vertical && y > 0;
			case Stick::Down: return vertical && y < 0;
			case Stick::Left: return !vertical && x < 0;
			case Stick::Right: return !vertical && x > 0;
			default: return false;
		}
	}

	inline bool StickActive(const Pad& pad, float deadzone)
	{
		return StickHeld(pad, Stick::Up, deadzone) || StickHeld(pad, Stick::Down, deadzone)
			|| StickHeld(pad, Stick::Left, deadzone) || StickHeld(pad, Stick::Right, deadzone);
	}

	inline bool ShiftMatches(const uint8_t* keys, Shift shift)
	{
		if (shift == Shift::Any) return true;
		bool held = keys[kKeyShiftL] || keys[kKeyShiftR];
		return shift == Shift::With ? held : !held;
	}

	inline bool PadHeld(const Pad& pad, const Binding& binding, float deadzone)
	{
		if (binding.button && (pad.buttons & binding.button)) return true;
		if (binding.trigger == Trigger::Left && pad.leftTrigger > kTriggerPress) return true;
		if (binding.trigger == Trigger::Right && pad.rightTrigger > kTriggerPress) return true;
		return StickHeld(pad, binding.stick, deadzone);
	}

	//presses with auto-repeat on the repeating actions, the modifier is judged when the key goes down
	inline Frame Read(const Devices& in, float deadzone, uint32_t now, Repeat& repeat)
	{
		Frame frame;
		for (unsigned i = 0; i < kActionCount; i++) {
			const Binding& binding = kBindings[i];
			bool shift = ShiftMatches(in.keys, binding.shift);
			bool keyHeld = in.keys[binding.key] && shift;
			bool keyPress = keyHeld && !in.prevKeys[binding.key];
			bool padHeld = PadHeld(in.pad, binding, deadzone);
			bool padPress = padHeld && !PadHeld(in.prevPad, binding, deadzone);
			bool fired = keyPress || padPress;
			if (fired) repeat.at[i] = binding.repeats ? now + kRepeatDelayMs : 0;
			else if (!keyHeld && !padHeld) repeat.at[i] = 0;
			else if (repeat.at[i] && (int32_t)(now - repeat.at[i]) >= 0) {
				repeat.at[i] = now + kRepeatRateMs;
				fired = true;
			}
			frame.fired[i] = fired;
			frame.pad[i] = fired && (padPress || (!keyPress && padHeld && !keyHeld));
		}
		return frame;
	}

	//first visible entry of a window over count entries that keeps focused on screen
	inline uint32_t KeepVisible(uint32_t first, uint32_t focused, uint32_t visible, uint32_t count)
	{
		if (!visible || count <= visible) return 0;
		if (focused < first) first = focused;
		else if (focused >= first + visible) first = focused - visible + 1;
		uint32_t last = count - visible;
		return first > last ? last : first;
	}

	enum class Zone : uint8_t {
		Tabs,
		List,
		Rows,
		Prompts
	};

	struct Focus {
		Zone zone = Zone::Rows;
		uint32_t tab = 0, category = 0, row = 0, prompt = 0;
	};

	struct Shape {
		uint32_t tabs = 0;
		bool categoryTabs = false;
		bool list = false;
		uint32_t categories = 1;
		const uint32_t* rows = nullptr;
		bool adjustable = false;
		uint32_t prompts = 0;
	};

	enum class Effect : uint8_t {
		None,
		Moved,
		Adjust,
		Activate,
		Prompt
	};

	struct Result {
		Effect effect = Effect::None;
		int direction = 0;
	};

	inline uint32_t RowsIn(const Shape& shape, uint32_t category)
	{
		return shape.rows && category < shape.categories ? shape.rows[category] : 0;
	}

	inline bool HasTabs(const Shape& shape)
	{
		return shape.tabs > 1 || (shape.categoryTabs && shape.categories > 1);
	}

	//one row on, past the end of a category into the next one that has rows, never wrapping
	inline bool StepRows(uint32_t& category, uint32_t& row, int direction, const Shape& shape)
	{
		if (direction > 0) {
			if (row + 1 < RowsIn(shape, category)) {
				row++;
				return true;
			}
			for (uint32_t next = category + 1; next < shape.categories; next++)
				if (RowsIn(shape, next)) {
					category = next;
					row = 0;
					return true;
				}
			return false;
		}
		if (direction < 0) {
			if (row > 0 && RowsIn(shape, category)) {
				row--;
				return true;
			}
			for (uint32_t next = category; next-- > 0;)
				if (RowsIn(shape, next)) {
					category = next;
					row = RowsIn(shape, next) - 1;
					return true;
				}
		}
		return false;
	}

	//pulls a focus left over from another shape back onto something that exists
	inline void Normalise(Focus& focus, const Shape& shape)
	{
		if (focus.category >= shape.categories) focus.category = shape.categories ? shape.categories - 1 : 0;
		uint32_t rows = RowsIn(shape, focus.category);
		if (focus.row >= rows) focus.row = rows ? rows - 1 : 0;
		if (focus.tab >= shape.tabs) focus.tab = shape.tabs ? shape.tabs - 1 : 0;
		if (focus.prompt >= shape.prompts) focus.prompt = shape.prompts ? shape.prompts - 1 : 0;
		if ((focus.zone == Zone::List && !shape.list) || (focus.zone == Zone::Tabs && !HasTabs(shape))
			|| (focus.zone == Zone::Prompts && !shape.prompts))
			focus.zone = Zone::Rows;
	}

	inline uint32_t Clamped(uint32_t value, int direction, uint32_t count)
	{
		if (direction < 0) return value ? value - 1 : 0;
		return value + 1 < count ? value + 1 : value;
	}

	//left and right adjust a row that takes them, otherwise they cross to the neighbouring zone
	inline Result Navigate(Focus& focus, const Shape& shape, Action action)
	{
		Normalise(focus, shape);
		const Focus before = focus;
		Result result;
		uint32_t rows = RowsIn(shape, focus.category);
		switch (action) {
			case Action::Up:
				if (focus.zone == Zone::Rows) {
					if (!StepRows(focus.category, focus.row, -1, shape) && HasTabs(shape)) focus.zone = Zone::Tabs;
				} else if (focus.zone == Zone::List) {
					focus.category = Clamped(focus.category, -1, shape.categories);
					if (focus.category != before.category) focus.row = 0;
				} else if (focus.zone == Zone::Prompts) focus.zone = rows ? Zone::Rows : HasTabs(shape) ? Zone::Tabs
																										: Zone::Prompts;
				break;
			case Action::Down:
				if (focus.zone == Zone::Tabs) focus.zone = rows ? Zone::Rows : shape.prompts ? Zone::Prompts
																							 : Zone::Tabs;
				else if (focus.zone == Zone::Rows) {
					if (!StepRows(focus.category, focus.row, 1, shape) && shape.prompts) focus.zone = Zone::Prompts;
				} else if (focus.zone == Zone::List) {
					focus.category = Clamped(focus.category, 1, shape.categories);
					if (focus.category != before.category) focus.row = 0;
				}
				break;
			case Action::Left:
			case Action::Right: {
				int direction = action == Action::Left ? -1 : 1;
				if (focus.zone == Zone::Rows) {
					if (rows && shape.adjustable) {
						result.effect = Effect::Adjust;
						result.direction = direction;
						return result;
					}
					if (direction < 0 && shape.list) focus.zone = Zone::List;
				} else if (focus.zone == Zone::List) {
					if (direction > 0 && rows) focus.zone = Zone::Rows;
				} else if (focus.zone == Zone::Tabs) {
					if (shape.categoryTabs) {
						focus.category = Clamped(focus.category, direction, shape.categories);
						if (focus.category != before.category) focus.row = 0;
					} else focus.tab = Clamped(focus.tab, direction, shape.tabs);
				} else focus.prompt = Clamped(focus.prompt, direction, shape.prompts);
				break;
			}
			case Action::Accept:
				if (focus.zone == Zone::Rows) {
					result.effect = rows ? Effect::Activate : Effect::None;
					return result;
				}
				if (focus.zone == Zone::Prompts) {
					result.effect = Effect::Prompt;
					return result;
				}
				if (rows) focus.zone = Zone::Rows;
				break;
			case Action::PrevZone:
			case Action::NextZone:
				if (shape.categories > 1) {
					int direction = action == Action::PrevZone ? -1 : 1;
					focus.category = (focus.category + shape.categories + direction) % shape.categories;
					focus.row = 0;
					if (focus.zone == Zone::Rows && !RowsIn(shape, focus.category) && shape.list) focus.zone = Zone::List;
				}
				break;
			default:
				break;
		}
		bool moved = focus.zone != before.zone || focus.tab != before.tab || focus.category != before.category
			|| focus.row != before.row || focus.prompt != before.prompt;
		result.effect = moved ? Effect::Moved : Effect::None;
		return result;
	}
}
