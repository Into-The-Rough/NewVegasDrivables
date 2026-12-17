#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "nvse/nvse/SafeWrite.h"
#include "DrivingCameraClearance.h"
#include "DrivingCameraClearancePolicy.h"
#include "CameraObstructionPolicy.h"
#include "ChaseOrbit.h"
#include "drivables/CameraSettings.h"
#include "drivables/PlayerSeat.h"
#include "drivables/RideApi.h"
#include "drivables/SceneApi.h"
#include "dynamics/HavokUnits.h"
#include <cfloat>
#include <cmath>
#include <intrin.h>

namespace Drivables { UInt32 DrivablesFrame(); }

namespace Drivables::DrivingCameraClearance
{
	using NativeCollisionFn = void(__thiscall*)(PlayerCharacter*, NiVector3*, NiVector3*, unsigned);
	using NativeSweepFn = bool(__thiscall*)(PlayerCharacter::CameraCollision*, NiVector3*, NiVector3*, hkCdPoint*);
	using RejectNodeFn = bool(__thiscall*)(NiAVObject*);
	static CallDetour s_collision, s_sweepCall, s_rejectNodeCall;
	static NativeCollisionFn s_original = nullptr;
	static NativeSweepFn s_sweepOriginal = nullptr;
	static RejectNodeFn s_rejectNodeOriginal = nullptr;
	static unsigned s_engineSteps = 0;
	static unsigned s_actorSkips = 0, s_actorOwner = 0, s_actorFrame = 0, s_actorGeneration = 0;
	static bool s_rejectBusy = false;
	static DrivingCameraClearancePolicy::State s_state;
	static CameraObstructionPolicy::State s_pose;
	static CameraObstructionPolicy::AimState s_aim;
	static Sample s_sample;
	static NiVector3 s_anchor;
	static NiVector3 s_requested, s_native, s_mouseDirection, s_nativeLook;
	static bool s_orbit = false, s_capture = false, s_sweepBusy = false;
	static unsigned s_nativeHitRef = 0;
	static unsigned s_anchorFrame = 0, s_anchorPlayer = 0, s_anchorOwner = 0, s_generation = 0;
	static UInt32 s_thread = 0;
	static bool s_anchorValid = false, s_busy = false;

