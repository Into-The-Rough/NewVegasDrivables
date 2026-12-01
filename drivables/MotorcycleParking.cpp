#ifndef MOTORCYCLE_PARKING_TEST
#include "VehicleProfiles.h"
#include "internal/prefix.h"
#include "nvse/PluginAPI.h"
#include "drivables/Config.h"
#include "dynamics/TumbleCore.h"
#include "dynamics/TyrePatch.h"
#include "dynamics/SkidMarks.h"
#include "audio/FnvImpactBackend.h"
#include "drivables/CoreState.h"
#include "drivables/HavokPhysics.h"
#include "drivables/OneBody.h"
#include "drivables/SceneApi.h"
#include "drivables/ParkedVehicles.h"
#include "drivables/FlightQuery.h"
#include "drivables/HullClearance.h"
#include "drivables/MotorcycleParking.h"
#include "drivables/PuncturedTyre.h"
#include "drivables/Log.h"
#include "dynamics/MotorcycleStance.h"

static float TyreDropWorld(TESObjectREFR* vehicle, unsigned tyre)
{
	static NiFixedString names[2] = {NiFixedString::Intern("WheelFL"), NiFixedString::Intern("WheelRL")};
	NiNode* root = vehicle && tyre < 2 ? vehicle->GetRefNiNode() : nullptr;
	NiAVObject* wheel = root ? root->GetObjectByName(&names[tyre]) : nullptr;
	if (!wheel) return 0;
	float drop = Drivables::PuncturedTyre::CurrentDrop(wheel) * wheel->m_transformWorld.scale;
	return std::isfinite(drop) && drop > 0 ? drop : 0;
}

static float HullRestWorld(TESObjectREFR* vehicle)
{
	Drivables::Config* profile = vehicle ? Drivables::ProfileForForm(Drivables::OneBody::ProfileFormForRef(vehicle)) : nullptr;
	return profile ? Drivables::HullClearance::Measure(vehicle, *profile) : 0;
}
#else
float TyreDropWorld(TESObjectREFR* vehicle, unsigned tyre);
float HullRestWorld(TESObjectREFR* vehicle);
#endif

namespace Drivables::MotorcycleParking {
#ifndef MOTORCYCLE_PARKING_TEST
	//tyre contacts in hull space under the front and rear wheel nodes, none for anything with a second track or a bare marker
	static unsigned WheelContacts(TESObjectREFR* vehicle, float (&out)[3][3])
	{
		Config* profile = vehicle ? ProfileForForm(OneBody::ProfileFormForRef(vehicle)) : nullptr;
		NiNode* root = vehicle ? vehicle->GetRefNiNode() : nullptr;
		if (!profile || !root || !UsesTyreContact(*profile)) return 0;
		static NiFixedString names[4] = {NiFixedString::Intern("WheelFL"), NiFixedString::Intern("WheelRL"),
			NiFixedString::Intern("WheelFR"), NiFixedString::Intern("WheelRR")};
		if (root->GetObjectByName(&names[2]) || root->GetObjectByName(&names[3])) return 0;
		for (unsigned i = 0; i < 2; ++i) {
			NiAVObject* wheel = root->GetObjectByName(&names[i]);
			//an empty wheel node is a dynamics marker with no tyre under it
			NiNode* carrier = wheel ? wheel->GetNiNode() : nullptr;
			if (!carrier || !carrier->m_children.Size() || !carrier->m_children.data) return 0;
			const NiVector3& at = wheel->WorldTranslate();
			const NiVector3& hub = root->WorldTranslate();
			NiVector3 local = WorldDeltaToLocal(root, NiVector3(at.x - hub.x, at.y - hub.y, at.z - hub.z));
			float radius = (i ? profile->wheelRadR : profile->wheelRadF) * wheel->m_transformWorld.scale;
			if (!std::isfinite(local.x) || !std::isfinite(local.y) || !std::isfinite(local.z) || !(radius > 0)) return 0;
			out[i][0] = local.x;
			out[i][1] = local.y;
			out[i][2] = local.z - radius;
		}
		return 2;
	}
#else
	static unsigned WheelContacts(TESObjectREFR*, float (&)[3][3]) { return 0; }
#endif
	//a profile with an authored stand keeps its three contacts, any other two wheeler rests on its tyres alone
	static unsigned SupportContacts(TESObjectREFR* vehicle, float (&out)[3][3])
	{
		unsigned low = BuiltinVehicleLow(OneBody::ProfileFormForRef(vehicle));
		if (MotorcycleStance::SupportsProfile(low)) {
			const auto& table = MotorcycleStance::Contacts(low);
			for (unsigned i = 0; i < 3; ++i)
				for (unsigned a = 0; a < 3; ++a) out[i][a] = table[i][a];
			return 3;
		}
		return WheelContacts(vehicle, out);
	}
	static bool TwoWheeler(TESObjectREFR* vehicle)
	{
		float contacts[3][3];
		return SupportContacts(vehicle, contacts) >= 2;
	}
}

