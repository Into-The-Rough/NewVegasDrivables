#pragma once
#include "netimmerse.h"
#include <cstddef>

namespace StripParticleData
{
	//read-only diagnostics: the sdk has no strip-history accessor. native load 0xc26410,
	//publication 0xc26120 and removal 0xc25f40 own these buffers and ring indices.
	struct Point {
		NiVector3 position;
		UInt8 opaque[0x6C-sizeof(NiVector3)];
		NiColorAlpha color;
		float size, radius;
	};
	static_assert(sizeof(Point)==0x84);
	static_assert(offsetof(Point,position)==0);
	static_assert(offsetof(Point,color)==0x6C);
	static_assert(offsetof(Point,size)==0x7C);
	static_assert(offsetof(Point,radius)==0x80);
	struct Strip {
		Point* points;
		UInt16 count, highCount;
		SInt32 unknown08[2];
		SInt32 capacity, first, next;
		float lastTime;
	};
	static_assert(sizeof(Strip)==0x20);
	static_assert(offsetof(Strip,points)==0);
	static_assert(offsetof(Strip,count)==0x04);
	static_assert(offsetof(Strip,capacity)==0x10);
	static_assert(offsetof(Strip,first)==0x14);
	static_assert(offsetof(Strip,next)==0x18);
	struct Data : NiGeometryData {
		UInt8 opaque[0x7C-sizeof(NiGeometryData)];
		Strip* strips;
		UInt16 maxPoints;
		UInt16 pad82;
		float startCap, endCap;
		UInt8 depthPrepass, pad8D[3];
	};
	static_assert(sizeof(Data)==0x90);
	static_assert(offsetof(Data,strips)==0x7C);
	static_assert(offsetof(Data,maxPoints)==0x80);
}
