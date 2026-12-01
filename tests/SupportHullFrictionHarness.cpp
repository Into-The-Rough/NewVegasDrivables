#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <fstream>
#include <vector>
#include <thread>
#include <atomic>
#include <initializer_list>

using UInt8 = std::uint8_t;
using UInt32 = std::uint32_t;
struct hkpMotion {
	enum { kMotionType_FixedRigid = 5 };
	UInt8 prefix[8], type, pad[0x137];
};
class hkpRigidBody {
public:
	UInt8 prefix[8];
	void* pWorld;
	UInt8 pad[0xD4];
	hkpMotion motion;
};
static_assert(offsetof(hkpRigidBody, motion) == 0xE0 && offsetof(hkpRigidBody, pWorld) == 8);
void Log(const char*, ...) {}
void __stdcall WriteRelJump(UInt32 address, UInt32 target) {
	*reinterpret_cast<UInt8*>(address) = 0xE9;
	*reinterpret_cast<UInt32*>(address + 1) = target - address - 5;
	FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(address), 5);
}
#define SUPPORT_HULL_FRICTION_TEST
#include "drivables/SupportHullFriction.cpp"

using namespace Drivables::SupportHullFriction;
using namespace Drivables::SupportImpulseDiagnostics::Layout;
constexpr UInt32 bodyA = 0x20000000, bodyB = 0x20001000, query = 0x20003000;
constexpr UInt32 atom = 0x20004000, instance = 0x20005000, accA = 0x20007000;
constexpr UInt32 accB = accA + 0x80, schemas = 0x20009000, output = 0x2000A000;
constexpr UInt32 solver = 0x20010000, results = 0x20012000, data = 0x20015000;
static const UInt32 sites[] = {0xD8D170, 0xD8E18C, 0xD8DEAA};
static const unsigned sizes[] = {8,6,6};
static UInt8 originals[3][8];

template<class T> static void Put(UInt32 address, T value) { std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(value)); }
template<class T> static T Get(UInt32 address) { T value; std::memcpy(&value, reinterpret_cast<void*>(address), sizeof(value)); return value; }
static void V(UInt32 address, float x, float y, float z, float w) {
	float v[] = {x,y,z,w}; std::memcpy(reinterpret_cast<void*>(address), v, sizeof(v));
}