	static bool Finite(const NiVector3& value)
	{
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	//the ride the player drives, else the one that carries it as a passenger
	static unsigned Ridden()
	{
		unsigned ride = GetPlayerVehicle();
		return ride ? ride : PlayerSeat::Vehicle();
	}

	static unsigned s_exitHorse = 0, s_exitFrame = 0;
	static bool s_exitCut = false;

	void HorseExit(unsigned horseID)
	{
		s_exitHorse = horseID;
		s_exitFrame = DrivablesFrame();
		s_exitCut = horseID != 0;
	}

	static unsigned ExitHorse()
	{
		if (s_exitHorse && DrivablesFrame() - s_exitFrame > 2) {
			s_exitHorse = 0;
			s_exitCut = false;
		}
		return s_exitHorse;
	}

	static unsigned QueryOwner()
	{
		unsigned ride = Ridden();
		return ride ? ride : ExitHorse();
	}

	struct ActorQuery {
		unsigned owner = s_actorOwner, frame = s_actorFrame, generation = s_actorGeneration;

		ActorQuery()
		{
			s_actorOwner = QueryOwner();
			s_actorFrame = DrivablesFrame();
			s_actorGeneration = s_generation;
		}

		~ActorQuery()
		{
			s_actorOwner = owner;
			s_actorFrame = frame;
			s_actorGeneration = generation;
		}
	};

	static bool ActorQueryActive()
	{
		return GetCurrentThreadId() == s_thread && s_actorOwner && s_actorOwner == QueryOwner()
			&& s_actorFrame == DrivablesFrame() && s_actorGeneration == s_generation;
	}

	static bool __fastcall RejectNodeHook(NiAVObject* node, void*)
	{
		if (!s_rejectNodeOriginal) return false;
		if (!ActorQueryActive() || s_rejectBusy) return s_rejectNodeOriginal(node);
		s_rejectBusy = true;
		struct Scope {
			~Scope() { s_rejectBusy = false; }
		} scope;
		unsigned generation = s_generation, owner = s_actorOwner;
		auto* ref = node ? CdeclCall<TESObjectREFR*>(0x56F930, node) : nullptr;
		bool onFoot = s_exitHorse && !Ridden();
		bool actor = ref && (onFoot ? ref->refID == owner : ref->IsActor());
		bool rejected = s_rejectNodeOriginal(node);
		if (actor && generation == s_generation && owner == QueryOwner() && ActorQueryActive() && (!onFoot || !Ridden())) {
			if (onFoot) s_exitFrame = DrivablesFrame();
			++s_actorSkips;
			return true;
		}
		return rejected;
	}

	constexpr unsigned kIgnoredResweeps = 3;
	constexpr float kResweepStep = 0.01f;
	constexpr unsigned kIgnoreMax = 4;
	static unsigned s_ignore[kIgnoreMax] = {};
	static unsigned s_ignoreCount = 0, s_ignoreOwner = 0, s_ignoreFrame = 0;

	static unsigned Reference(const hkCdBody* body)
	{
		TESObjectREFR* ref = body ? body->GetParentRef() : nullptr;
		return ref ? ref->refID : 0;
	}

	static bool Ignored(const hkCdBody* body)
	{
		//a passenger's view passes through the ride that carries it
		if (body && PlayerSeat::Carries(Reference(body))) return true;
		if (body && s_exitHorse && !Ridden() && ActorQueryActive() && Reference(body) == s_exitHorse) {
			s_exitFrame = DrivablesFrame();
			return true;
		}
		if (!body || !s_ignoreCount || s_ignoreOwner != GetPlayerVehicle() || DrivablesFrame() - s_ignoreFrame > 1) return false;
		unsigned ref = Reference(body);
		for (unsigned i = 0; i < s_ignoreCount; i++)
			if (ref && ref == s_ignore[i]) return true;
		return false;
	}

	static unsigned HitReference(const hkCdPoint& contact)
	{
		return Reference(contact.cdBody2);
	}

	//the engine measures its retract from the hit point the sweep writes into end, so a hit on
	//the ridden craft is stepped past and the sweep resumed to the original end, start restored
	static bool __fastcall NativeSweepHook(PlayerCharacter::CameraCollision* collision, void*,
		NiVector3* start, NiVector3* end, hkCdPoint* contact)
	{
		if (!s_sweepOriginal) return false;
		if (GetCurrentThreadId() != s_thread || !start || !end || !contact || s_sweepBusy)
			return s_sweepOriginal(collision, start, end, contact);
		s_sweepBusy = true;
		struct Scope {
			~Scope() { s_sweepBusy = false; }
		} scope;
		ActorQuery actors;
		unsigned generation = s_generation, frame = DrivablesFrame(), owner = GetPlayerVehicle();
		auto current = [&]() {
			return generation == s_generation && frame == DrivablesFrame() && owner == GetPlayerVehicle();
		};
		NiVector3 from = *start, to = *end;
		bool hit = s_sweepOriginal(collision, start, end, contact);
		if (!current()) return hit;
		float base = 0;
		for (unsigned pass = 0; pass < kIgnoredResweeps && hit
			&& (Ignored(contact->cdBody1) || Ignored(contact->cdBody2)); pass++) {
			float local = contact->point10.w;
			if (!std::isfinite(local) || local < 0 || local > 1) break;
			float next = base + local * (1.0f - base) + kResweepStep;
			*end = to;
			ThisCall<void>(0x621C40, contact);
			++s_engineSteps;
			if (next >= 1.0f) { hit = false; break; }
			*start = { from.x + (to.x - from.x) * next, from.y + (to.y - from.y) * next, from.z + (to.z - from.z) * next };
			base = next;
			hit = s_sweepOriginal(collision, start, end, contact);
			if (!current()) return hit;
		}
		*start = from;
		if (!hit) *end = to;
		if (s_capture && hit) s_nativeHitRef = HitReference(*contact);
		return hit;
	}

	static void __fastcall NativeCollisionHook(PlayerCharacter* player, void*,
		NiVector3* desired, NiVector3* anchor, unsigned instant)
	{
		if (!s_original) return;
		if (GetCurrentThreadId() != s_thread || s_busy) {
			s_original(player, desired, anchor, instant);
			return;
		}
		s_busy = true;
		s_anchorValid = false;
		unsigned generation = s_generation;
		unsigned frame = DrivablesFrame();
		unsigned capturedPlayerID = player ? player->refID : 0;
		unsigned vehicle = GetPlayerVehicle();
		NiVector3 captured = anchor ? *anchor : NiVector3(0, 0, 0);
		bool valid = capturedPlayerID && anchor && Finite(captured);
		//called straight from 0x94b7d2: the look-at point is ebp-0x16c, desired is ebp-0x12c, LookAt reads it at 0x94bbbd
		NiVector3* look = desired && (UInt32)_ReturnAddress() == 0x94B7D7 ? (NiVector3*)((UInt8*)desired - 0x40) : nullptr;
		if (look && valid && !vehicle && !PlayerSeat::Vehicle() && !ExitHorse())
			ChaseOrbit::SampleFootAnchor(player, captured);
		bool restored = look && valid && ChaseOrbit::RestoreResumeAnchor(vehicle, player, captured, *desired, *look);
		if (restored) instant = 1;
		NiVector3 centre = captured;
		bool framed = false;
		bool reshaped = valid && look && Finite(*desired) && Finite(*look)
			&& ChaseOrbit::Reshape(*desired, captured, *look, centre, framed);
		reshaped |= restored;
		framed |= restored;
		NiVector3 requested = desired ? *desired : NiVector3(0, 0, 0);
		NiVector3 mouse = reshaped ? NiVector3(look->x - requested.x, look->y - requested.y, look->z - requested.z) : NiVector3(0, 0, 0);
		float dx = requested.x - centre.x, dy = requested.y - centre.y, dz = requested.z - centre.z;
		float length = std::sqrt(dx * dx + dy * dy + dz * dz);
		framed = reshaped && framed && Finite(centre) && std::isfinite(length) && length > 1;
		s_nativeHitRef = 0;
		s_capture = true;
		if (s_exitCut && !vehicle && !PlayerSeat::Vehicle() && valid && ExitHorse()
			&& player == PlayerCharacter::GetSingleton()) {
			instant = 1;
			s_exitCut = false;
		}
		if (framed) {
			//0x94a0c0 keeps only the direction from its anchor and clamps the length between these two settings
			float* maxLength = (float*)(kSetting_ChaseCameraMax + 4);
			float* minLength = (float*)(kSetting_VanityWheelMin + 4);
			float savedMax = *maxLength, savedMin = *minLength;
			*maxLength = *minLength = length;
			s_original(player, desired, &centre, instant);
			if (generation == s_generation) {
				if (*maxLength == length) *maxLength = savedMax;
				if (*minLength == length) *minLength = savedMin;
			}
		} else s_original(player, desired, restored ? &captured : anchor, instant);
		s_capture = false;
		//only plain values survive a chained hook, which may run arbitrary plugin code
		if (generation == s_generation && frame == DrivablesFrame()
			&& vehicle == GetPlayerVehicle() && player == PlayerCharacter::GetSingleton()) {
			if (reshaped && Finite(*desired)) {
				*look = NiVector3(desired->x + mouse.x, desired->y + mouse.y, desired->z + mouse.z);
				ChaseOrbit::Aim(*desired, *look);
			}
			s_anchor = framed ? centre : captured;
			s_requested = requested;
			s_native = desired ? *desired : requested;
			s_mouseDirection = mouse;
			s_nativeLook = reshaped ? *look : NiVector3(0, 0, 0);
			s_orbit = reshaped;
			s_anchorPlayer = capturedPlayerID;
			s_anchorOwner = vehicle;
			s_anchorFrame = frame;
			s_anchorValid = valid;
		}
		s_busy = false;
	}

	bool InitHooks()
	{
		if (s_original) return s_sweepOriginal && s_rejectNodeOriginal;
		s_thread = GetCurrentThreadId();
		constexpr UInt32 collisionCall = 0x94B7D2, sweepCall = 0x94A344, rejectCall = 0x620DE0;
		if (*(UInt8*)collisionCall != 0xE8 || *(UInt8*)sweepCall != 0xE8 || *(UInt8*)rejectCall != 0xE8) return false;
		//0x620de0 reads the node's hidden flag, true advances to the next sorted hit
		if (!s_rejectNodeCall.ReplaceCall(rejectCall, (UInt32)RejectNodeHook)) return false;
		s_rejectNodeOriginal = (RejectNodeFn)s_rejectNodeCall.GetOverwrittenAddr();
		//0x94b7d2: e8 call, ecx player, desired/anchor/instant; callee returns with retn 0x0c
		if (!s_collision.ReplaceCall(collisionCall, (UInt32)NativeCollisionHook)) return false;
		s_original = (NativeCollisionFn)s_collision.GetOverwrittenAddr();
		//0x94a344: e8 call to 0x620bc0 inside the engine collision, ecx camera phantom, start/end/contact, retn 0x0c
		if (s_sweepCall.ReplaceCall(sweepCall, (UInt32)NativeSweepHook))
			s_sweepOriginal = (NativeSweepFn)s_sweepCall.GetOverwrittenAddr();
		return s_sweepOriginal != nullptr;
	}

	unsigned EngineSteps() { return s_engineSteps; }
	unsigned ActorSkips() { return s_actorSkips; }

	void Reset()
	{
		++s_generation;
		s_state = {};
		s_pose = {};
		s_aim = {};
		s_sample = {};
		s_anchorValid = false;
		s_orbit = false;
		s_ignoreCount = 0;
	}

	const Sample& Read() { return s_sample; }


	static bool NativeSweep(PlayerCharacter::CameraCollision* collision,
		const NiVector3& from, const NiVector3& to, float& fraction, bool& hit)
	{
		unsigned generation = s_generation;
		ActorQuery actors;
		NiVector3 start = from, end = to;
		//a hit on the ridden craft is stepped past and the sweep resumed beyond it
		float base = 0;
		for (unsigned pass = 0; pass <= kIgnoredResweeps; pass++) {
			alignas(16) hkCdPoint contact = {};
			//0x620bc0 takes world game units, returns al, writes sorted sweep toi at contact+0x1c
			hit = ThisCall<bool>(0x620BC0, collision, &start, &end, &contact);
			if (generation != s_generation) return false;
			++s_sample.queries;
			float local = hit ? contact.point10.w : 1.0f;
			if (!std::isfinite(local) || local > 1) return false;
			local = std::fmax(0.0f, local);
			fraction = base + local * (1.0f - base);
			if (hit && !Ignored(contact.cdBody1) && !Ignored(contact.cdBody2)) s_sample.hitRef = HitReference(contact);
			if (!hit || pass == kIgnoredResweeps || !(Ignored(contact.cdBody1) || Ignored(contact.cdBody2))) break;
			float next = fraction + kResweepStep;
			if (next >= 1.0f) { hit = false; fraction = 1.0f; break; }
			start = { from.x + (to.x - from.x) * next, from.y + (to.y - from.y) * next, from.z + (to.z - from.z) * next };
			base = next;
			hit = false;
			fraction = 1.0f;
		}
		return std::isfinite(fraction) && fraction >= 0 && fraction <= 1;
	}

	using Point = CameraObstructionPolicy::Point;
	static Point PointOf(const NiVector3& p) { return {p.x, p.y, p.z}; }
	static NiVector3 VectorOf(Point p) { return {p.x, p.y, p.z}; }

	//the sdk collector omits addCdPoint's argument, slot 1 receives hkpCdPoint, not hkCdPoint
	struct SpaceCollector {
		const void* const* vtbl;
		float earlyOut = FLT_MAX;
		const hkpWorldObject* self;
		bool hit = false;
		unsigned ref = 0;
	};
	static_assert(offsetof(SpaceCollector, earlyOut) == 0x04);

	static void __fastcall CollectorDestroy(void*, void*, unsigned) {}
	static void __fastcall CollectorReset(void*, void*) {}

	static void __fastcall CollectSpace(SpaceCollector* collector, void*, const hkpCdPoint& point)
	{
		if (collector->hit) return;
		const hkCdBody* a = point.bodyA ? point.bodyA->GetRoot() : nullptr;
		const hkCdBody* b = point.bodyB ? point.bodyB->GetRoot() : nullptr;
		const hkCdBody* other = a && a->GetWorldObj() == collector->self ? b : a;
		if (other && other->GetWorldObj() == collector->self) return;
		if (other && ActorQueryActive()) {
			auto* ref = other->GetParentRef();
			if (ref && (Ridden() ? ref->IsActor() : ref->refID == s_actorOwner || ref->refID == s_anchorPlayer)) {
				++s_actorSkips;
				return;
			}
		}
		if (Ignored(other)) return;
		collector->hit = true;
		collector->ref = Reference(other);
	}

	static const void* const s_spaceVtable[] = {(void*)CollectorDestroy, (void*)CollectSpace, (void*)CollectorReset};

	struct SpaceQuery {
		bhkSimpleShapePhantom* phantom;
		hkpShapePhantom* object;
		hkVector4 saved;
		bool used = false;
		unsigned generation = s_generation;

		SpaceQuery(bhkSimpleShapePhantom* p, hkpWorldObject* o) : phantom(p), object((hkpShapePhantom*)o), saved(object->motionState.transform.translation) {}

		bool Cast(Point from, Point to, bool pointOnly)
		{
			if (generation != s_generation) return false;
			if (!Finite(VectorOf(from)) || !Finite(VectorOf(to))) return false;
			if (CameraObstructionPolicy::Length(to - from) < 0.01f) to.z += 0.07f;
			hkVector4 start;
			start.SetPS(_mm_div_ps(_mm_set_ps(0, from.z, from.y, from.x), _mm_set_ps1(HavokUnits::kGameUnitsPerPosition)));
			alignas(16) hkEdge input;
			input.point.SetPS(_mm_div_ps(_mm_set_ps(0, to.z, to.y, to.x), _mm_set_ps1(HavokUnits::kGameUnitsPerPosition)));
			input.epsilon0 = FLT_EPSILON;
			input.epsilon1 = DrivingCameraClearancePolicy::kSurfaceMargin / HavokUnits::kGameUnitsPerPosition;
			SpaceCollector cast{s_spaceVtable, FLT_MAX, object}, overlap{s_spaceVtable, FLT_MAX, object};
			ActorQuery actors;
			//0xc9eba0 locks the world and forwards cast/start collectors, the sdk wrapper omits the latter
			ThisCall<void>(0xC9EBA0, phantom, &start, &input, &cast, &overlap);
			if (generation != s_generation) return false;
			used = true;
			++s_sample.queries;
			if (!s_sample.hitRef) s_sample.hitRef = overlap.ref ? overlap.ref : cast.ref;
			return !overlap.hit && (pointOnly || !cast.hit);
		}

		bool ClearPoint(Point point) { return Cast(point, point, true); }
		bool ClearPath(Point from, Point to) { return Cast(from, to, false); }

		~SpaceQuery()
		{
			if (!used || generation != s_generation) return;
			Point position = {saved.x * HavokUnits::kGameUnitsPerPosition, saved.y * HavokUnits::kGameUnitsPerPosition, saved.z * HavokUnits::kGameUnitsPerPosition};
			Cast(position, position, true);
		}
	};

	bool HorseExitPath(PlayerCharacter* player, unsigned horse, const NiVector3& previous, const NiVector3& desired, const NiVector3& native)
	{
		if (GetCurrentThreadId() != s_thread || s_busy || !player || player != PlayerCharacter::GetSingleton()
			|| !horse || Ridden() || ExitHorse() != horse || *(const UInt8*)0x94A34E != 0x74) return false;
		auto* phantom = player->cameaCollision ? player->cameaCollision->phantom00 : nullptr;
		auto* object = phantom ? (hkpWorldObject*)phantom->refObject : nullptr;
		if (!object || !object->pWorld || !object->cdBody.shape || *(UInt32*)object->cdBody.shape != kVtbl_hkpSphereShape) return false;
		s_exitFrame = DrivablesFrame();
		unsigned generation = s_generation;
		Point last = PointOf(previous), end = PointOf(desired), target = PointOf(native);
		s_busy = true;
		bool clear;
		{
			SpaceQuery space(phantom, object);
			clear = space.ClearPoint(end) && space.ClearPath(target, end)
				&& (CameraObstructionPolicy::Length(last - end) < 0.01f || space.ClearPath(last, end));
		}
		s_busy = false;
		return clear && generation == s_generation && s_exitHorse == horse && !Ridden() && player == PlayerCharacter::GetSingleton();
	}

	bool HandoffPath(PlayerCharacter* player, const NiVector3& from, const NiVector3& to)
	{
		if (GetCurrentThreadId() != s_thread || s_busy || !player || player != PlayerCharacter::GetSingleton()
			|| !GetPlayerVehicle() || s_sample.owner != GetPlayerVehicle() || s_sample.frame != DrivablesFrame()
			|| (s_sample.status != Clear && s_sample.status != Retracted && s_sample.status != Holding && s_sample.status != Fallback)) return false;
		auto* phantom = player->cameaCollision ? player->cameaCollision->phantom00 : nullptr;
		auto* object = phantom ? (hkpWorldObject*)phantom->refObject : nullptr;
		if (!object || !object->pWorld || !object->cdBody.shape || *(UInt32*)object->cdBody.shape != kVtbl_hkpSphereShape) return false;
		s_busy = true;
		struct Scope {
			~Scope() { s_busy = false; }
		} scope;
		unsigned generation = s_generation, owner = GetPlayerVehicle();
		SpaceQuery space(phantom, object);
		bool clear = space.ClearPoint(PointOf(from)) && space.ClearPoint(PointOf(to)) && space.ClearPath(PointOf(from), PointOf(to));
		return clear && generation == s_generation && owner == GetPlayerVehicle() && player == PlayerCharacter::GetSingleton();
	}

	static NiMatrix33 LookRotation(Point direction)
	{
		float yaw = std::atan2(direction.x, direction.y), pitch = -std::atan2(direction.z, std::hypot(direction.x, direction.y));
		NiMatrix33 rotation, tilt;
		ThisCall<void>(kAddr_MatrixFromEuler, &rotation, 0.0f, 0.0f, yaw);
		ThisCall<void>(kAddr_MatrixFromEuler, &tilt, pitch, 0.0f, 0.0f);
		rotation.MultiplyMatrices(tilt);
		return NiMatrix33(rotation);
	}

	static void AimFinal(NiAVObject* camera, unsigned owner, unsigned frame, float dt, const NiVector3& position, const NiTransform* inverseParent)
	{
		if (!s_orbit || !Finite(s_mouseDirection) || !Finite(s_nativeLook)) return;
		Point mouse = PointOf(s_mouseDirection), oldDirection = PointOf(s_nativeLook) - PointOf(s_native);
		if (CameraObstructionPolicy::Length(mouse) < 1 || CameraObstructionPolicy::Length(oldDirection) < 1) return;
		NiVector3 look = VectorOf(PointOf(position) + mouse);
		ChaseOrbit::Aim(position, look, false);
		Point direction = CameraObstructionPolicy::Aim(s_aim, owner, frame, dt, mouse, PointOf(look) - PointOf(position));
		NiTransform old, inverseOld;
		old.rotate = LookRotation(oldDirection);
		old.translate = {0, 0, 0};
		old.scale = 1;
		old.GetInverse(inverseOld);
		NiMatrix33 rotation = LookRotation(direction);
		rotation.MultiplyMatrices(inverseOld.rotate);
		NiMatrix33 world(camera->m_transformLocal.rotate);
		if (camera->m_parent) {
			world = camera->m_parent->m_transformWorld.rotate;
			world.MultiplyMatrices(camera->m_transformLocal.rotate);
		}
		rotation.MultiplyMatrices(world);
		if (inverseParent) {
			NiMatrix33 local(inverseParent->rotate);
			local.MultiplyMatrices(rotation);
			rotation = local;
		}
		camera->m_transformLocal.rotate = rotation;
	}

	void Apply(PlayerCharacter* player, NiAVObject* camera, NiCamera* view,
		unsigned owner, unsigned frame, float dt,
		const hkpWorldObject* const* ignore, unsigned ignoreCount)
	{
		if (GetCurrentThreadId() != s_thread || s_busy) return;
		s_ignoreCount = 0;
		s_ignoreOwner = owner;
		s_ignoreFrame = frame;
		for (unsigned i = 0; ignore && i < ignoreCount && s_ignoreCount < kIgnoreMax; i++)
			if (ignore[i]) s_ignore[s_ignoreCount++] = Reference(&ignore[i]->cdBody);
		s_sample = {};
		s_sample.owner = owner;
		s_sample.frame = frame;
		if (!player || !camera || !view || !owner || !s_original) return;
		constexpr UInt8 kJumpIfZero = 0x74;
		//jip toggles this native collision branch to jmp; unknown replacements retain ownership
		if (*(const UInt8*)0x94A34E != kJumpIfZero) {
			s_state = {};
			s_pose = {};
			s_aim = {};
			s_sample.status = ExternalCollisionPolicy;
			return;
		}
		if (!s_anchorValid || s_anchorPlayer != player->refID || s_anchorOwner != owner || s_anchorFrame != frame) {
			s_sample.status = MissingAnchor;
			s_state.clearTime = 0;
			return;
		}
		NiVector3 desired = camera->m_transformLocal.translate;
		NiTransform inverse;
		bool parented = camera->m_parent != nullptr;
		if (parented) {
			NiTransform& parent = camera->m_parent->m_transformWorld;
			if (!std::isfinite(parent.scale) || std::fabs(parent.scale) < 0.0001f) {
				s_sample.status = InvalidQuery;
				return;
			}
			desired.SetPS((parent.rotate * desired.PS()) * _mm_set_ps1(parent.scale)
				+ parent.translate.PS());
			parent.GetInverse(inverse);
		}
		if (!Finite(desired)) { s_sample.status = InvalidQuery; return; }
		PlayerCharacter::CameraCollision* collision = player->cameaCollision;
		bhkSimpleShapePhantom* phantom = collision ? collision->phantom00 : nullptr;
		hkpWorldObject* object = phantom ? (hkpWorldObject*)phantom->refObject : nullptr;
		hkpShape* shape = object ? object->cdBody.shape : nullptr;
		if (!object || !object->pWorld || !shape || *(UInt32*)shape != kVtbl_hkpSphereShape) {
			s_sample.status = MissingQuery;
			s_state.clearTime = 0;
			return;
		}
		float radius = ((hkpSphereShape*)shape)->radius * HavokUnits::kGameUnitsPerPosition;
		const NiFrustum& frustum = view->frustum;
		float nearRadius = DrivingCameraClearancePolicy::NearPlaneRadius(frustum.viewPort.l,
			frustum.viewPort.r, frustum.viewPort.t, frustum.viewPort.b, frustum.dNear, frustum.ortho);
		s_sample.sphereRadius = radius;
		s_sample.nearRadius = nearRadius;
		if (!std::isfinite(radius) || nearRadius <= 0 || radius < nearRadius) {
			s_sample.status = UnsupportedFrustum;
			s_state.clearTime = 0;
			return;
		}
		NiVector3 delta = { desired.x - s_anchor.x, desired.y - s_anchor.y, desired.z - s_anchor.z };
		float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
		s_sample.desired = s_sample.published = distance;
		if (!std::isfinite(distance) || distance < 0.01f) return;
		Point anchor = PointOf(s_anchor);
		Point requested = PointOf(s_requested) + PointOf(desired) - PointOf(s_native);
		float requestedDistance = CameraObstructionPolicy::Length(requested - anchor);
		if (!std::isfinite(requestedDistance)) return;
		s_sample.requested = requestedDistance;
		s_sample.nativeDistance = CameraObstructionPolicy::Length(PointOf(s_native) - anchor);
		s_sample.nativeHitRef = s_nativeHitRef;
		if (s_pose.owner != owner || !CameraObstructionPolicy::Current(s_pose, owner, anchor)) s_pose = {};
		s_busy = true;
		struct Scope {
			~Scope() { s_busy = false; }
		} scope;
		unsigned generation = s_generation;
		SpaceQuery space(phantom, object);
		float fraction = 1;
		bool hit = false;
		bool complete = NativeSweep(collision, s_anchor, desired, fraction, hit);
		if (generation != s_generation) return;
		s_sample.fraction = fraction;
		bool blocked = complete && hit && fraction <= 0;
		bool obstruction = hit || distance + DrivingCameraClearancePolicy::kSurfaceMargin < requestedDistance;
		if (complete && !blocked && obstruction && distance < radius * 2) blocked = !space.ClearPoint(anchor);
		Point result = PointOf(desired);
		bool verified = false;
		if (blocked) {
			verified = CameraObstructionPolicy::Fallback(s_pose, owner, anchor, requested, radius, space, result);
			s_sample.status = verified ? Fallback : StartBlocked;
		} else if (complete) {
			float safeDistance = hit ? std::fmax(0.0f, distance * fraction - DrivingCameraClearancePolicy::kSurfaceMargin) : distance;
			float published = DrivingCameraClearancePolicy::Advance(s_state, owner, frame, dt,
				std::fmax(distance, requestedDistance), safeDistance, true, obstruction);
			result = anchor + PointOf(delta) * (published / distance);
			float checkFraction = 1;
			bool checkHit = false;
			verified = published >= distance || (NativeSweep(collision, s_anchor, VectorOf(result), checkFraction, checkHit) && !checkHit);
			if (verified) {
				if (obstruction) s_pose.clearTime = 0;
				result = CameraObstructionPolicy::Recover(s_pose, owner, frame, dt, anchor, result, space);
				s_sample.status = obstruction ? Retracted : s_state.constrained || s_pose.displaced ? Holding
																									: Clear;
			} else s_sample.status = InvalidQuery;
		} else s_sample.status = InvalidQuery;
		if (generation != s_generation || owner != GetPlayerVehicle() || player != PlayerCharacter::GetSingleton()) return;
		if (!verified) result = PointOf(desired);
		float published = CameraObstructionPolicy::Length(result - anchor);
		//native retraction and failed queries must not leave the old, longer recovery distance behind
		if (blocked || !verified) s_state = {owner, frame, published, 0, true, true};
		else s_state.distance = published;
		if (verified) CameraObstructionPolicy::Remember(s_pose, owner, frame, anchor, result, blocked);
		else s_pose = {};
		NiVector3 corrected = VectorOf(result);
		AimFinal(camera, owner, frame, dt, corrected, parented ? &inverse : nullptr);
		if (parented)
			corrected.SetPS((inverse.rotate * corrected.PS()) * _mm_set_ps1(inverse.scale) + inverse.translate.PS());
		if (Finite(corrected)) camera->m_transformLocal.translate = corrected;
		else {
			s_sample.status = InvalidQuery;
			return;
		}
		s_sample.published = published;
	}
}
