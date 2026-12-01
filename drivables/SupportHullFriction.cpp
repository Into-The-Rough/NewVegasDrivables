#ifndef SUPPORT_HULL_FRICTION_TEST
#include "internal/prefix.h"
#include "internal/havok.h"
#include "nvse/nvse/SafeWrite.h"
#endif
#include "SupportHullFriction.h"
#include "internal/SupportImpulseLayout.h"
#include "internal/SupportFrictionLayout.h"
#include "Log.h"
#include <atomic>
#include <cmath>
#include <cstring>

namespace Drivables::SupportHullFriction
{
	using namespace SupportImpulseDiagnostics::Layout;
	using Layout::Registers;
	using Layout::SolverLocals;
	constexpr unsigned kContactLimit = 256;
	struct Context {
		std::uintptr_t frame, body;
		const float* normals;
		const float* friction;
		unsigned count;
		float coefficient;
	};
	static std::atomic<std::uintptr_t> s_body{0};
	static __declspec(thread) Context s_context = {};
	static bool s_attempted = false, s_ready = false;
	static std::uintptr_t s_headerResume = 0xD8D178;
	static std::uintptr_t s_friction2Resume = 0xD8E192;
	static std::uintptr_t s_friction3Resume = 0xD8DEB0;
	static_assert(std::atomic<std::uintptr_t>::is_always_lock_free);
	static_assert(sizeof(s_body) == 4);

	void Bind(std::uintptr_t body) { s_body.store(body, std::memory_order_release); }

	static void __cdecl Select(const Registers* regs)
	{
		s_context.frame = 0;
		const auto body = s_body.load(std::memory_order_acquire);
		if (!body) return;
		const auto& header = *reinterpret_cast<const Header*>(regs->esi);
		const auto* constraint = header.constraint;
		if (!constraint) return;
		const auto* a = constraint->body[0];
		const auto* b = constraint->body[1];
		const auto* ours = reinterpret_cast<const hkpRigidBody*>(body);
		const auto* ground = a == ours ? b : (b == ours ? a : nullptr);
		if (!ground || ground == ours || !ours->pWorld || ground->pWorld != ours->pWorld
			|| ground->motion.type != hkpMotion::kMotionType_FixedRigid) return;
		const auto* data = constraint->data;
		if (!data || data->vtable != kContactDataVtbl) return;
		const auto* atom = data->atom;
		if (!atom || !atom->count || atom->count > atom->capacity || atom->capacity > kContactLimit
			|| atom->stride < 0x14 || atom->stride != header.stride || header.results != atom->Properties()) return;
		//0xd72190 averages the native compressed material table across the manifold
		const auto* coefficients = reinterpret_cast<const float*>(0x10C7948);
		float coefficient = 0;
		for (unsigned i = 0; i < atom->count; ++i)
			coefficient += coefficients[atom->Properties()[i * atom->stride + 0x0C]];
		coefficient /= atom->count;
		if (!std::isfinite(coefficient) || coefficient < 0) return;
		s_context = {regs->ebp, body, reinterpret_cast<const float*>(regs->edi),
			atom->frictionResults, atom->count, coefficient};
	}

	static void Constrain(const Registers* regs, bool spin)
	{
		const Context context = s_context;
		s_context.frame = 0;
		if (!context.frame || context.frame != regs->ebp
			|| context.body != s_body.load(std::memory_order_acquire)
			|| reinterpret_cast<std::uintptr_t>(context.normals + context.count) != regs->edi) return;
		const auto* schema = reinterpret_cast<const Friction2*>(regs->esi);
		const auto* schema3 = reinterpret_cast<const Friction3*>(regs->esi);
		if ((spin ? schema3->results : schema->results) != context.friction) return;
		const double radius = spin ? schema3->radius : 1;
		if (!std::isfinite(radius) || radius <= 0) return;
		double normal = 0;
		for (unsigned i = 0; i < context.count; ++i) {
			const float impulse = context.normals[i];
			if (!std::isfinite(impulse) || impulse < 0) return;
			normal += impulse;
		}
		const double limit = normal * context.coefficient;
		auto& locals = *reinterpret_cast<SolverLocals*>(regs->esp + sizeof(std::uint32_t));
		float* deltas[] = {spin ? &locals.tangent0WithSpin : &locals.tangent0OrSpin,
			&locals.tangent1, &locals.tangent0OrSpin};
		const auto* results = reinterpret_cast<const float*>(regs->edi);
		const unsigned count = spin ? 3 : 2;
		double old[3], candidate[3], squared = 0;
		for (unsigned i = 0; i < count; ++i) {
			old[i] = results[i] / (i == 2 ? radius : 1);
			candidate[i] = old[i] + *deltas[i];
			if (!std::isfinite(candidate[i]) || !std::isfinite(old[i])) return;
			squared += candidate[i] * candidate[i];
		}
		if (squared <= limit * limit) return;
		const double factor = limit / std::sqrt(squared);
		float replacement[3];
		for (unsigned i = 0; i < count; ++i) {
			replacement[i] = static_cast<float>(candidate[i] * factor - old[i]);
			if (!std::isfinite(replacement[i])) return;
		}
		//0xd8d030 applies these deltas next; bound the accumulated impulse, including unloading
		for (unsigned i = 0; i < count; ++i) *deltas[i] = replacement[i];
	}
	static void __cdecl Constrain2(const Registers* regs) { Constrain(regs, false); }
	static void __cdecl Constrain3(const Registers* regs) { Constrain(regs, true); }