#pragma bss_seg(".fixture")
static char nativeSpace[0xF00000];
#pragma bss_seg()
static void Map(UInt32 address, unsigned size) {
	const auto first=reinterpret_cast<UInt32>(nativeSpace);
	if(address>=first && address+size<=first+sizeof(nativeSpace)) {
		DWORD old=0; assert(VirtualProtect(reinterpret_cast<void*>(address),size,PAGE_EXECUTE_READWRITE,&old)); return;
	}
	assert(VirtualAlloc(reinterpret_cast<void*>(address), size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE)
		== reinterpret_cast<void*>(address));
}
static void Patches(bool enabled) {
	const void* hooks[] = {HeaderHook, Friction2Hook, Friction3Hook};
	for (unsigned i=0; i<3; ++i) {
		std::memcpy(reinterpret_cast<void*>(sites[i]), originals[i], sizes[i]);
		if (enabled) WriteRelJump(sites[i], reinterpret_cast<UInt32>(hooks[i]));
	}
	FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
}
struct Result {
	float linear[3], angular[3], impulses[8];
	unsigned frictionType;
	float radius;
};
static Result Run(unsigned count, bool reverse, bool paired, float gap, float normalVelocity,
	unsigned iterations, float seed, bool patched, bool bound, bool fixed = true, unsigned steps = 1)
{
	std::memset(reinterpret_cast<void*>(0x20000000), 0, 0x20000);
	const UInt32 car = reverse ? bodyB : bodyA, ground = reverse ? bodyA : bodyB;
	const UInt32 carAcc = reverse ? accB : accA, groundAcc = reverse ? accA : accB;
	const float sign = reverse ? -1.0f : 1.0f;
	for (auto body : {bodyA,bodyB}) { Put(body+8, UInt32(0x20002000)); Put(body+0xAA, std::uint16_t(65535)); }
	Put(car+0xE8, UInt8(2)); Put(ground+0xE8, UInt8(fixed ? 5 : 2));
	Put(instance+0x0C, data); Put(instance+0x14, bodyA); Put(instance+0x18, bodyB);
	Put(data, UInt32(kContactDataVtbl)); Put(data+0x28, atom);
	Put(query, 1/60.0f); Put(query+0x0C, 1/60.0f); Put(query+0x18, 1.0f/(iterations*steps));
	Put(query+0x20, 60.0f); Put(query+0x24, 1.0f); Put(query+0x30, accA); Put(query+0x34, accB);
	Put(query+0x60, instance); Put(query+0x6C, UInt32(0)); Put(query+0x70, UInt32(1));
	Put(atom+4, std::uint16_t(count)); Put(atom+6, std::uint16_t(count));
	Put(atom+0x0A, UInt8(20)); Put(atom+0x12, std::uint16_t(3)); Put(atom+0x14, 1.0f);
	const UInt32 props = atom+0x30+count*0x20;
	for (unsigned i=0; i<count; ++i) {
		V(atom+0x30+i*0x20, float(i)-(count-1)/2.0f, 0, 0, 0);
		V(atom+0x40+i*0x20, 0, 0, sign, gap);
		Put(props+i*20, seed); Put(props+i*20+0x0C, UInt8(32));
		Put(props+i*20+0x0F, UInt8(paired && i%2 ? 2 : 0));
	}
	V(carAcc+0x30,.001f,.001f,.001f,1/1300.0f); V(carAcc+0x10,5,0,normalVelocity,0);
	V(carAcc+0x20,0,0,2,0); Put(groundAcc,UInt8(1)); Put(accB+0x80,UInt8(3));
	for (auto acc : {accA,accB}) for (unsigned axis=0; axis<3; ++axis)
		V(acc+0x50+axis*16,float(axis==0),float(axis==1),float(axis==2),0);
	Put(output, schemas);
	reinterpret_cast<void(__cdecl*)(UInt32,UInt32,int,UInt32)>(0xD72190)(atom,query,1,output);
	Put(solver,-1.0f); Put(solver+0x40,1.0f); Put(solver+0x114,UInt32(steps));
	Put(solver+0x118,iterations); Put(solver+0x120,1.0f);
	Bind(bound ? car : 0); Patches(patched);
	assert(reinterpret_cast<int(__cdecl*)(UInt32,UInt32,UInt32,UInt32)>(0xD8D030)(solver,schemas,accA,results)==1);
	Result result{};
	std::memcpy(result.linear,reinterpret_cast<void*>(carAcc+0x10),sizeof(result.linear));
	std::memcpy(result.angular,reinterpret_cast<void*>(carAcc+0x20),sizeof(result.angular));
	std::memcpy(result.impulses,reinterpret_cast<void*>(results),sizeof(result.impulses));
	for (UInt32 at=schemas+0x10; Get<UInt8>(at); ) {
		auto type=Get<UInt8>(at);
		if(type==0x16 || type==0x17) { result.frictionType=type; result.radius=type==0x17 ? Get<float>(at+0x88) : 1; break; }
		assert(type==0x10 || type==0x14);
		at+=type==0x14 ? 0x70 : 0x30;
	}
	for (float value : result.linear) assert(std::isfinite(value));
	for (float value : result.angular) assert(std::isfinite(value));
	for (float value : result.impulses) assert(std::isfinite(value));
	assert(Get<std::uint16_t>(bodyA+0xAA)==65535 && Get<std::uint16_t>(bodyB+0xAA)==65535);
	return result;
}
static void ScopeAndUnloading()
{
	Run(1,false,false,0,0,1,2000,true,true);
	Layout::Registers regs{};
	regs.ebp=123; regs.esi=schemas; regs.edi=results;
	Select(&regs);
	Layout::SolverLocals locals{};
	regs.esp=reinterpret_cast<UInt32>(&locals)-4;
	regs.esi=schemas+0x40; regs.edi=results+4;
	Put(results,0.0f); Put(results+4,300.0f); Put(results+8,400.0f);
	Constrain2(&regs);
	assert(locals.tangent0OrSpin==-300 && locals.tangent1==-400);
	assert(!s_context.frame);
	for (unsigned fault=0; fault<5; ++fault) {
		regs.esi=schemas; regs.edi=results; Select(&regs);
		regs.esi=schemas+0x40; regs.edi=results+4;
		locals={};
		if(fault==0) Bind(0);
		if(fault==1) ++regs.ebp;
		if(fault==2) ++regs.edi;
		if(fault==3) s_context.friction=nullptr;
		if(fault==4) Put(results, -1.0f);
		Constrain2(&regs);
		assert(!locals.tangent0OrSpin && !locals.tangent1);
		Bind(bodyA); regs.ebp=123; Put(results,0.0f);
	}
	regs.esi=schemas; regs.edi=results; Select(&regs);
	const Context saved=s_context;
	std::thread other([] { assert(!s_context.frame); s_context.frame=999; }); other.join();
	assert(s_context.frame==saved.frame && s_context.normals==saved.normals);
	Bind(0);
}
int main(int argc,char** argv)
{
	assert(argc==2);
	Map(0x20000000,0x20000);
	std::ifstream image(argv[1],std::ios::binary);
	std::vector<char> bytes(0xF00000);
	image.read(bytes.data(),bytes.size()); assert(image.gcount()==0xF00000);
	for(unsigned offset=0;offset<bytes.size();offset+=0x10000) {
		bool used=false; for(unsigned i=0;i<0x10000;++i) used=used || bytes[offset+i]!=0;
		if(used) { Map(0x400000+offset,0x10000); std::memcpy(reinterpret_cast<void*>(0x400000+offset),bytes.data()+offset,0x10000); }
	}
	//0xfbd560 initialises the native zero vector used between physical steps
	V(0x1267E30,0,0,0,0);
	Put(0x1269204,UInt8(1)); Put(0x126FD90,UInt32(1));
	for(unsigned axis=0;axis<4;++axis) V(0x1268370+axis*16,float(axis==0),float(axis==1),float(axis==2),float(axis==3));
	for(unsigned i=0;i<3;++i) std::memcpy(originals[i],reinterpret_cast<void*>(sites[i]),sizes[i]);
	Put(sites[1],UInt8(0x90)); assert(!InitHooks());
	assert(std::memcmp(reinterpret_cast<void*>(sites[0]),originals[0],sizes[0])==0);
	s_attempted=false; Patches(false); assert(InitHooks());
	unsigned cases=0, removed=0, unchanged=0;
	const float mu=Get<float>(0x10C7948+32*4);
	for(unsigned count : {1u,2u,4u}) for(bool reverse : {false,true}) for(bool paired : {false,true})
	for(float gap : {0.0f,.85f}) for(float velocity : {-10.0f,0.0f,5.0f})
	for(unsigned steps : {1u,4u}) for(unsigned iterations : {1u,4u}) for(float seed : {0.0f,2000.0f,20000.0f}) {
		auto before=Run(count,reverse,paired,gap,velocity,iterations,seed,false,false,true,steps);
		auto inactive=Run(count,reverse,paired,gap,velocity,iterations,seed,true,false,true,steps);
		assert(std::memcmp(&before,&inactive,sizeof(before))==0);
		auto dynamic=Run(count,reverse,paired,gap,velocity,iterations,seed,true,true,false,steps);
		assert(std::memcmp(&before,&dynamic,sizeof(before))==0);
		auto after=Run(count,reverse,paired,gap,velocity,iterations,seed,true,true,true,steps);
		double normal=0, tangent=0;
		for(unsigned i=0;i<count;++i) normal+=after.impulses[i];
		if(after.frictionType) {
			for(unsigned i=0;i<(after.frictionType==0x17 ? 3u : 2u);++i) {
				double v=after.impulses[count+i]/(i==2 ? after.radius : 1);
				tangent+=v*v;
			}
			assert(std::sqrt(tangent)<=mu*normal+.02);
		}
		if(gap>.2f || velocity>=0) {
			assert(normal<.01 && tangent<.0001);
			assert(std::fabs(after.linear[0]-5)<.00001 && std::fabs(after.linear[1])<.00001 && std::fabs(after.linear[2]-velocity)<.00001);
			assert(std::fabs(after.angular[0])<.00001 && std::fabs(after.angular[1])<.00001 && std::fabs(after.angular[2]-2)<.00001);
			if(before.linear[0]<4.99f) ++removed;
		}
		if(std::memcmp(&before,&after,sizeof(before))==0) ++unchanged;
		++cases;
	}
	ScopeAndUnloading();
	std::printf("PASS %u native comparison cases, %u unloaded losses removed, %u byte-identical results; scope, TLS, unload and hook conflict\n",cases,removed,unchanged);
}
