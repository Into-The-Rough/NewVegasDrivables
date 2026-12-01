#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "internal/havok.h"
#include "drivables/VehiclePathing.h"
#include "drivables/VehiclePathingPolicy.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/VehicleSettingsIdentity.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <vector>

namespace Drivables::VehiclePathing
{
	struct ObstacleData {
		void* vtable;
		UInt32 refCount;
		void* owner;
		bhkRigidBody* body;
		Geometry geometry;
		UInt32 timestamp;
		UInt8 tail[0x18];
	};
	struct ReferenceObstacleArray {
		void* vtable;
		UInt32 refCount;
		UInt32 refID;
		BSSimpleArray<ObstacleData*> bodies;
	};
	struct ManagerView {
		UInt8 prefix[0x1C];
		UInt8 references[1];
	};
	//0x6c23c0 and 0x6c2650 initialize this geometry; the timestamp is not geometry.
	static_assert(sizeof(Geometry) == 0x60);
	static_assert(sizeof(ObstacleData) == 0x8C);
	static_assert(offsetof(ObstacleData, body) == 0x0C);
	static_assert(offsetof(ObstacleData, geometry) == 0x10);
	static_assert(offsetof(Geometry, basis) == 0x0C);
	static_assert(offsetof(Geometry, localMin) == 0x30);
	static_assert(offsetof(Geometry, localMax) == 0x3C);
	static_assert(offsetof(Geometry, worldMin) == 0x48);
	static_assert(offsetof(Geometry, worldMax) == 0x54);
	static_assert(offsetof(ObstacleData, timestamp) == 0x70);
	static_assert(offsetof(ReferenceObstacleArray, bodies) == 0x0C);
	static_assert(sizeof(ReferenceObstacleArray) == 0x1C);
	static_assert(offsetof(ManagerView, references) == 0x1C);

	constexpr UInt32 kAssignNiPointer = 0x66B0D0;
	constexpr UInt32 kObstacleFlag = 0x02000000, kLayerMask = 0x7F;
	constexpr DWORD kSampleInterval = 500, kReportInterval = 5000;
	constexpr unsigned kMaxProfileBases = 8;
	//built once before publication; worker hooks only read it, including after config reloads.
	static std::vector<UInt32> s_bases;
	static unsigned s_cursor = 0, s_previousBodies = 0, s_previousRefs = 0;
	static DWORD s_sampleTime = 0;
	static bool s_initialized = false;
	static std::atomic<bool> s_enabled{false}, s_processing{false};
	static CallDetour s_hooks[3];
	using FilterFn = UInt32*(__thiscall*)(bhkRigidBody*, UInt32*);
	using MovementFn = void(__thiscall*)(ManagerView*);
	struct Counters {
		std::atomic<unsigned> queries{0}, admitted{0}, scans{0}, samples{0}, invalid{0}, changes{0}, refreshes{0};
		std::atomic<unsigned> bodies{0}, refs{0}, bodyIncreases{0}, bodyDecreases{0}, refIncreases{0}, refDecreases{0};
		std::atomic<unsigned> deferred{0}, tasks{0}, reentry{0};
		std::atomic<float> span[3]{};
	};
	static Counters s_counts;

