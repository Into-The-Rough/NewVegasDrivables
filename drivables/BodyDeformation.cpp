#include "dynamics/VehiclePresentation.h"
#include "drivables/BodyDeformation.h"
#include "drivables/VehicleProfiles.h"
#include "drivables/CarCrush.h"
#include "drivables/SceneApi.h"
#include "drivables/Log.h"
#include "drivables/BumperContacts.h"
#include "drivables/OneBody.h"
#include "drivables/BonnetDamage.h"
#include "drivables/HighwaymanFuelCap.h"
#include "dynamics/BumperContact.h"
#include "dynamics/BodyDent.h"
#include <cstring>
#include <mutex>
#include <windows.h>

namespace Drivables::BodyDeformation
{
	constexpr unsigned kMaxVertices = 32768, kMaxTriangles = 65535, kFrameVectors = 3;
	constexpr unsigned kCapacity = 16;
	constexpr unsigned kAttempts = 3;
	struct Request {
		UInt32 id=0, identity=0;
		float amount=0;
		BodyDent::Field field{};
		BumperContact::Binding binding{};
		unsigned tick=0;
		bool collision=false,refresh=false,ballistic=false;
		MeleeHit melee{};
	};
	struct PartState {
		UInt32 shape=0;
		NiTriShapeData* original=nullptr;
		NiTriShapeData* current=nullptr;
		unsigned limitedVertex = kMaxVertices;
	};
	struct State {
		UInt32 id=0, identity=0, root=0;
		const BodyDent::Profile* profile=nullptr;
		PartState parts[BodyDent::kMaxParts];
		UInt8 hiddenHeadlamps=0;
	};
	static State s_states[kCapacity];
	static Request s_contacts[kCapacity];
	static BumperContact::Episodes s_episodes;
	static std::mutex s_mutex;
	static bool s_applying=false, s_enabled=true;
	static unsigned s_generation=1;
	struct Timing {
		unsigned calls = 0;
		double total = 0, peak = 0;
	};
	static Timing s_timing[2];
	static unsigned s_timingGeneration = 0, s_timingStart = 0, s_shortcuts = 0;

	static double ClockMs()
	{
		static const double frequency = [] {
			LARGE_INTEGER value{};
			return QueryPerformanceFrequency(&value) && value.QuadPart > 0 ? value.QuadPart / 1000.0 : 0.0;
		}();
		LARGE_INTEGER value{};
		return frequency && QueryPerformanceCounter(&value) ? value.QuadPart / frequency : 0;
	}

	static void RecordTiming(bool accepted, bool shortcut, double elapsed)
	{
		if (!std::isfinite(elapsed) || elapsed < 0) return;
		unsigned now = GetTickCount();
		if (s_timingGeneration != s_generation) {
			for (auto& timing : s_timing) timing = {};
			s_timingGeneration = s_generation;
			s_timingStart = now;
			s_shortcuts = 0;
		}
		auto& timing = s_timing[accepted ? 0 : 1];
		++timing.calls;
		timing.total += elapsed;
		if (elapsed > timing.peak) timing.peak = elapsed;
		if (shortcut) ++s_shortcuts;
		if (now - s_timingStart < 5000) return;
		Log("body dent timing: accepted %u avg %.3f max %.3f ms refused %u avg %.3f max %.3f ms shortcuts %u",
			s_timing[0].calls, s_timing[0].calls ? s_timing[0].total / s_timing[0].calls : 0, s_timing[0].peak,
			s_timing[1].calls, s_timing[1].calls ? s_timing[1].total / s_timing[1].calls : 0, s_timing[1].peak, s_shortcuts);
		for (auto& item : s_timing) item = {};
		s_timingStart = now;
		s_shortcuts = 0;
	}

	static BodyDent::Vector Read(const NiVector3& v) { return {v.x,v.y,v.z}; }
	static void Write(NiVector3& out, BodyDent::Vector v) { out.x=v.x; out.y=v.y; out.z=v.z; }

	static TESObjectREFR* Resolve(UInt32 id)
	{
		TESForm* form = id ? LookupForm(id) : nullptr;
		TESObjectREFR* ref = form && form->GetIsReference() ? (TESObjectREFR*)form : nullptr;
		return ref && !ref->IsDeleted() && !ref->GetDisabled() ? ref : nullptr;
	}

	static NiTriShape* Find(NiNode* root, const char* part="PatrolCarBody")
	{
		if (!root) return nullptr;
		NiFixedString name = NiFixedString::Intern(part);
		auto object = root->GetObjectByName(&name);
		auto shape = object ? object->GetTriShape() : nullptr;
		return shape && !shape->skinInstance && !shape->m_controller && !shape->m_collisionObject
			? shape : nullptr;
	}

	static void Release(State& state)
	{
		for (auto& part : state.parts) {
			NiReplaceObject(&part.current,nullptr);
			NiReplaceObject(&part.original,nullptr);
		}
		state = {};
	}

