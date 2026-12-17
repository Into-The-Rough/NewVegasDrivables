#ifndef SUPPORT_MESH_WELDING_TEST
#include "internal/prefix.h"
#include "nvse/nvse/SafeWrite.h"
#endif
#include "SupportMeshWelding.h"
#include "Config.h"
#include "internal/SupportMeshWeldingLayout.h"
#include "Log.h"
#include <atomic>

namespace Drivables::SupportMeshWelding
{
	using namespace Layout;
	//each e8 caller pushes seven dwords and cleans 0x1c; preserve eax unchanged
	using Process = std::uintptr_t(__cdecl*)(const Input*, void*, Agent*, void*, void*, void*, void*);
	static CallDetour s_detours[3];
	static Process s_original[3] = {};
	static std::atomic<hkpRigidBody*> s_body{nullptr};
	static std::atomic<hkpRigidBody*> s_packedBody{nullptr};
	static std::atomic<bool> s_ready{false};
	static std::atomic<unsigned> s_pairs{0}, s_supplied{0}, s_welded{0};
	static std::atomic<unsigned> s_noTriangle{0}, s_noContainer{0}, s_noData{0};
	static std::atomic<unsigned> s_terrainSupplied{0}, s_terrainWelded{0};
	static bool s_attempted = false;
	static unsigned s_reportTick = 0;
	static_assert(std::atomic<hkpRigidBody*>::is_always_lock_free);
	static_assert(std::atomic<unsigned>::is_always_lock_free);

	void Bind(hkpRigidBody* body, const Config& cfg, bool supportRide)
	{
		if (!cfg.havokDrive || cfg.livingMount || cfg.trailer || !UsesTyreContact(cfg)) body = nullptr;
		s_packedBody.store(supportRide || cfg.nativeTyreCollision ? body : nullptr, std::memory_order_release);
		s_body.store(body, std::memory_order_release);
	}

	void Reset()
	{
		s_body.store(nullptr, std::memory_order_release);
		s_packedBody.store(nullptr, std::memory_order_release);
	}

	static const hkpRigidBody* Body(const hkCdBody* leaf)
	{
		if (!leaf) return nullptr;
		const auto* root = static_cast<const hkpCollidableHeader*>(leaf->GetRoot());
		if (!root || root->collisionType != 1 || root->ownerOffset != -0x10) return nullptr;
		return static_cast<const hkpRigidBody*>(root->GetWorldObj());
	}

	static Triangle* Find(const Input* input, std::uint16_t& welding, bool& terrain)
	{
		auto* bound = s_body.load(std::memory_order_acquire);
		if (!bound || !input || !s_ready.load(std::memory_order_acquire)) return nullptr;
		const auto* a = Body(input->body[0]);
		const auto* b = Body(input->body[1]);
		if (!a || !b || a == b || (a != bound && b != bound)) return nullptr;
		const auto* ground = a == bound ? b : a;
		if (ground->motion.type != hkpMotion::kMotionType_FixedRigid) return nullptr;
		s_pairs.fetch_add(1, std::memory_order_relaxed);
		const auto* leaf = input->body[a == bound ? 1 : 0];
		if (!leaf->shape || !leaf->parent || !leaf->parent->shape) {
			s_noTriangle.fetch_add(1, std::memory_order_relaxed);
			return nullptr;
		}
		auto* parent = leaf->parent->shape;
		const auto triangleType = *reinterpret_cast<const UInt32*>(leaf->shape);
		if (triangleType == kVtbl_hkpTriangleShape
			&& *reinterpret_cast<const UInt32*>(parent) == kVtbl_hkpTriSampledHeightFieldBvTreeShape) {
			//0xdde880: cdecl(key, bv-tree, winding, word*); eax 0 succeeds, unlike the six-arg edge helper at 0xdde4c0
			if (CdeclCall<UInt32>(0xDDE880, leaf->shapeKey, parent, kIgnoreWinding, &welding) != 0) {
				s_noData.fetch_add(1, std::memory_order_relaxed);
				return nullptr;
			}
			terrain = true;
			return reinterpret_cast<Triangle*>(leaf->shape);
		}
		if (triangleType != kVtbl_hkNormalTriangleShape || s_packedBody.load(std::memory_order_acquire) != bound) {
			s_noTriangle.fetch_add(1, std::memory_order_relaxed);
			return nullptr;
		}
		//0xcc9d70 is inherited by the nif loader's scaled mopp; ask the shape for its container
		const auto* container = reinterpret_cast<const Container*>(parent->Unk_04());
		if (!container || container->vtable != kPackedContainerVtbl) {
			s_noContainer.fetch_add(1, std::memory_order_relaxed);
			return nullptr;
		}
		const auto* data = container->data;
		const auto key = leaf->shapeKey & kTriangleKeyMask;
		if (!data || data->vtable != kVtbl_hkPackedNiTriStripsData
			|| !data->triangles || key >= data->count) {
			s_noData.fetch_add(1, std::memory_order_relaxed);
			return nullptr;
		}
		//0xca3c40 constructs this temporary child but omits the record's fourth word
		welding = data->triangles[key].welding;
		return reinterpret_cast<Triangle*>(leaf->shape);
	}

