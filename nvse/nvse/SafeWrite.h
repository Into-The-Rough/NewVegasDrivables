#pragma once

void __stdcall SafeWrite8(UInt32 addr, UInt32 data);
void __stdcall SafeWrite16(UInt32 addr, UInt32 data);
void __stdcall SafeWrite32(UInt32 addr, UInt32 data);
void __stdcall SafeWriteBuf(UInt32 addr, void * data, UInt32 len);

// 5 bytes
void __stdcall WriteRelJump(UInt32 jumpSrc, UInt32 jumpTgt);
void __stdcall WriteRelCall(UInt32 jumpSrc, UInt32 jumpTgt);

class CallDetour
{
	UInt32 overwrittenAddr = 0;

public:
	bool ReplaceCall(UInt32 jumpSrc, UInt32 jumpTgt)
	{
		if (*(UInt8*)jumpSrc != 0xE8) return false;
		overwrittenAddr = jumpSrc + 5 + *(SInt32*)(jumpSrc + 1);
		::WriteRelCall(jumpSrc, jumpTgt);
		return true;
	}

	UInt32 GetOverwrittenAddr() const { return overwrittenAddr; }
};

// 6 bytes
void WriteRelJnz(UInt32 jumpSrc, UInt32 jumpTgt);
void WriteRelJle(UInt32 jumpSrc, UInt32 jumpTgt);