namespace Drivables::MotorcycleParking
{
	constexpr unsigned kCapacity = 256;
	struct Pose { float position[3] = {}, rotation[4] = {0,0,0,1}; };
	struct State { UInt32 id = 0; Pose neutral, parked; };
	static State s_states[kCapacity];
	static State* Find(unsigned id, bool create = false)
	{
		if (!id) return nullptr;
		State* empty = nullptr;
		for (auto& s : s_states) {
			if (s.id == id) return &s;
			if (!s.id && !empty) empty = &s;
		}
		if (create && empty) { empty->id = id; return empty; }
		return nullptr;
	}
	static bool Eligible(TESObjectREFR* vehicle)
	{
		return vehicle && !vehicle->IsDeleted() && !vehicle->GetDisabled()
			&& OneBody::IsHull(vehicle->refID) && TwoWheeler(vehicle);
	}
	static TESObjectREFR* Resolve(unsigned id)
	{
		auto f = id ? LookupForm(id) : nullptr;
		auto ref = f && f->typeID == kFormType_TESObjectREFR ? (TESObjectREFR*)f : nullptr;
		return Eligible(ref) ? ref : nullptr;
	}
	//a stand wants near level ground, tyres alone rest on any slope the recovery would seat a vehicle on
	static float SlopeLimit(bool stand)
	{
		return stand ? MotorcycleStance::kMaximumSlope : RecoveryPlacement::kMaximumTilt;
	}
	bool Ground(TESObjectREFR* vehicle, const NiVector3& point, float& z, bool stand)
	{
		float minimumNormal = stand ? .97f : cosf(SlopeLimit(false));
		float window = stand ? 18.0f : 45.0f;
		int material = -1;
		NiVector3 normal;
		TESForm* base = nullptr;
		if (!vehicle || !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) return false;
		return ProbeGround(point.x, point.y, point.z + 45, VehicleFilterInfo(vehicle, 37), &z,
				   &material, &base, vehicle, PlayerCharacter::GetSingleton(), nullptr, nullptr, &normal)
			&& material != 8 && (!base || !base->IsActor()) && std::isfinite(z)
			&& std::isfinite(normal.z) && normal.z >= minimumNormal && fabsf(z - point.z) <= window;
	}
	void Present(TESObjectREFR* vehicle)
	{
		if (!Eligible(vehicle)) return;
		unsigned id = vehicle->refID;
		bool down = Find(vehicle->refID) != nullptr;
		static NiFixedString names[2] = {NiFixedString::Intern("DrvMotorcycleStandUp"),
			NiFixedString::Intern("DrvMotorcycleStandDown")};
		for (unsigned i = 0; i < 2; ++i) {
			vehicle = Resolve(id);
			auto root = vehicle ? vehicle->GetRefNiNode() : nullptr;
			if (!root) return;
			auto node = root->GetObjectByName(&names[i]);
			bool hidden = i ? !down : down;
			if (node && bool(node->m_flags & 1) != hidden) {
				node->SetHidden(hidden);
				UpdateSceneObject((UInt8*)node);
			}
		}
	}
	void Forget(unsigned id) { if (auto s = Find(id)) *s = {}; }
	void Reset() { for (auto& s : s_states) s = {}; }
	static bool Clear(TESObjectREFR* vehicle, const Pose& pose, unsigned riderID = 0)
	{
		HavokBody::Rotation q = {pose.rotation[0],pose.rotation[1],pose.rotation[2],pose.rotation[3]};
		float matrix[9];
		HavokBody::MatrixFromRotation(q,matrix);
		hkMatrix3x4 rotation;
		for (unsigned c=0;c<3;++c) {
			for (unsigned r=0;r<3;++r) rotation.cr[c][r]=matrix[r*3+c];
			rotation.cr[c][3]=0;
		}
		FlightQuery::Params params;
		//a delivered hull is parked and grouped zero, the righting mode lets the cast exclude it by ref
		params.strictRecovery = params.parkedRighting = true;
		params.rotation = &rotation;
		params.excludeRefID[0] = vehicle->refID;
		auto pc = PlayerCharacter::GetSingleton();
		params.excludeRefID[1] = pc ? pc->refID : 0;
		params.excludeRefID[2] = riderID;
		FlightShell::CastRequest request;
		request.kind = FlightShell::kCastOverlapVerify;
		request.shape = FlightShell::kShapeExactLive;
		request.useLiveOrientation = false;
		request.startPos = request.endPos = {pose.position[0],pose.position[1],pose.position[2]};
		FlightShell::CastResult result;
		bool ran = FlightQuery::Execute(vehicle, request, result, params);
		bool clear = ran && result.valid && !result.startOverlap && !result.hasObstruction && !result.trafficVeto;
		if (!clear)
			Log("motorcycle: pose blocked %08X at %.1f/%.1f/%.1f, ran %u valid %u overlap %u obstruction %u traffic %u start %08X obstructed by %08X traffic ref %08X reject %02X layers %08X hit at %.1f/%.1f/%.1f",
				vehicle->refID, pose.position[0], pose.position[1], pose.position[2], ran ? 1u : 0,
				result.valid ? 1u : 0, result.startOverlap ? 1u : 0, result.hasObstruction ? 1u : 0,
				result.trafficVeto ? 1u : 0, result.startRefID, result.obstructionRefID, result.trafficRefID,
				result.rejectMask, result.layerMask, result.startPoint.x, result.startPoint.y, result.startPoint.z);
		return clear;
	}
	static bool SetPose(TESObjectREFR* vehicle, const Pose& pose)
	{
		unsigned id = vehicle->refID;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto expected = HkResolveBody(vehicle,&wrapper,&root);
		if (!expected || !wrapper || !root || !root->m_collisionObject) return false;
#ifndef MOTORCYCLE_PARKING_TEST
		//a parked body only follows its node, a driven one takes the pose directly
		if (((hkpRigidBody*)expected)->motion.type == hkpMotion::kMotionType_KeyframedRigid)
			return OneBody::Pose(vehicle, NiVector3(pose.position[0], pose.position[1], pose.position[2]), pose.rotation);
#endif
		hkVector4 at(pose.position[0]/kGameUnitsPerHavok,pose.position[1]/kGameUnitsPerHavok,
			pose.position[2]/kGameUnitsPerHavok,0);
		hkQuaternion q(pose.rotation[0],pose.rotation[1],pose.rotation[2],pose.rotation[3]);
		((bhkRigidBody*)wrapper)->SetPositionAndRotation(&at,&q);
		vehicle = Resolve(id);
		if (!vehicle || HkResolveBody(vehicle,&wrapper,&root) != expected || !root || !root->m_collisionObject) return false;
		root->m_collisionObject->CollisionObjTransformToTargetNode();
		vehicle = Resolve(id);
		if (!vehicle || HkResolveBody(vehicle,&wrapper,&root) != expected || !root) return false;
		vehicle->position = {pose.position[0],pose.position[1],pose.position[2]};
		vehicle->rotation = SceneWorldAngles(root->WorldRotate());
		return true;
	}
	struct Stance {
		float pitch = 0, roll = 0, z = 0, heights[3] = {}, offsets[3][3] = {};
		bool stand = false;
	};
	static constexpr float kNoDrop[2]={0,0};
	static const char* s_fitWhy = "";
	static bool FitStance(TESObjectREFR* vehicle, const float origin[3], float heading,
		const float drop[2], Stance& out)
	{
		s_fitWhy = "no tyre contacts";
		float pitch=0,roll=0,z=origin[2];
		float contacts[3][3];
		unsigned count = SupportContacts(vehicle, contacts);
		if (count < 2) return false;
		bool stand = count == 3;
		hkMatrix3x4 rotation;
		float (&heights)[3]=out.heights;
		float (&offsets)[3][3]=out.offsets;
		for (unsigned pass=0;pass<4;++pass) {
			s_fitWhy = "slope past the limit";
			if (!MotorcycleStance::Rotation(heading, pitch, roll, stand, rotation.cr, SlopeLimit(stand))) return false;
			float x[3],y[3];
			for (unsigned i = 0; i < count; ++i) {
				for (unsigned a=0;a<3;++a) {
					offsets[i][a]=0;
					for (unsigned c = 0; c < 3; ++c) offsets[i][a] += rotation.cr[c][a] * contacts[i][c];
				}
				NiVector3 point(origin[0]+offsets[i][0],origin[1]+offsets[i][1],z+offsets[i][2]);
				if (!Ground(vehicle, point, heights[i], stand)) {
					s_fitWhy = i ? i == 1 ? "no ground under the rear tyre" : "no ground under the stand" : "no ground under the front tyre";
					return false;
				}
				//a flat tread sits that much nearer its axle, the stand foot follows the tyre line so a flat sinks the bike without steepening its lean
				float along = (contacts[i][0] - contacts[1][0]) / (contacts[0][0] - contacts[1][0]);
				heights[i]-=drop[1]+(drop[0]-drop[1])*along;
				x[i]=offsets[i][0]*sinf(heading)+offsets[i][1]*cosf(heading);
				y[i]=-offsets[i][0]*cosf(heading)+offsets[i][1]*sinf(heading);
			}
			//two tyres fix the pitch alone, a third point beside the front one holds the roll at zero
			if (!stand) {
				offsets[2][0] = offsets[0][0] - 100 * cosf(heading);
				offsets[2][1] = offsets[0][1] + 100 * sinf(heading);
				offsets[2][2] = offsets[0][2];
				heights[2] = heights[0];
				x[2] = x[0];
				y[2] = y[0] + 100;
			}
			s_fitWhy = "ground steeper than the limit";
			if (!MotorcycleStance::Fit(x, y, heights, pitch, roll, SlopeLimit(stand))) return false;
			z=0;
			for (unsigned i=0;i<3;++i) z+=(heights[i]-offsets[i][2])/3;
		}
		for (unsigned i=0;i<3;++i) if (fabsf(z+offsets[i][2]-heights[i]) > 1.5f) { Log("motorcycle: support residual %.2f pitch %.3f roll %.3f z %.3f h %.3f offset %.3f/%.3f/%.3f",z+offsets[i][2]-heights[i],pitch,roll,z,heights[i],offsets[i][0],offsets[i][1],offsets[i][2]); return false; }
		out.pitch = pitch;
		out.roll = roll;
		out.z = z;
		out.stand = stand;
		return true;
	}
	bool Settle(TESObjectREFR* vehicle)
	{
		if (!Eligible(vehicle)) return false;
		auto slot=Find(vehicle->refID);
		if (!slot) return false;
		State state=*slot;
		float drop[2]={TyreDropWorld(vehicle,0),TyreDropWorld(vehicle,1)};
		float matrix[9];
		HavokBody::MatrixFromRotation({state.neutral.rotation[0],state.neutral.rotation[1],
			state.neutral.rotation[2],state.neutral.rotation[3]},matrix);
		float heading=atan2f(matrix[0],matrix[3]);
		Stance stance;
		if (!FitStance(vehicle,state.parked.position,heading,drop,stance)) return false;
		hkMatrix3x4 rotation;
		if (!MotorcycleStance::Rotation(heading, stance.pitch, stance.roll, stance.stand, rotation.cr, SlopeLimit(stance.stand))) return false;
		hkQuaternion q; q=rotation;
		Pose pose={{state.parked.position[0],state.parked.position[1],stance.z},{q.x,q.y,q.z,q.w}};
		if (fabsf(pose.position[2]-state.parked.position[2]) < .05f) return true;
		if (!SetPose(vehicle,pose)) return false;
		if (auto current=Find(state.id)) current->parked=pose;
		Log("motorcycle: settled %08X on tyres %.2f/%.2f, z %.2f to %.2f",state.id,drop[0],drop[1],
			state.parked.position[2],stance.z);
		return true;
	}
	static bool AtRest(const hkpRigidBody* body, NiAVObject* root, float& speed, float& angular)
	{
		const auto& v = body->motion.linVelocity;
		const auto& a = body->motion.angVelocity;
		speed = sqrtf(v.x * v.x + v.y * v.y + v.z * v.z) / (kHavokPerGameVel * 70);
		angular = sqrtf(a.x * a.x + a.y * a.y + a.z * a.z);
		return std::isfinite(speed) && speed <= MotorcycleStance::kStopSpeed && std::isfinite(angular)
			&& angular <= MotorcycleStance::kStopTurn && !(root->WorldRotate().cr[2][2] < .94f);
	}
	bool Standing(TESObjectREFR* vehicle)
	{
		if (!Eligible(vehicle) || !vehicle->parentCell) return false;
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(vehicle, &wrapper, &root);
		float speed = 0, angular = 0, contacts[3][3];
		if (!body || !root || !body->pWorld || !AtRest(body, root, speed, angular)
			|| SupportContacts(vehicle, contacts) < 2) return false;
		const auto& at = body->motion.motionState.transform;
		for (unsigned i = 0; i < 2; ++i) {
			//hkMatrix3x4 is column major, column c is the hull's axis c in world space
			float offset[3] = {};
			for (unsigned a = 0; a < 3; ++a)
				for (unsigned c = 0; c < 3; ++c) offset[a] += at.rotation.cr[c][a] * contacts[i][c];
			NiVector3 point(at.translation.x * kGameUnitsPerHavok + offset[0], at.translation.y * kGameUnitsPerHavok + offset[1],
				at.translation.z * kGameUnitsPerHavok + offset[2]);
			float ground = 0;
			if (!Ground(vehicle, point, ground, false) || !MotorcycleStance::OnGround(ground - point.z)) return false;
		}
		return true;
	}
	static bool Fit(TESObjectREFR* vehicle)
	{
		UInt8* wrapper = nullptr;
		NiAVObject* root = nullptr;
		auto body = (hkpRigidBody*)HkResolveBody(vehicle,&wrapper,&root);
		if (!body || !wrapper || !root || !body->pWorld
			|| fabsf(root->m_transformWorld.scale-1) > .001f) return false;
		float speed = 0, angular = 0;
		if (!AtRest(body, root, speed, angular)) {
			Log("motorcycle: stance refused %08X, speed %.2f angular %.2f up %.2f", vehicle->refID, speed, angular, root->WorldRotate().cr[2][2]);
			return false;
		}
		float contacts[3][3];
		unsigned count = SupportContacts(vehicle, contacts);
		if (count < 2) {
			Log("motorcycle: stance refused %08X, no tyre contacts", vehicle->refID);
			return false;
		}
		static NiFixedString standName = NiFixedString::Intern("DrvMotorcycleStandDown");
		if (count == 3 && !root->GetObjectByName(&standName)) {
			Log("motorcycle: stance refused %08X, no stand node", vehicle->refID);
			return false;
		}
		State candidate;
		candidate.id=vehicle->refID;
		const auto& p=body->motion.motionState.transform.translation;
		float origin[3]={p.x*kGameUnitsPerHavok,p.y*kGameUnitsPerHavok,p.z*kGameUnitsPerHavok};
		float heading=atan2f(root->WorldRotate().cr[0][0],root->WorldRotate().cr[1][0]);
		float drop[2]={TyreDropWorld(vehicle,0),TyreDropWorld(vehicle,1)};
		Stance level, parked;
		if (!FitStance(vehicle, origin, heading, kNoDrop, level)) {
			Log("motorcycle: stance refused %08X, no level fit, %s", vehicle->refID, s_fitWhy);
			return false;
		}
		if (drop[0] > 0 || drop[1] > 0) {
			if (!FitStance(vehicle, origin, heading, drop, parked)) {
				Log("motorcycle: stance refused %08X, no parked fit, %s", vehicle->refID, s_fitWhy);
				return false;
			}
		} else parked = level;
		float rise = level.z - origin[2];
		float hullRest = rise > MotorcycleStance::kRestReach ? HullRestWorld(vehicle) : 0;
		if (!MotorcycleStance::WithinRest(rise, hullRest)) {
			Log("motorcycle: stance refused %08X, ground %.1f from the body, hull %.1f above its tyres", vehicle->refID, rise, hullRest);
			return false;
		}
		hkMatrix3x4 rotation;
		if (!MotorcycleStance::Rotation(heading, parked.pitch, parked.roll, parked.stand, rotation.cr, SlopeLimit(parked.stand))) return false;
		hkQuaternion q; q=rotation;
		candidate.parked={{origin[0],origin[1],parked.z},{q.x,q.y,q.z,q.w}};
		if (!MotorcycleStance::Rotation(heading, level.pitch, level.roll, false, rotation.cr, SlopeLimit(level.stand))) return false;
		q=rotation;
		//the tyres share the same datum; discard the stand's authored extension for neutral
		float x0=level.offsets[0][0]*sinf(heading)+level.offsets[0][1]*cosf(heading);
		float y0=-level.offsets[0][0]*cosf(heading)+level.offsets[0][1]*sinf(heading);
		float planeZ=level.heights[0]-tanf(level.pitch)*x0-tanf(level.roll)*y0;
		float neutralZ = planeZ - contacts[0][2] / rotation.cr[2][2];
		candidate.neutral={{origin[0],origin[1],neutralZ},{q.x,q.y,q.z,q.w}};
		if (!Clear(vehicle, candidate.parked) || !Clear(vehicle, candidate.neutral)) {
			Log("motorcycle: stance refused %08X, pose blocked, origin %.1f level %.2f pitch %.3f contacts %.1f/%.1f/%.1f %.1f/%.1f/%.1f",
				vehicle->refID, origin[2], level.z, level.pitch, contacts[0][0], contacts[0][1], contacts[0][2],
				contacts[1][0], contacts[1][1], contacts[1][2]);
			return false;
		}
		auto slot=Find(candidate.id,true);
		if (!slot) return false;
		*slot=candidate;
		ResetParkedPoseChannels(vehicle);
		if (!SetPose(vehicle,candidate.parked)) { Forget(candidate.id); return false; }
		Present(Resolve(candidate.id));
		Log("motorcycle: parked %08X pitch %.3f roll %.3f tyres %.2f/%.2f",candidate.id,parked.pitch,parked.roll,drop[0],drop[1]);
		return true;
	}
	bool Park(TESObjectREFR* vehicle)
	{
		if (!Eligible(vehicle) || Find(vehicle->refID) || !vehicle->parentCell
			|| !s_driving || s_vehRefID != vehicle->refID || s_mountPhase != 2
			|| s_cur->passiveMotion || s_airborne || s_rollover || s_hkRollover.active
			|| s_impactBailoutPending || s_balanceBailoutPending || OneBody::Health(vehicle->refID) <= 0) return false;
		return Fit(vehicle);
	}
	//a hull placed by delivery takes its stance with no ride to dismount from
	bool Seat(TESObjectREFR* vehicle)
	{
		if (!Eligible(vehicle) || !vehicle->parentCell || OneBody::Health(vehicle->refID) <= 0) return false;
		Forget(vehicle->refID);
		return Fit(vehicle);
	}
	bool Mount(TESObjectREFR* vehicle, unsigned riderID)
	{
		if (!Eligible(vehicle)) return true;
		auto slot=Find(vehicle->refID);
		if (!slot) return true;
		State state=*slot;
		//a moved or crashed bike no longer owns the remembered parking pose
		for (unsigned i=0;i<3;++i) if (!std::isfinite((&vehicle->position.x)[i])
			|| fabsf((&vehicle->position.x)[i]-state.parked.position[i]) > 4) {
			Forget(state.id); Present(vehicle); return true;
		}
		if (!Clear(vehicle, state.neutral, riderID) || !SetPose(vehicle, state.neutral)) return false;
		Forget(state.id);
		if (auto current=Resolve(state.id)) ResetParkedPoseChannels(current);
		Present(Resolve(state.id));
		Log("motorcycle: neutral mount datum restored %08X",state.id);
		return true;
	}
	void Save(NVSESerializationInterface* ser)
	{
		if (!ser || !ser->OpenRecord('DMPS',1)) return;
		unsigned count=0; for (const auto& s:s_states) if (s.id) ++count;
		ser->WriteRecord32(count);
		for (const auto& s:s_states) if (s.id) {
			ser->WriteRecord32(s.id);
			ser->WriteRecordData(&s.neutral,sizeof(Pose));
			ser->WriteRecordData(&s.parked,sizeof(Pose));
		}
	}
	void Load(NVSESerializationInterface* ser,unsigned version,unsigned length)
	{
		if (!ser || version!=1 || length<4) return;
		unsigned count=ser->ReadRecord32();
		if (count>kCapacity || length!=4+count*(4+2*sizeof(Pose))) return;
		for (unsigned i=0;i<count;++i) {
			State s; unsigned saved=ser->ReadRecord32();
			if (ser->ReadRecordData(&s.neutral,sizeof(Pose))!=sizeof(Pose)
				|| ser->ReadRecordData(&s.parked,sizeof(Pose))!=sizeof(Pose)) return;
			bool valid=true;
			for (const Pose* p:{&s.neutral,&s.parked}) {
				for (float f:p->position) if (!std::isfinite(f) || fabsf(f)>10000000) valid=false;
				float norm=0; for (float f:p->rotation) norm+=f*f;
				if (!std::isfinite(norm) || fabsf(norm-1)>.01f) valid=false;
			}
			for (unsigned axis=0;axis<3;++axis)
				if (fabsf(s.neutral.position[axis]-s.parked.position[axis]) > (axis==2 ? 30.f : .01f)) valid=false;
			if (valid && ser->ResolveRefID(saved,&s.id) && s.id)
				if (auto slot=Find(s.id,true)) *slot=s;
		}
	}
}