	static bool Matches(const State& state, TESObjectREFR* ref, NiNode* root)
	{
		if (!ref || !root || !state.profile || state.identity != (UInt32)ref || state.root != (UInt32)root) return false;
		for (unsigned i=0;i<state.profile->count;++i) {
			auto shape=Find(root,state.profile->parts[i].name);
			if (!shape || state.parts[i].shape != (UInt32)shape || shape->geometryData != state.parts[i].current) return false;
		}
		return true;
	}

	UInt8 HiddenHeadlamps(TESObjectREFR* vehicle)
	{
		if (!vehicle || !vehicle->GetIsReference() || vehicle->IsDeleted() || vehicle->GetDisabled()) return 0;
		for (const auto& state : s_states) {
			if (state.id != vehicle->refID || state.identity != (UInt32)vehicle || !state.hiddenHeadlamps) continue;
			auto root=vehicle->GetRefNiNode();
			if (state.root != (UInt32)root) return 0;
			return Matches(state,vehicle,root) ? state.hiddenHeadlamps : 0;
		}
		return 0;
	}

	static bool ValidData(NiTriShapeData* data)
	{
		return data && data->numVertices && data->numVertices <= kMaxVertices
			&& data->numTriangles && data->numTriangles <= kMaxTriangles
			&& data->dataFlags == (NiGeometryData::eData_UVSet | NiGeometryData::eData_NBT)
			&& !data->additionalData && data->vertices && data->normals && data->uvCoords && data->triangles;
	}

	static bool SameTemplate(NiTriShapeData* a, NiTriShapeData* b)
	{
		if (!ValidData(a) || !ValidData(b)) return false;
		if (a == b) return true;
		if (a->numVertices != b->numVertices || a->numTriangles != b->numTriangles
			|| !!a->vertexColors != !!b->vertexColors) return false;
		unsigned vertices=a->numVertices, triangles=a->numTriangles;
		//native Compare also compares retention flags and bounds; compatibility here is the authored arrays
		return !std::memcmp(a->vertices,b->vertices,sizeof(NiVector3)*vertices)
			&& !std::memcmp(a->normals,b->normals,sizeof(NiVector3)*vertices*kFrameVectors)
			&& !std::memcmp(a->uvCoords,b->uvCoords,sizeof(NiPoint2)*vertices)
			&& !std::memcmp(a->triangles,b->triangles,sizeof(NiTriangle)*triangles)
			&& (!a->vertexColors || !std::memcmp(a->vertexColors,b->vertexColors,sizeof(NiColorAlpha)*vertices));
	}

	static bool RestoreRebuilt(State& state, TESObjectREFR* ref, NiNode* root)
	{
		if (!ref || !root || !state.profile || state.identity != (UInt32)ref || state.root == (UInt32)root) return false;
		NiTriShape* shapes[BodyDent::kMaxParts]{};
		for (unsigned i=0;i<state.profile->count;++i) {
			shapes[i]=Find(root,state.profile->parts[i].name);
			auto original=shapes[i] && shapes[i]->geometryData ? shapes[i]->geometryData->GetShapeData() : nullptr;
			if (!SameTemplate(original,state.parts[i].original)) return false;
		}
		for (unsigned i=0;i<state.profile->count;++i) {
			NiReplaceObject(&state.parts[i].original,shapes[i]->geometryData);
			shapes[i]->SetGeometryData(state.parts[i].current);
			state.parts[i].shape=(UInt32)shapes[i];
		}
		state.root=(UInt32)root;
		Log("body dent: rebound ref %08X root %p parts %u",state.id,root,state.profile->count);
		return true;
	}

	struct Arrays {
		unsigned vertices, faces;
		NiVector3* positions;
		NiVector3* frames;
		NiPoint2* uv;
		NiTriangle* triangles;
		NiColorAlpha* colors = nullptr;
		Arrays(unsigned v, unsigned t) : vertices(v), faces(t), positions(Ni_Alloc<NiVector3>(v)),
			frames(Ni_Alloc<NiVector3>(v*kFrameVectors)), uv(Ni_Alloc<NiPoint2>(v)), triangles(Ni_Alloc<NiTriangle>(t)) {}
		~Arrays() {
			Ni_Free(positions,vertices); Ni_Free(frames,vertices*kFrameVectors);
			Ni_Free(uv,vertices); Ni_Free(triangles,faces); Ni_Free(colors,vertices);
		}
		void Transfer() { positions=frames=nullptr; uv=nullptr; triangles=nullptr; colors=nullptr; }
	};