	//the sdk has no nipointer template; 0x66b0d0 releases old and retains new, ret 4.
	template<class T> struct Retained {
		T* object = nullptr;
		Retained() = default;
		~Retained() { Assign(nullptr); }
		Retained(const Retained&) = delete;
		Retained& operator=(const Retained&) = delete;
		void Assign(T* value) { ThisCall<void>(kAssignNiPointer, &object, value); }
	};
	struct Scratch {
		ObstacleData data;
		explicit Scratch(bhkRigidBody* body)
		{
			ThisCall<void>(0x6C23C0, &data);
			ThisCall<void>(kAssignNiPointer, &data.body, body);
		}
		~Scratch() { ThisCall<void>(0x6C24D0, &data); }
		Scratch(const Scratch&) = delete;
		Scratch& operator=(const Scratch&) = delete;
	};
	static bool Selected(bhkRigidBody* body)
	{
		if (!body || !body->refObject) return false;
		TESObjectREFR* owner = static_cast<hkpWorldObject*>(body->refObject)->cdBody.GetParentRef();
		return owner && owner->baseForm && std::binary_search(s_bases.begin(), s_bases.end(), owner->baseForm->refID);
	}
	static bool HasWorld(bhkRigidBody* body)
	{
		//sdk +0x94 has the wrong signature; bhkrigidbody slot -> 0xc87a40, ecx body, no args.
		using WorldFn = void*(__thiscall*)(bhkRigidBody*);
		return body && (*reinterpret_cast<WorldFn**>(body))[0x94 / sizeof(void*)](body);
	}
	template<unsigned N> static UInt32* __fastcall FilterHook(bhkRigidBody* body, void*, UInt32* output)
	{
		//0x43b4f0 returns caller storage in eax and pops one argument; each site chains its own target.
		UInt32* result = reinterpret_cast<FilterFn>(s_hooks[N].GetOverwrittenAddr())(body, output);
		if (!s_enabled.load(std::memory_order_acquire)) return result;
		++s_counts.queries;
		if (result && (*result & kLayerMask) == LAYER_CAMERAPICK && Selected(body)) {
			*result = (*result & ~kLayerMask) | LAYER_PROPS;
			++s_counts.admitted;
		}
		return result;
	}
	static unsigned Snapshot(ManagerView* manager, Retained<ObstacleData> (&batch)[kBatchCapacity], unsigned& total, unsigned& refs)
	{
		unsigned count = 0;
		//0x6c4c30 uses this map iterator and retained output, ret 0x0c; never retain an iterator between calls.
		void* iterator = ThisCall<void*>(0x4B9BA0, manager->references);
		while (iterator) {
			UInt32 key = 0;
			Retained<ReferenceObstacleArray> array;
			ThisCall<void>(0x559120, manager->references, &iterator, &key, &array.object);
			if (!array.object) continue;
			bool selectedReference = false;
			for (auto item = array.object->bodies.Begin(); item; ++item) {
				ObstacleData* obstacle = item.Get();
				if (!obstacle || !Selected(obstacle->body)) continue;
				selectedReference = true;
				if (total >= s_cursor && count < kBatchCapacity) batch[count++].Assign(obstacle);
				++total;
			}
			if (selectedReference) ++refs;
		}
		return count;
	}
	static void ObserveCensus(unsigned bodies, unsigned refs)
	{
		if (bodies > s_previousBodies) s_counts.bodyIncreases += bodies - s_previousBodies;
		else s_counts.bodyDecreases += s_previousBodies - bodies;
		if (refs > s_previousRefs) s_counts.refIncreases += refs - s_previousRefs;
		else s_counts.refDecreases += s_previousRefs - refs;
		s_previousBodies = bodies;
		s_previousRefs = refs;
		s_counts.bodies.store(bodies);
		s_counts.refs.store(refs);
	}
	static void Supplement(ManagerView* manager)
	{
		DWORD now = GetTickCount();
		if (now - s_sampleTime < kSampleInterval) return;
		s_sampleTime = now;
		Retained<ObstacleData> batch[kBatchCapacity];
		unsigned total = 0, refs = 0;
		unsigned count = Snapshot(manager, batch, total, refs);
		ObserveCensus(total, refs);
		++s_counts.scans;
		BatchProgress progress;
		while (progress.CanProcess(count)) {
			auto& retained = batch[progress.processed];
			ObstacleData* obstacle = retained.object;
			bool refresh = false;
			if (obstacle && Selected(obstacle->body) && HasWorld(obstacle->body)
				&& static_cast<hkpWorldObject*>(obstacle->body->refObject)->cdBody.shape) {
				Scratch scratch(obstacle->body);
				//0x6c2650 is cdecl with an al result; scratch never enters an owning pointer.
				bool sampled = CdeclCall<bool>(0x6C2650, &scratch.data);
				auto change = sampled ? CompareGeometry(&obstacle->geometry, &scratch.data.geometry) : GeometryChange::Invalid;
				++s_counts.samples;
				if (change == GeometryChange::Invalid) ++s_counts.invalid;
				else {
					for (unsigned axis = 0; axis < 3; ++axis)
						s_counts.span[axis].store(scratch.data.geometry.worldMax[axis] - scratch.data.geometry.worldMin[axis]);
					if (change == GeometryChange::Changed) {
						++s_counts.changes;
						//0x6c1760 queues old-cut removal before recomputing; pass registered ownership, ret 4.
						ThisCall<void>(0x6C1760, manager, &retained.object);
						++s_counts.refreshes;
						refresh = true;
					}
				}
			} else ++s_counts.invalid;
			progress.Processed(refresh);
		}
		s_cursor = progress.NextCursor(s_cursor, total);
		s_counts.deferred += total - progress.processed;
		//0x6c3970 is the locked background-task count getter, despite its imported name.
		s_counts.tasks.store(ThisCall<unsigned>(0x6C3970, manager));
	}
	static void __fastcall MovementHook(ManagerView* manager, void*)
	{
		bool expected = false;
		bool outer = s_processing.compare_exchange_strong(expected, true);
		struct Guard {
			bool outer;
			~Guard() { if (outer) s_processing.store(false); }
		} guard{outer};
		//0x6c3765 passes only ecx; guard includes the chained original and all local ownership.
		reinterpret_cast<MovementFn>(s_hooks[2].GetOverwrittenAddr())(manager);
		if (!outer) { ++s_counts.reentry; return; }
		if (s_enabled.load(std::memory_order_acquire)) Supplement(manager);
	}
	static bool AppendBases(const VehicleProfiles::Entry& entry, std::vector<TESForm*>& forms)
	{
		const auto& cfg = entry.cfg;
		if (cfg.livingMount || !cfg.oneBody || cfg.liveryCount > 4) {
			Log("pathing: skipped profile %s: requires a nonliving one-body vehicle with at most four liveries", entry.section);
			return false;
		}
		UInt32 ids[kMaxProfileBases] = {entry.formID};
		unsigned count = 1;
		for (unsigned i = 0; i < cfg.liveryCount; ++i)
			if (cfg.liveryLows[i]) ids[count++] = ProfileFormID(cfg, entry.formID, cfg.liveryLows[i]);
		for (UInt32 role : {cfg.proxyLow, cfg.parkedProxyLow, cfg.hulkLow})
			if (role) ids[count++] = ProfileFormID(cfg, entry.formID, role);
		std::sort(ids, ids + count);
		count = static_cast<unsigned>(std::unique(ids, ids + count) - ids);
		TESForm* resolved[kMaxProfileBases] = {};
		for (unsigned i = 0; i < count; ++i) {
			resolved[i] = LookupForm(ids[i]);
			if (!resolved[i] || resolved[i]->typeID != kFormType_TESObjectCONT) {
				Log("pathing: invalid hull role %08X in %s; profile skipped", ids[i], entry.section); return false;
			}
		}
		forms.insert(forms.end(), resolved, resolved + count);
		Log("pathing: included profile %s, %u roles", entry.section, count);
		return true;
	}
	static bool ReadBases(const char* profile, std::vector<TESForm*>& forms)
	{
		const bool fleet = !_stricmp(profile, "all");
		const auto identity = VehicleSettingsIdentity::Resolve(profile);
		const auto& entries = VehicleProfiles::Entries();
		if (!fleet && std::count_if(entries.begin(), entries.end(), [&](const auto& entry) {
			return identity == entry.section;
		}) != 1) {
			Log("pathing: profile %s missing or ambiguous; admission disabled", profile); return false;
		}
		for (const auto& entry : entries) {
			if (!fleet && identity != entry.section) continue;
			AppendBases(entry, forms);
		}
		std::sort(forms.begin(), forms.end(), [](const auto* a, const auto* b) { return a->refID < b->refID; });
		forms.erase(std::unique(forms.begin(), forms.end()), forms.end());
		if (forms.empty()) { Log("pathing: no valid vehicle bases; admission disabled"); return false; }
		s_bases.reserve(forms.size());
		for (const auto* form : forms) s_bases.push_back(form->refID);
		return true;
	}
	bool InitHooks()
	{
		if (s_initialized) return s_enabled.load();
		s_initialized = true;
		char path[MAX_PATH] = {};
		DWORD length = GetModuleFileNameA(nullptr, path, MAX_PATH);
		if (!length || length >= MAX_PATH) { Log("pathing: runtime path unavailable"); return false; }
		char* slash = std::strrchr(path, '\\');
		if (!slash) { Log("pathing: runtime path unavailable"); return false; }
		*slash = '\0';
		if (strcat_s(path, "\\Data\\config\\DrivablesPathing.ini")) return false;
		if (!GetPrivateProfileIntA("Pathing", "bEnable", 1, path)) { Log("pathing: disabled"); return false; }
		char profile[96] = {};
		GetPrivateProfileStringA("Pathing", "sProfile", "all", profile, sizeof(profile), path);
		std::vector<TESForm*> forms;
		if (!ReadBases(profile, forms)) return false;
		const UInt32 sites[] = {0x6C226B, 0x6C2583, 0x6C3765};
		const UInt32 hooks[] = {(UInt32)FilterHook<0>, (UInt32)FilterHook<1>, (UInt32)MovementHook};
		unsigned installed = 0;
		for (; installed < 3; ++installed) if (!s_hooks[installed].ReplaceCall(sites[installed], hooks[installed])) break;
		if (installed != 3) {
			for (unsigned i = 0; i < installed; ++i) WriteRelCall(sites[i], s_hooks[i].GetOverwrittenAddr());
			Log("pathing: call-site validation failed at %u/3; hooks rolled back, flags unchanged", installed);
			return false;
		}
		//0x401210 tests container tesform +0x08 bit 0x02000000; keep identity and flags until restart.
		for (auto* form : forms) form->flags |= kObstacleFlag;
		s_enabled.store(true, std::memory_order_release);
		Log("pathing: profile %s, %u bases, 500ms/64 samples/8 refreshes; restart for identity changes", profile, static_cast<unsigned>(s_bases.size()));
		for (UInt32 id : s_bases) Log("pathing: selected base %08X", id);
		return true;
	}
	void Report()
	{
		static DWORD previous = 0;
		if (!s_enabled.load()) return;
		DWORD now = GetTickCount();
		if (now - previous < kReportInterval) return;
		previous = now;
		Log("pathing: queries %u admitted %u scans %u samples %u invalid %u changed %u refreshed %u deferred-samples %u tasks %u reentry %u",
			s_counts.queries.exchange(0), s_counts.admitted.exchange(0), s_counts.scans.exchange(0), s_counts.samples.exchange(0),
			s_counts.invalid.exchange(0), s_counts.changes.exchange(0), s_counts.refreshes.exchange(0), s_counts.deferred.exchange(0),
			s_counts.tasks.load(), s_counts.reentry.exchange(0));
		Log("pathing: selected census refs %u bodies %u observed ref increase/decrease %u/%u body increase/decrease %u/%u last world spans %.2f/%.2f/%.2f",
			s_counts.refs.load(), s_counts.bodies.load(), s_counts.refIncreases.exchange(0), s_counts.refDecreases.exchange(0),
			s_counts.bodyIncreases.exchange(0), s_counts.bodyDecreases.exchange(0),
			s_counts.span[0].load(), s_counts.span[1].load(), s_counts.span[2].load());
	}
}