	struct ScopedWelding {
		Triangle& triangle;
		std::uint16_t welding;
		std::uint8_t type;
		ScopedWelding(Triangle& target, std::uint16_t word)
			: triangle(target), welding(target.welding), type(target.type)
		{
			triangle.welding = word;
			triangle.type = kTwoSided;
		}
		~ScopedWelding() { triangle.welding = welding; triangle.type = type; }
	};

	template<unsigned Site>
	static std::uintptr_t __cdecl Hook(const Input* input, void* entry, Agent* agent,
		void* cache, void* manifold, void* separatingNormal, void* output)
	{
		std::uint16_t word = 0;
		bool terrain = false;
		auto* triangle = Find(input, word, terrain);
		if (!triangle) return s_original[Site](input, entry, agent, cache, manifold, separatingNormal, output);
		ScopedWelding restore(*triangle, word);
		s_supplied.fetch_add(1, std::memory_order_relaxed);
		if (terrain) s_terrainSupplied.fetch_add(1, std::memory_order_relaxed);
		const auto result = s_original[Site](input, entry, agent, cache, manifold, separatingNormal, output);
		//0xdb4180 clears this bit first, then sets it only for native welded result 1
		if (agent && (agent->flags & kNativeWelded)) {
			s_welded.fetch_add(1, std::memory_order_relaxed);
			if (terrain) s_terrainWelded.fetch_add(1, std::memory_order_relaxed);
		}
		return result;
	}

	bool InitHooks()
	{
		if (s_attempted) return s_ready.load(std::memory_order_acquire);
		s_attempted = true;
		constexpr UInt32 sites[] = {0xD41654, 0xD41EB6, 0xDACD33};
		const Process hooks[] = {Hook<0>, Hook<1>, Hook<2>};
		for (auto site : sites) {
			if (*reinterpret_cast<const UInt8*>(site) != 0xE8) {
				Log("support welding: disabled, unexpected call at %08X", site);
				return false;
			}
		}
		for (unsigned i = 0; i < 3; ++i) {
			if (!s_detours[i].ReplaceCall(sites[i], reinterpret_cast<UInt32>(hooks[i]))) {
				for (unsigned j = 0; j < i; ++j) {
					const auto site = sites[j];
					if (*reinterpret_cast<const UInt8*>(site) == 0xE8
						&& site + 5 + *reinterpret_cast<const SInt32*>(site + 1) == reinterpret_cast<UInt32>(hooks[j]))
						WriteRelCall(site, s_detours[j].GetOverwrittenAddr());
				}
				Log("support welding: disabled, failed call at %08X", sites[i]);
				return false;
			}
			s_original[i] = reinterpret_cast<Process>(s_detours[i].GetOverwrittenAddr());
		}
		s_ready.store(true, std::memory_order_release);
		Log("support welding: native packed mesh and player ground vehicle terrain paths enabled at 3 calls");
		return true;
	}

	void Update()
	{
		const auto tick = GetTickCount();
		if (tick - s_reportTick < 1000) return;
		s_reportTick = tick;
		const auto pairs = s_pairs.exchange(0, std::memory_order_relaxed);
		const auto supplied = s_supplied.exchange(0, std::memory_order_relaxed);
		const auto welded = s_welded.exchange(0, std::memory_order_relaxed);
		const auto noTriangle = s_noTriangle.exchange(0, std::memory_order_relaxed);
		const auto noContainer = s_noContainer.exchange(0, std::memory_order_relaxed);
		const auto noData = s_noData.exchange(0, std::memory_order_relaxed);
		const auto terrainSupplied = s_terrainSupplied.exchange(0, std::memory_order_relaxed);
		const auto terrainWelded = s_terrainWelded.exchange(0, std::memory_order_relaxed);
		if (pairs || supplied || welded)
			Log("support welding: fixed_pairs=%u supplied=%u native_welded=%u skipped_triangle=%u skipped_container=%u skipped_data=%u terrain_supplied=%u terrain_welded=%u",
				pairs, supplied, welded, noTriangle, noContainer, noData, terrainSupplied, terrainWelded);
	}
}