	static NiTriShapeData* Build(NiTriShapeData* source, NiTriShapeData* original,
		const BodyDent::Field& field, unsigned& moved, float& peak, float& totalPeakSquared, bool& limited,
		unsigned* limitedVertex = nullptr)
	{
		if (!ValidData(source) || !ValidData(original) || source->numVertices != original->numVertices
			|| source->numTriangles != original->numTriangles) {
			Log("body dent: unsupported data %p verts %u tris %u flags %04X keep %02X arrays %p/%p/%p/%p additional %p",
				source, source ? source->numVertices : 0, source ? source->numTriangles : 0,
				source ? source->dataFlags : 0, source ? source->keepFlags : 0,
				source ? source->vertices : nullptr, source ? source->normals : nullptr,
				source ? source->uvCoords : nullptr, source ? source->triangles : nullptr,
				source ? source->additionalData : nullptr);
			return nullptr;
		}
		if (!BodyDent::Finite(Read(source->bounds.center)) || !std::isfinite(source->bounds.radius)
			|| source->bounds.radius <= 0) return nullptr;
		unsigned kVertices=source->numVertices, kTriangles=source->numTriangles;
		Arrays arrays(kVertices,kTriangles);
		if (source->vertexColors) arrays.colors = Ni_Alloc<NiColorAlpha>(kVertices);
		if (!arrays.positions || !arrays.frames || !arrays.uv || !arrays.triangles
			|| (source->vertexColors && !arrays.colors)) return nullptr;
		std::memcpy(arrays.frames,source->normals,sizeof(NiVector3)*kVertices*kFrameVectors);
		std::memcpy(arrays.uv,source->uvCoords,sizeof(NiPoint2)*kVertices);
		std::memcpy(arrays.triangles,source->triangles,sizeof(NiTriangle)*kTriangles);
		if (arrays.colors) std::memcpy(arrays.colors,source->vertexColors,sizeof(NiColorAlpha)*kVertices);
		for (unsigned i=0;i<kVertices;++i) {
			auto rest = Read(source->vertices[i]);
			auto sample = BodyDent::Evaluate(rest,field);
			auto fromBound = BodyDent::Add(sample.position,Read(source->bounds.center),-1);
			auto total = BodyDent::Add(sample.position,Read(original->vertices[i]),-1);
			float totalSquared=BodyDent::Dot(total,total);
			if (totalSquared > totalPeakSquared) totalPeakSquared=totalSquared;
			if (!BodyDent::Finite(sample.position) || sample.determinant < .25f
				|| totalSquared > BodyDent::kMaxDisplacement*BodyDent::kMaxDisplacement
				|| BodyDent::Dot(fromBound,fromBound) > source->bounds.radius*source->bounds.radius*1.00001f) {
				if (limitedVertex && totalSquared > BodyDent::kMaxDisplacement * BodyDent::kMaxDisplacement) *limitedVertex = i;
				Log("body dent: limited vertex %u jacobian %.3f total %.2f bound %.2f/%.2f",i,sample.determinant,
					std::sqrt(totalSquared),std::sqrt(BodyDent::Dot(fromBound,fromBound)),source->bounds.radius);
				limited=true; return nullptr;
			}
			Write(arrays.positions[i],sample.position);
			auto delta = BodyDent::Add(sample.position,rest,-1);
			float distance = std::sqrt(BodyDent::Dot(delta,delta));
			if (distance > .001f) ++moved;
			if (distance > peak) peak = distance;
			if (BodyDent::Dot(sample.gradient,sample.gradient) == 0) continue;
			auto n=Read(source->normals[i]), b=Read(source->normals[i+kVertices]), t=Read(source->normals[i+2*kVertices]);
			if (!BodyDent::Frame(sample,n,b,t)) {
				Log("body dent: invalid authored frame at vertex %u",i);
				return nullptr;
			}
			Write(arrays.frames[i],n); Write(arrays.frames[i+kVertices],b); Write(arrays.frames[i+2*kVertices],t);
		}
		for (unsigned i=0;i<kTriangles;++i) {
			const auto& tri = arrays.triangles[i];
			unsigned a=tri.point1, b=tri.point2, c=tri.point3;
			if (a >= kVertices || b >= kVertices || c >= kVertices) return nullptr;
			if (!std::memcmp(&source->vertices[a],&arrays.positions[a],sizeof(NiVector3))
				&& !std::memcmp(&source->vertices[b],&arrays.positions[b],sizeof(NiVector3))
				&& !std::memcmp(&source->vertices[c],&arrays.positions[c],sizeof(NiVector3))) continue;
			if (!BodyDent::PreservesFace(Read(source->vertices[a]),Read(source->vertices[b]),Read(source->vertices[c]),
				Read(arrays.positions[a]),Read(arrays.positions[b]),Read(arrays.positions[c]))
				|| !BodyDent::PreservesFace(Read(original->vertices[a]),Read(original->vertices[b]),Read(original->vertices[c]),
					Read(arrays.positions[a]),Read(arrays.positions[b]),Read(arrays.positions[c]))) {
				Log("body dent: limited triangle %u",i);
				limited=true;
				return nullptr;
			}
		}
		//node cloning shares model data; construct fresh owned arrays before publishing to the renderer
		auto data = NiTriShapeData::Create(kVertices,arrays.positions,arrays.frames,arrays.colors,arrays.uv,
			kTriangles,arrays.triangles,NiGeometryData::eData_UVSet,NiGeometryData::eData_NBT);
		if (!data) return nullptr;
		arrays.Transfer();
		data->keepFlags = NiGeometryData::eKeep_All;
		//all displaced vertices remain inside this bound; no parent/controller update is needed
		data->bounds = source->bounds;
		return data;
	}