	//0xd8d170: esi is the header, edi the results, ebp the solve frame
	__declspec(naked) static void HeaderHook()
	{
		__asm {
			pushfd
			cmp dword ptr [s_body], 0
			je inactive
			pushad
			mov eax, esp
			sub esp, 210h
			and esp, -16
			mov [esp+200h], eax
			fxsave [esp]
			fninit
			fldcw [esp]
			push eax
			call Select
			add esp, 4
			fxrstor [esp]
			mov esp, [esp+200h]
			popad
		inactive:
			popfd
			movzx ebx, word ptr [esi+4]
			movzx eax, word ptr [esi+6]
			jmp dword ptr [s_headerResume]
		}
	}
	//0xd8e18c: the native clamp is complete; esp+0x30 and +0x10 hold its deltas
	__declspec(naked) static void Friction2Hook()
	{
		__asm {
			pushfd
			cmp dword ptr [s_body], 0
			je inactive
			pushad
			mov eax, esp
			sub esp, 210h
			and esp, -16
			mov [esp+200h], eax
			fxsave [esp]
			fninit
			fldcw [esp]
			push eax
			call Constrain2
			add esp, 4
			fxrstor [esp]
			mov esp, [esp+200h]
			popad
		inactive:
			popfd
			movss xmm5, dword ptr [esp+30h]
			jmp dword ptr [s_friction2Resume]
		}
	}
	//0xd8deaa: spin at esp+0x30 is multiplied by the schema radius after this hook
	__declspec(naked) static void Friction3Hook()
	{
		__asm {
			pushfd
			cmp dword ptr [s_body], 0
			je inactive
			pushad
			mov eax, esp
			sub esp, 210h
			and esp, -16
			mov [esp+200h], eax
			fxsave [esp]
			fninit
			fldcw [esp]
			push eax
			call Constrain3
			add esp, 4
			fxrstor [esp]
			mov esp, [esp+200h]
			popad
		inactive:
			popfd
			movss xmm5, dword ptr [esp+50h]
			jmp dword ptr [s_friction3Resume]
		}
	}

	bool InitHooks()
	{
		if (s_attempted) return s_ready;
		s_attempted = true;
		const std::uintptr_t sites[] = {0xD8D170, 0xD8E18C, 0xD8DEAA};
		const unsigned sizes[] = {8, 6, 6};
		const unsigned char expected[][8] = {
			{0x0F,0xB7,0x5E,0x04,0x0F,0xB7,0x46,0x06},
			{0xF3,0x0F,0x10,0x6C,0x24,0x30},
			{0xF3,0x0F,0x10,0x6C,0x24,0x50}};
		const auto hooks = {&HeaderHook, &Friction2Hook, &Friction3Hook};
		for (unsigned i = 0; i < 3; ++i) {
			if (std::memcmp(reinterpret_cast<const void*>(sites[i]), expected[i], sizes[i])) {
				Log("support hull friction: hook conflict at %08X; disabled", sites[i]);
				return false;
			}
		}
		unsigned i = 0;
		for (auto hook : hooks) {
			WriteRelJump(sites[i], reinterpret_cast<std::uintptr_t>(hook));
			++i;
		}
		s_ready = true;
		Log("support hull friction: current normal-load limit ready");
		return true;
	}
}
