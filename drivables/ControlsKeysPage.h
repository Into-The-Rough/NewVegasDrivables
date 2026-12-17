#pragma once

#include "RideKeyBindings.h"
#include "NativeUI.h"
#include "RideControls.h"

namespace Drivables::ControlsKeysPage {
	using RideKeyBindings::ActionFor;

	inline bool HasPadCell(RideControls::Action action)
	{
		return !RideControls::IsMove(action) && !RideControls::IsTrim(action);
	}

	inline const char* MovePadLabel(RideControls::Ride ride, RideControls::Action action)
	{
		using namespace RideControls;
		bool triggers = TriggersDrive(ride);
		switch (action) {
			case Action::MoveForward: return triggers ? "RT / DRIVE" : "LEFT STICK UP / DRIVE";
			case Action::MoveBack: return triggers ? "LT / DRIVE" : "LEFT STICK DOWN / DRIVE";
			case Action::MoveLeft: return "LEFT STICK LEFT / DRIVE";
			case Action::MoveRight: return "LEFT STICK RIGHT / DRIVE";
			case Action::AirLeanForward: return "LEFT STICK UP / LEAN";
			case Action::AirLeanBack: return "LEFT STICK DOWN / LEAN";
			default: return "RIDE MOVEMENT";
		}
	}

	inline unsigned Rows(RideControls::Ride ride, RideControls::PadRow* rows, unsigned capacity)
	{
		unsigned count = RideControls::PadRows(ride, rows, capacity);
		auto layout = RideControls::DefaultLayout(ride, RideControls::Mode::Riding);
		for (unsigned i = 0; i < RideControls::kActionCount && count < capacity; ++i) {
			auto action = static_cast<RideControls::Action>(i);
			if (layout.present[i] && !HasPadCell(action)) rows[count++] = {action, {}, 0, false};
		}
		return count;
	}

	enum class Cell {
		None,
		Action,
		Keyboard,
		Pad
	};

	inline Cell DrawRow(ImDrawList* draw, const MenuDraw::Canvas& canvas, float x, float y, float right,
		RideControls::Ride ride, const RideControls::PadRow& entry, const char* keyboard, bool selected, bool focused, bool capturing, const char* chord = nullptr)
	{
		using namespace NativeUI;
		const float keyX = x + 340;
		const float padX = right - 330;
		auto row = canvas.Box(x, y - 6, right - x, 34);
		auto key = canvas.Box(keyX, y - 6, padX - keyX, 34);
		auto pad = canvas.Box(padX, y - 6, right - padX, 34);
		if (selected) Highlight(draw, canvas, x, y - 6, right - x, 34, focused);
		if (Hovered(key)) MenuDraw::Filled(draw, key, Hud(0.09f));
		else if (Hovered(pad)) MenuDraw::Filled(draw, pad, Hud(0.09f));
		const char* action = RideControls::ActionLabel(ride, entry.action);
		TextFit(draw, canvas, GameFonts::kLarge, x + 12, y, 22, keyX - x - 24, Hud(selected ? 1.0f : 0.7f), action);
		TextFit(draw, canvas, GameFonts::kLarge, keyX + 12, y, 20, padX - keyX - 24, Hud(0.9f), keyboard);
		char button[96];
		if (!HasPadCell(entry.action))
			strcpy_s(button, RideControls::IsTrim(entry.action) ? "KEYBOARD ONLY" : MovePadLabel(ride, entry.action));
		else if (chord) strcpy_s(button, chord);
		else if (capturing) strcpy_s(button, "PRESS A PAD BUTTON");
		else if (entry.binding.source == RideControls::Source::Control)
			sprintf_s(button, "%s / %s", RideControls::PadButtonLabel(entry.code), RideControls::ControlLabel(entry.binding.code));
		else strcpy_s(button, RideControls::PadButtonLabel(entry.code));
		TextFit(draw, canvas, GameFonts::kLarge, padX + 12, y, 20, right - padX - 24, Hud(entry.custom || capturing ? 1.0f : 0.8f), button);
		if (Clicked(key)) return Cell::Keyboard;
		if (Clicked(pad)) return Cell::Pad;
		return Clicked(row) ? Cell::Action : Cell::None;
	}
}