	static bool ToShape(BodyDent::Field& field, NiAVObject* root, NiTriShape* shape)
	{
		auto& from=root->m_transformWorld;
		auto& to=shape->m_transformWorld;
		if (!std::isfinite(from.scale) || !std::isfinite(to.scale) || from.scale <= 0 || to.scale <= 0) return false;
		float ratio=from.scale/to.scale;
		if (ratio < .9f || ratio > 1.1f) return false;
		NiTransform inverse;
		to.GetInverse(inverse);
		//the contact is hull-local, while the body can pitch/roll under RotControl
		NiVector3 world(from.rotate.MultiplyVector(_mm_set_ps(0,field.center.z,field.center.y,field.center.x)));
		auto point=BodyDent::Add(Read(from.translate),Read(world),from.scale);
		NiVector3 local(inverse.rotate.MultiplyVector(_mm_set_ps(0,point.z,point.y,point.x)));
		field.center=BodyDent::Add(Read(inverse.translate),Read(local),inverse.scale);
		NiVector3 worldDirection(from.rotate.MultiplyVector(_mm_set_ps(0,field.direction.z,field.direction.y,field.direction.x)));
		NiVector3 direction(inverse.rotate.MultiplyVector(_mm_set_ps(0,worldDirection.z,worldDirection.y,worldDirection.x)));
		field.direction=Read(direction);
		field.radius=BodyDent::Add({},field.radius,ratio);
		field.depth*=ratio;
		return BodyDent::Finite(field.center) && BodyDent::Normalize(field.direction);
	}

	struct Candidates {
		NiTriShapeData* data[BodyDent::kMaxParts]{};
		~Candidates() { Clear(); }
		void Clear() { for (auto& part : data) NiReplaceObject(&part,nullptr); }
	};

	static bool DisplacementLimited(NiTriShapeData* source, NiTriShapeData* original,
		BodyDent::Field field, NiNode* root, NiTriShape* shape, unsigned vertex)
	{
		if (source == original || vertex >= source->numVertices || source->numVertices != original->numVertices
			|| source->numTriangles != original->numTriangles) return false;
		BodyDent::Field attempts[kAttempts];
		for (unsigned i = 0; i < kAttempts; ++i) {
			attempts[i] = field;
			if (!ToShape(attempts[i], root, shape)) return false;
			field.depth *= .5f;
		}
		//only skip when the same vertex exceeds the cap at every existing retry strength
		auto rest = Read(source->vertices[vertex]), origin = Read(original->vertices[vertex]);
		for (unsigned attempt = kAttempts; attempt > 0; --attempt) {
			auto sample = BodyDent::Evaluate(rest, attempts[attempt - 1]);
			auto total = BodyDent::Add(sample.position, origin, -1);
			if (!(BodyDent::Dot(total, total) > BodyDent::kMaxDisplacement * BodyDent::kMaxDisplacement)) return false;
		}
		return true;
	}

	static void Restore(State& state, TESObjectREFR* ref, NiNode* root)
	{
		if (ref && root && state.profile && state.identity == (UInt32)ref && state.root == (UInt32)root)
			for (unsigned i=0;i<state.profile->count;++i) {
				auto shape=Find(root,state.profile->parts[i].name);
				if (shape && state.parts[i].shape == (UInt32)shape && shape->geometryData == state.parts[i].current)
					shape->SetGeometryData(state.parts[i].original);
			}
		Release(state);
	}

