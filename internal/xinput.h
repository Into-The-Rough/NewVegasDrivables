#pragma once

struct alignas(16) XINPUT_GAMEPAD_EX
{
	UInt32		eventCount;		// 00
	UInt16		wButtons;		// 04
	UInt8		bLeftTrigger;	// 06
	UInt8		bRightTrigger;	// 07
	SInt16		sThumbLX;		// 08
	SInt16		sThumbLY;		// 0A
	SInt16		sThumbRX;		// 0C
	SInt16		sThumbRY;		// 0E
};
static_assert(sizeof(XINPUT_GAMEPAD_EX) == 0x10);
static_assert(offsetof(XINPUT_GAMEPAD_EX, wButtons) == 0x04);
static_assert(offsetof(XINPUT_GAMEPAD_EX, bLeftTrigger) == 0x06);
static_assert(offsetof(XINPUT_GAMEPAD_EX, bRightTrigger) == 0x07);
static_assert(offsetof(XINPUT_GAMEPAD_EX, sThumbLX) == 0x08);
static_assert(offsetof(XINPUT_GAMEPAD_EX, sThumbLY) == 0x0A);
static_assert(offsetof(XINPUT_GAMEPAD_EX, sThumbRX) == 0x0C);
static_assert(offsetof(XINPUT_GAMEPAD_EX, sThumbRY) == 0x0E);
extern XINPUT_GAMEPAD_EX s_gamePad;

extern bool s_controllerReady;

typedef UInt32 (__stdcall *_XInputGetStateEx)(UInt32, XINPUT_GAMEPAD_EX*);
extern _XInputGetStateEx XInputGetStateEx;

extern int s_deadZoneLS, s_deadZoneRS;
extern double s_deadZoneLSg, s_deadZoneRSg, s_deadZoneLSd, s_deadZoneRSd;

struct XInputStateMods
{
	UInt16		buttonSkip;		// 00
	UInt16		buttonHold;		// 02
	UInt16		buttonTap;		// 04
	UInt8		triggerMods;	// 06
	UInt8		stickSkip;		// 07
};
extern XInputStateMods s_XIStateMods;

UInt32 __stdcall Hook_XInputGetState(UInt32 index, XINPUT_GAMEPAD_EX *currState);

bool HookXInput();

bool __fastcall GetXIControlPressed(XINPUT_GAMEPAD_EX *xiState, UInt32 ctrlID);

bool __fastcall GetXIControlDisabled(UInt32 ctrlID);

void __fastcall SetXIControlDisabled(UInt32 ctrlID, bool bDisable);

void __fastcall SetXIControlHeld(UInt32 ctrlID, bool bHold);

bool __fastcall TapXIControl(UInt32 ctrlID);