	static bool Apply(const Request& request, bool* shortcut = nullptr)
	{
		if (CarCrush::IsCrushed(request.id) || CarCrush::IsClaiming(request.id)) return false;
		auto ref=request.collision ? BumperContacts::ResolveCurrent(request.binding) : Resolve(request.id);
		if (!ref || (!request.collision && (UInt32)ref != request.identity)
			|| (!request.refresh && GetTickCount()-request.tick > BumperContact::kMaxAgeMs)) return false;
		auto profile = BodyDent::GetProfile(VehiclePresentation::BaseLow(BuiltinVehicleLow(OneBody::ProfileFormForHull(ref->refID))));
		auto root=ref->GetRefNiNode();
		if (!profile || !root) return false;
		NiTriShape* shapes[BodyDent::kMaxParts]{};
		bool picked=false;
		for (unsigned i=0;i<profile->count;++i) {
			shapes[i]=Find(root,profile->parts[i].name);
			if (!shapes[i]) {
				if (request.refresh) for (auto& entry : s_states)
					if (entry.id == request.id && entry.identity == (UInt32)ref) { Restore(entry,ref,root); break; }
				return false;
			}
			if ((UInt32)shapes[i] == request.melee.shape) picked=true;
		}
		if (request.melee.id && (!picked || request.melee.root != (UInt32)root
			|| request.melee.generation != s_generation || !ref->baseForm
			|| ref->baseForm->refID != request.melee.baseID || !OneBody::IsHull(ref->refID))) return false;
		State* state=nullptr;
		for (auto& entry : s_states) {
			if (entry.id != request.id) continue;
			if (entry.profile == profile && (Matches(entry,ref,root) || RestoreRebuilt(entry,ref,root))) state=&entry;
			else { Log("body dent: state changed ref %08X",request.id); Restore(entry,ref,root); }
			break;
		}
		if (request.refresh) return state != nullptr;
		if (!state) {
			for (auto& entry : s_states) if (!entry.id) { state=&entry; break; }
			if (!state) for (auto& entry : s_states) {
				auto live=Resolve(entry.id);
				auto liveRoot=live ? live->GetRefNiNode() : nullptr;
				if (Matches(entry,live,liveRoot) || RestoreRebuilt(entry,live,liveRoot)) continue;
				Release(entry); state=&entry; break;
			}
			if (!state) { Log("body dent: capacity %u reached",kCapacity); return false; }
		}
		NiTriShapeData* originals[BodyDent::kMaxParts]{};
		NiTriShapeData* sources[BodyDent::kMaxParts]{};
		for (unsigned i=0;i<profile->count;++i) {
			originals[i]=state->id ? state->parts[i].original
				: shapes[i]->geometryData ? shapes[i]->geometryData->GetShapeData() : nullptr;
			sources[i]=state->id ? state->parts[i].current : originals[i];
			if (!ValidData(originals[i]) || !ValidData(sources[i])
				|| originals[i]->numVertices != profile->parts[i].vertices
				|| originals[i]->numTriangles != profile->parts[i].triangles) {
				Log("body dent: unsupported %s part %s",profile->name,profile->parts[i].name);
				return false;
			}
		}
		for (unsigned i = 0; i < profile->count; ++i) {
			if (!DisplacementLimited(sources[i], originals[i], request.field, root, shapes[i], state->parts[i].limitedVertex)) continue;
			if (shortcut) *shortcut = true;
			Log("body dent: displacement limit ref %08X part %s", request.id, profile->parts[i].name);
			return false;
		}
		auto field=request.field;
		Candidates candidates;
		unsigned moved[BodyDent::kMaxParts]{}, changed=0;
		float peak[BodyDent::kMaxParts]{}, total[BodyDent::kMaxParts]{};
		unsigned start=GetTickCount();
		for (unsigned attempt = 0; attempt < kAttempts; ++attempt) {
			candidates.Clear(); changed=0;
			bool retry=false;
			for (unsigned i=0;i<profile->count;++i) {
				auto local=field;
				if (!ToShape(local,root,shapes[i])) return false;
				bool limited=false;
				moved[i]=0; peak[i]=total[i]=0;
				auto data = Build(sources[i], originals[i], local, moved[i], peak[i], total[i], limited,
					state->id ? &state->parts[i].limitedVertex : nullptr);
				if (!data) {
					if (!limited) {
						Log("body dent: build failed %s part %s", profile->name, profile->parts[i].name);
						return false;
					}
					Log("body dent: rejected %s part %s attempt %u",profile->name,profile->parts[i].name,attempt+1);
					retry=true; break;
				}
				NiReplaceObject(&candidates.data[i],data);
				if (moved[i]) ++changed;
			}
			if (!retry) break;
			candidates.Clear(); changed=0; field.depth*=.5f;
		}
		if (!changed) return false;
		float highest=0;
		for (unsigned i=0;i<profile->count;++i) if (peak[i]>highest) highest=peak[i];
		if (highest < .25f) return false;
		//retain every original before publishing any part; failed attempts never split a shared seam
		if (!state->id) {
			state->id=request.id; state->identity=(UInt32)ref; state->root=(UInt32)root; state->profile=profile;
			for (unsigned i=0;i<profile->count;++i) {
				state->parts[i].shape=(UInt32)shapes[i];
				NiReplaceObject(&state->parts[i].original,originals[i]);
				NiReplaceObject(&state->parts[i].current,originals[i]);
			}
		}
		for (unsigned i=0;i<profile->count;++i) {
			auto data=candidates.data[i];
			if (!moved[i]) continue;
			auto sourceBuffer=sources[i]->bufferData;
			shapes[i]->SetGeometryData(data);
			NiReplaceObject(&state->parts[i].current,data);
			Log("body dent: applied ref %08X root %p shape %p source %p private %p buffers %p/%p amount %.2f moved %u peak %.2f gu total %.2f gu elapsed %u ms part %s",
				request.id,root,shapes[i],sources[i],data,sourceBuffer,data->bufferData,request.amount,moved[i],peak[i],std::sqrt(total[i]),GetTickCount()-start,profile->parts[i].name);
		}
		auto lamps=BodyDent::LampMask(*profile,field);
		state->hiddenHeadlamps=(UInt8)(state->hiddenHeadlamps | lamps);
		Log("body dent: %s ref %08X center %.1f/%.1f/%.1f inward %.2f/%.2f/%.2f depth %.2f lamps %X profile %s",
			request.collision ? "contact" : request.ballistic ? "ballistic" : "melee",request.id,field.center.x,field.center.y,field.center.z,
			field.direction.x,field.direction.y,field.direction.z,field.depth,lamps,profile->name);
		BreakBodyHeadlamps(request.id,(UInt8)lamps);
		return true;
	}

	void Relinquish(UInt32 refID)
	{
		for (auto& state:s_states) if (state.id==refID) Release(state);
	}
	bool Supports(unsigned profile) { return BodyDent::GetProfile(VehiclePresentation::BaseLow(BuiltinVehicleLow(profile))) != nullptr; }
	//existing dents keep updating and repairing, only new damage is refused
	void SetEnabled(bool enabled) { s_enabled=enabled; }

	static const HighwaymanFuelCap::Cap* FuelCapFor(const BodyDent::Part& part, NiTriShape* shape)
	{
		auto cap=HighwaymanFuelCap::Find(part.name);
		if (!cap || !shape || !shape->geometryData) return nullptr;
		auto data=shape->geometryData->GetShapeData();
		return ValidData(data) && data->numVertices == part.vertices && data->numTriangles == part.triangles
			? cap : nullptr;
	}

	static MeleeHit CaptureSurface(TESObjectREFR* vehicle, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach, bool* fuelCap=nullptr)
	{
		if (!vehicle || !vehicle->GetIsReference() || vehicle->IsDeleted() || vehicle->GetDisabled()
			|| !vehicle->baseForm || !OneBody::IsHull(vehicle->refID)
			|| !Supports(OneBody::ProfileFormForHull(vehicle->refID))
			|| !std::isfinite(reach) || reach <= 0 || reach > 4160
			|| !BodyDent::Finite(Read(origin)) || !BodyDent::Finite(Read(end))
			|| !BodyDent::Finite(Read(attacker))) return {};
		auto root=vehicle->GetRefNiNode();
		auto profile = BodyDent::GetProfile(VehiclePresentation::BaseLow(BuiltinVehicleLow(OneBody::ProfileFormForHull(vehicle->refID))));
		if (!root || !profile) return {};
		auto delta=BodyDent::Add(Read(end),Read(origin),-1);
		float length=std::sqrt(BodyDent::Dot(delta,delta));
		if (!std::isfinite(length) || length <= .01f || length > 4097 || !BodyDent::Normalize(delta)) return {};
		NiVector3 direction; Write(direction,delta);
		//pick the whole car so glass, wheels and detachable panels can obstruct its body skin
		NiPick pick(root);
		pick.pickType=NiPick::PICK_ALL; pick.sortType=NiPick::SORT_NO;
		pick.intersectType=NiPick::INTERSECT_TRIANGLE; pick.coordType=NiPick::COORDS_WORLD;
		pick.bFrontOnly=false; pick.observeCull=true;
		pick.retnNormal=true; pick.retnSmoothNormal=false;
		pick.retnTexture=fuelCap && profile->id == HighwaymanFuelCap::kProfile;
		if (!pick.Pick(origin,direction)) return {};
		NiPick::Result* nearest=nullptr;
		for (unsigned i=0;i<pick.numResults && i<pick.results.Size();++i) {
			auto hit=pick.results[i];
			if (!hit || !hit->result || !std::isfinite(hit->distance) || hit->distance < 0) continue;
			if (!nearest || hit->distance < nearest->distance) nearest=hit;
		}
		//allow the existing convex hull's margin plus accumulated inward deformation
		if (!nearest || nearest->distance > length+16+BodyDent::kMaxDisplacement
			|| !BodyDent::Finite(Read(nearest->intersect))) return {};
		NiTriShape* shape=nullptr;
		const HighwaymanFuelCap::Cap* cap=nullptr;
		for (unsigned i=0;i<profile->count;++i) {
			auto part=Find(root,profile->parts[i].name);
			if (part && nearest->result == part) {
				shape=part;
				if (pick.retnTexture) cap=FuelCapFor(profile->parts[i],shape);
				break;
			}
		}
		if (!shape || !shape->geometryData || !shape->geometryData->vertices) return {};
		auto normal=Read(nearest->normal);
		if (!BodyDent::Normalize(normal)) return {};
		//push into the picked metal, independent of the camera's downward angle
		delta=BodyDent::Add({},normal,BodyDent::Dot(normal,delta) > 0 ? 1.0f : -1.0f);
		auto offset=BodyDent::Add(Read(nearest->intersect),Read(attacker),-1);
		float distanceSq=BodyDent::Dot(offset,offset);
		if (!std::isfinite(distanceSq) || distanceSq > reach*reach) return {};
		auto& transform=root->m_transformWorld;
		if (!std::isfinite(transform.scale) || transform.scale <= 0) return {};
		NiTransform inverse; transform.GetInverse(inverse);
		auto point=Read(nearest->intersect);
		NiVector3 local(inverse.rotate.MultiplyVector(_mm_set_ps(0,point.z,point.y,point.x)));
		point=BodyDent::Add(Read(inverse.translate),Read(local),inverse.scale);
		NiVector3 inward(inverse.rotate.MultiplyVector(_mm_set_ps(0,delta.z,delta.y,delta.x)));
		delta=Read(inward);
		if (!BodyDent::Finite(point) || !BodyDent::Normalize(delta)) return {};
		if (fuelCap && cap)
			*fuelCap=HighwaymanFuelCap::Hit(*cap,nearest->uvCoords.x,nearest->uvCoords.y,point.y);
		return {vehicle->refID,(UInt32)vehicle,vehicle->baseForm->refID,(UInt32)root,(UInt32)shape,
			GetTickCount(),s_generation,point,delta};
	}

	MeleeHit CaptureMelee(TESObjectREFR* vehicle, const NiVector3& origin,
		const NiVector3& end, const NiVector3& attacker, float reach)
	{
		return CaptureSurface(vehicle,origin,end,attacker,reach);
	}

	Shot CaptureShot(Projectile* projectile, TESObjectREFR* vehicle, const NiVector3& contact)
	{
		if (!projectile || !projectile->sourceRef || !projectile->sourceWeap
			|| projectile->hasImpacted || !projectile->impactDataList.Empty()
			|| (projectile->projFlags & Projectile::kProjFlag_Bit0FUnk)
			|| BodyDent::ShotDepth(projectile->hitDamage) <= 0) return {};
		BonnetDamage::ShotRay ray;
		if (!BonnetDamage::MakeShotRay(&projectile->position.x,&contact.x,&projectile->vector104.x,ray)) return {};
		NiVector3 origin(ray.origin[0],ray.origin[1],ray.origin[2]);
		Shot shot;
		shot.surface=CaptureSurface(vehicle,origin,contact,origin,ray.limit,&shot.fuelCap);
		if (!shot.surface.id) return {};
		shot.damage=projectile->hitDamage;
		return shot;
	}

	TESObjectREFR* ResolveFuelCapShot(const Shot& shot)
	{
		const auto& hit=shot.surface;
		if (!shot.fuelCap || !hit.id || hit.generation != s_generation
			|| GetTickCount()-hit.tick > BumperContact::kMaxAgeMs) return nullptr;
		auto ref=Resolve(hit.id);
		if (!ref || (UInt32)ref != hit.identity || !ref->baseForm
			|| ref->baseForm->refID != hit.baseID
			|| VehiclePresentation::BaseLow(BuiltinVehicleLow(OneBody::ProfileFormForHull(hit.id))) != HighwaymanFuelCap::kProfile)
			return nullptr;
		auto root=ref->GetRefNiNode();
		if (!root || (UInt32)root != hit.root) return nullptr;
		auto profile=BodyDent::GetProfile(HighwaymanFuelCap::kProfile);
		for (unsigned i=0;i<profile->count;++i) {
			auto shape=Find(root,profile->parts[i].name);
			if ((UInt32)shape == hit.shape)
				return FuelCapFor(profile->parts[i],shape) ? ref : nullptr;
		}
		return nullptr;
	}

	TESObjectREFR* ResolveSurface(const MeleeHit& hit)
	{
		if (!hit.id || !hit.identity || !hit.root || !hit.shape || hit.generation!=s_generation
			|| GetTickCount()-hit.tick>BumperContact::kMaxAgeMs) return nullptr;
		auto ref=Resolve(hit.id);
		if (!ref || (UInt32)ref!=hit.identity || !ref->baseForm || ref->baseForm->refID!=hit.baseID
			|| !OneBody::IsHull(hit.id)) return nullptr;
		auto profile = BodyDent::GetProfile(VehiclePresentation::BaseLow(BuiltinVehicleLow(OneBody::ProfileFormForHull(hit.id))));
		auto root=ref->GetRefNiNode();
		if (!profile || !root || (UInt32)root!=hit.root) return nullptr;
		for (unsigned i=0;i<profile->count;++i)
			if ((UInt32)Find(root,profile->parts[i].name)==hit.shape) return ref;
		return nullptr;
	}

	static void QueueWeapon(const MeleeHit& hit, float damage, bool ballistic)
	{
		if (!hit.id || !s_enabled) return;
		float depth=ballistic ? BodyDent::ShotDepth(damage) : BodyDent::MeleeDepth(damage);
		Log("body dent: %s hit ref %08X raw %.1f depth %.2f center %.1f/%.1f/%.1f inward %.2f/%.2f/%.2f",
			ballistic ? "ballistic" : "melee",hit.id,damage,depth,hit.point.x,hit.point.y,hit.point.z,hit.inward.x,hit.inward.y,hit.inward.z);
		if (depth <= 0 || !BodyDent::Finite(hit.point) || !BodyDent::Finite(hit.inward)) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		if (s_applying || hit.generation != s_generation || GetTickCount()-hit.tick > BumperContact::kMaxAgeMs) return;
		Request* target=nullptr;
		for (auto& pending : s_contacts) if (pending.id == hit.id) {
			if (!pending.refresh) return;
			target=&pending; break;
		}
		if (!target) for (auto& pending : s_contacts) if (!pending.id) { target=&pending; break; }
		if (!target) return;
		*target={}; target->id=hit.id; target->identity=hit.identity; target->tick=hit.tick;
		target->melee=hit; target->amount=depth/BodyDent::kDepth; target->ballistic=ballistic;
		float radius=ballistic ? BodyDent::kShotRadius : BodyDent::kMeleeRadius;
		target->field={hit.point,{radius,radius,radius},hit.inward,depth};
	}

	void QueueMelee(const MeleeHit& hit, float damage)
	{
		QueueWeapon(hit,damage,false);
	}

	void QueueShot(const Shot& shot)
	{
		QueueWeapon(shot.surface,shot.damage,true);
	}

	void Rebind(TESObjectREFR* vehicle)
	{
		if (!vehicle || vehicle->IsDeleted() || vehicle->GetDisabled()) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		if (s_applying) return;
		const State* found=nullptr;
		for (const auto& state : s_states)
			if (state.id == vehicle->refID && state.identity == (UInt32)vehicle) { found=&state; break; }
		if (!found) return;
		auto root=vehicle->GetRefNiNode();
		if (!root || found->root == (UInt32)root) return;
		for (const auto& pending : s_contacts) if (pending.id == vehicle->refID) return;
		for (auto& pending : s_contacts) if (!pending.id) {
			pending={}; pending.id=vehicle->refID; pending.identity=(UInt32)vehicle;
			pending.refresh=true; pending.tick=GetTickCount();
			return;
		}
	}

	void QueueContact(const BumperContact::Contact& contact, unsigned side, float speed)
	{
		if (!s_enabled || side > 1 || !contact.vehicle[side].refID || !Supports(contact.vehicle[side].profile)) return;
		auto profile = BodyDent::GetProfile(VehiclePresentation::BaseLow(BuiltinVehicleLow(contact.vehicle[side].profile)));
		if (!profile) return;
		BodyDent::Field field;
		auto point=contact.local[side], outward=contact.outward[side];
		unsigned seed=contact.tick ^ contact.vehicle[side].refID;
		bool aircraft=PlaneDamagePolicy::Supports(profile->id);
		float depth=BodyDent::CrashDepth(aircraft ? speed-3 : speed);
		float limit=aircraft?PlaneDamagePolicy::kDentDepth:BodyDent::kDepth;
		depth=BodyDent::Clamp(depth,0,limit);
		if (!BodyDent::Impact(*profile,{point[0],point[1],point[2]},{outward[0],outward[1],outward[2]},depth,seed,field)) return;
		std::lock_guard<std::mutex> lock(s_mutex);
		if (s_applying) return;
		Request* target=nullptr;
		for (auto& pending : s_contacts) if (pending.id == contact.vehicle[side].refID) { target=&pending; break; }
		if (!target) for (auto& pending : s_contacts) if (!pending.id) { target=&pending; break; }
		if (!target) return;
		float delta=s_episodes.Delta(contact,side,0,depth);
		if (delta < .25f) return;
		if (target->id && target->collision && target->binding.epoch == contact.vehicle[side].epoch) {
			//merge manifold peaks before allocating a replacement; one mesh update per car
			float merged=BodyDent::Clamp(target->field.depth+delta,0,limit);
			if (depth/BodyDent::kDepth > target->amount) {
				target->field=field;
				target->amount=depth/BodyDent::kDepth;
			}
			target->field.depth=merged;
			return;
		}
		field.depth*=delta/depth;
		*target={};
		target->id=contact.vehicle[side].refID; target->field=field;
		target->amount=depth/BodyDent::kDepth;
		target->binding=contact.vehicle[side]; target->tick=contact.tick; target->collision=true;
	}

	void Update()
	{
		Request request;
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			if (s_applying) return;
			Request* oldest=nullptr;
			unsigned now=GetTickCount();
			for (auto& contact : s_contacts) {
				if (!contact.id) continue;
				if (now-contact.tick > BumperContact::kMaxAgeMs) { contact={}; continue; }
				if (!oldest || now-contact.tick > now-oldest->tick) oldest=&contact;
			}
			if (!oldest) return;
			request=*oldest; *oldest={};
			s_applying=true;
		}
		unsigned generation = s_generation;
		double start = request.refresh ? 0 : ClockMs();
		bool shortcut = false;
		bool success = Apply(request, &shortcut);
		RefreshBodyHeadlamps(request.id);
		if (!success) Log("body dent: refused ref %08X amount %.3f",request.id,request.amount);
		double end = start > 0 ? ClockMs() : 0;
		if (generation == s_generation && start > 0 && end >= start) RecordTiming(success, shortcut, end - start);
		std::lock_guard<std::mutex> lock(s_mutex);
		s_applying=false;
	}

	void Repair(UInt32 refID)
	{
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			for (auto& contact : s_contacts) if (contact.id == refID) contact={};
		}
		for (auto& state : s_states) {
			if (state.id != refID || !refID) continue;
			auto ref=Resolve(refID);
			auto root=ref ? ref->GetRefNiNode() : nullptr;
			Restore(state,ref,root);
		}
		RefreshBodyHeadlamps(refID);
	}

	void Reset()
	{
		{
			std::lock_guard<std::mutex> lock(s_mutex);
			for (auto& contact : s_contacts) contact={};
			s_episodes.Reset();
			++s_generation;
		}
		UInt32 refresh[kCapacity];
		unsigned count=0;
		for (auto& state : s_states) {
			if (!state.id) continue;
			refresh[count++]=state.id;
			auto ref = Resolve(state.id);
			auto root = ref ? ref->GetRefNiNode() : nullptr;
			Restore(state,ref,root);
		}
		for (unsigned i=0;i<count;++i) RefreshBodyHeadlamps(refresh[i]);
	}
}
