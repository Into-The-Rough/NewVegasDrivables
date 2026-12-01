#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "BumperProbe.h"
#include "CarCrushClimb.h"
#include "RoadsideDestruction.h"
#include "Log.h"
#include <cmath>
namespace Drivables::BumperProbe
{
	static NiVector3 Travel(const SceneQueries::Context& queries, const Frame& frame)
	{
		NiVector3 travel = { frame.sinHeading * frame.direction, frame.cosHeading * frame.direction, 0 };
		if (!queries.driveBody) return travel;
		const hkVector4& velocity = ((hkpRigidBody*)queries.driveBody)->motion.linVelocity;
		float length = sqrtf(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
		if (!(length > 1.0e-4f)) return travel;
		return { velocity.x / length, velocity.y / length, velocity.z / length };
	}

	//speed into the struck face along the body's own travel, the probe pitch follows the road not the motion
	static float ClosingSpeed(float speed, const NiVector3& travel, const NiVector3& ray, const NiVector3& normal)
	{
		float length = sqrtf(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
		if (!(length > 0)) return speed;
		if (ray.x * normal.x + ray.y * normal.y + ray.z * normal.z > 0) length = -length;
		float into = -(travel.x * normal.x + travel.y * normal.y + travel.z * normal.z) / length;
		return into > 0 ? speed * into : 0;
	}

	static float s_faceLogWait = 0;

	void Scan(Sweep& sweep, TESObjectREFR* veh, const Config& c,
		const SceneQueries::Context& queries, UInt32 fi, HoverGlide::State& glide,
		const HoverGlideRuntime::Gate& hoverGlideGate, UInt32& actorRejects, Frame frame)
	{
		auto ray = [&](float x0, float y0, float z0, float x1, float y1, float z1,
			UInt32 filter, float* fraction, UInt32* actor = nullptr,
			TESObjectREFR** owner = nullptr, int* material = nullptr, UInt8** body = nullptr,
			NiVector3* normal = nullptr, bool* support = nullptr) {
			return SceneQueries::ProbeRay(queries,
				{{x0,y0,z0},{x1,y1,z1},filter}, {fraction,actor,owner,material,body,normal,nullptr,support});
		};
		NiVector3 travel = Travel(queries, frame);
		if (!frame.ai && s_faceLogWait > 0) s_faceLogWait -= frame.dt;
		bool forwardProbe = frame.direction > 0;
		//rays pitch with the body RELATIVE to the slope: absolute body pitch on a steady
		//descent points them into the ground and the road reads as a wall (yaw kicks)
		float bodyP = (frame.pitch * 0.01745329f - frame.planePitch) * frame.direction;
		float cp2 = cosf(bodyP), sp2 = sinf(bodyP);
		sweep.bx = frame.sinHeading * frame.direction * cp2; sweep.by = frame.cosHeading * frame.direction * cp2; sweep.bz = sp2;
		sweep.lx = -frame.cosHeading; sweep.ly = frame.sinHeading;
		float pfx = forwardProbe ? c.probeFwdX : -c.probeRearX;
		sweep.pfz = forwardProbe ? c.probeFwdZ : c.probeRearZ;
		//the rays start at the bumper on the tilted body, a level offset sinks inside a steep deck
		float bodyPitch = frame.pitch * 0.01745329f;
		float cp = cosf(bodyPitch), sp = sinf(bodyPitch);
		float along = frame.direction * pfx;
		sweep.ox = veh->position.x + frame.sinHeading * (cp * along - sp * sweep.pfz);
		sweep.oy = veh->position.y + frame.cosHeading * (cp * along - sp * sweep.pfz);
		sweep.oz = veh->position.z + sp * along + cp * sweep.pfz;
		sweep.reach = 108.0f; sweep.castLen = 160.0f;
		float frac;
		sweep.halfWidth = c.probeHalfWidth;
		if (sweep.halfWidth < 0) sweep.halfWidth = 0;
		else if (sweep.halfWidth > 180.0f) sweep.halfWidth = 180.0f;
		sweep.height = c.probeHeight;
		if (sweep.height < 8.0f) sweep.height = 8.0f;
		else if (sweep.height > 100.0f) sweep.height = 100.0f;
		sweep.depthTolerance = c.probeDepthTolerance;
		if (sweep.depthTolerance < 4.0f) sweep.depthTolerance = 4.0f;
		else if (sweep.depthTolerance > 80.0f) sweep.depthTolerance = 80.0f;
		sweep.wallColumns = sweep.halfWidth > 40.0f ? 5 : 3;
		UInt32 destroyedRefs[5] = {};
		sweep.destroyedCount = 0;
		sweep.impactEnergyKJ = 0.5f * c.mass * frame.absoluteSpeed * frame.absoluteSpeed * 0.001f;
		sweep.destructionWorkKJ = 0;
		bool traceProps = false;
		if (!frame.ai) {
			if (RoadsideProbeDue(frame.dt)) {
				traceProps = true;
				Log("prop scan: veh %08X speed %.3f mass %.1f energy %.3f throttle %.2f origin %.1f/%.1f/%.1f dir %.3f/%.3f/%.3f columns %d halfWidth %.1f reach %.1f cast %.1f",
					veh->refID,frame.forwardSpeed,c.mass,sweep.impactEnergyKJ,frame.throttle,sweep.ox,sweep.oy,sweep.oz,sweep.bx,sweep.by,sweep.bz,sweep.wallColumns,sweep.halfWidth,sweep.reach,sweep.castLen);
			}
		}
		for (int column = 0; column < sweep.wallColumns; column++) {
			float lateral = sweep.halfWidth * (2.0f * column / (sweep.wallColumns - 1) - 1.0f);
			float x = sweep.ox + sweep.lx * lateral, y = sweep.oy + sweep.ly * lateral;
			UInt32 actorRefID = 0;
			TESObjectREFR* owner = nullptr;
			UInt8* wallBody = nullptr;
			int material = -1;
			NiVector3 lowNormal = {};
			bool lowSupport = false;
			bool propProbeHit = ray(x, y, sweep.oz, x + sweep.bx * sweep.castLen, y + sweep.by * sweep.castLen,
				sweep.oz + sweep.bz * sweep.castLen, fi, &frac, &actorRefID, &owner, &material,
				&wallBody, &lowNormal, &lowSupport);
			if (propProbeHit && owner && CarCrushClimb::OwnsResponse(veh->refID,owner->refID,
				{x+sweep.bx*sweep.castLen*frac,y+sweep.by*sweep.castLen*frac,sweep.oz+sweep.bz*sweep.castLen*frac}))
				propProbeHit=false;
			if (traceProps) TraceRoadsideProbe(veh->refID,column,propProbeHit,actorRefID,owner,
				material,propProbeHit ? frac*sweep.castLen : -1.0f,sweep.reach,sweep.impactEnergyKJ-sweep.destructionWorkKJ);
			if (propProbeHit) {
				if (actorRefID) actorRejects++;
				else {
					float hitDistance = frac * sweep.castLen;
					UInt32 ownerRefID = owner ? owner->refID : 0;
					bool identityQualified = hoverGlideGate.sweep.decision
						== HoverGlide::kGlide
						&& ((ownerRefID && HoverGlide::MatchesGlideRef(
								glide, ownerRefID, hitDistance))
							|| (!ownerRefID && hoverGlideGate.currentGlide
								&& wallBody == hoverGlideGate.body));
					bool corridorQualified = HoverGlide::MatchesGlideCorridor(
						hoverGlideGate.sweep, hitDistance);
					bool traversalQualified = HoverGlide::OwnsWallTraversal(
						glide, hoverGlideGate.currentBlock, hitDistance, sweep.reach);
					if (identityQualified || corridorQualified || traversalQualified) {
						if (corridorQualified && !identityQualified
							&& !glide.wallCorridorLogged) {
							Log("hoverglide: wall corridor suppress col %d dist %.1f proof %.1f owner %08X body %p",
								column, hitDistance, hoverGlideGate.sweep.distance,
								ownerRefID, wallBody);
							glide.wallCorridorLogged = true;
						}
						if (traversalQualified && !identityQualified && !corridorQualified
							&& !glide.wallTraversalLogged) {
							Log("hoverglide: wall traversal suppress col %d dist %.1f travel %.1f hold %.1f owner %08X body %p",
								column, hitDistance, glide.travel,
								glide.holdUntilTravel, ownerRefID, wallBody);
							glide.wallTraversalLogged = true;
						}
						continue;
					}
					sweep.colOwnerRef[column] = ownerRefID;
					sweep.colMaterial[column] = material;
					sweep.colX[column] = x + sweep.bx * hitDistance;
					sweep.colY[column] = y + sweep.by * hitDistance;
					bool destroyed = false;
					for (UInt32 i = 0; hitDistance < sweep.reach && i < sweep.destroyedCount; i++)
						if (ownerRefID && destroyedRefs[i] == ownerRefID) { destroyed = true; break; }
					if (hitDistance < sweep.reach && !destroyed && owner) {
						float available = sweep.impactEnergyKJ - sweep.destructionWorkKJ;
						//identity is captured before the destroy path can disable the reference
						VehicleImpact::Contact prop;
						prop.refID = ownerRefID;
						prop.baseFormID = owner->baseForm ? owner->baseForm->refID : 0;
						prop.editorID = owner->baseForm ? owner->baseForm->GetEditorID() : nullptr;
						prop.rawMaterial = material;
						prop.inwardSpeed = frame.absoluteSpeed;
						prop.energyKJ = sweep.impactEnergyKJ;
						prop.distance = hitDistance;
						prop.x = sweep.colX[column];
						prop.y = sweep.colY[column];
						prop.z = sweep.oz;
						RoadsideFx::Impact fx{{prop.x,prop.y,sweep.oz + sweep.bz * hitDistance}, {sweep.bx,sweep.by,sweep.bz},frame.absoluteSpeed};
						PropImpactResult impact = DestroyRoadsideProp(owner, available, &fx);
						if (impact.spec) prop.destructibleClass = impact.spec->soundClass;
						if (impact.accepted) {
							destroyedRefs[sweep.destroyedCount++] = ownerRefID;
							sweep.destructionWorkKJ += impact.workKJ;
							destroyed = true;
							prop.broke = true;
							if (!impact.plant) VehicleImpact::SubmitContact(prop);
						} else if (impact.spec)
							VehicleImpact::SubmitContact(prop);
						else if (!lowSupport) {
							//low-only clutter taps flush after the high rays prove it is not a wall
							prop.inwardSpeed = ClosingSpeed(frame.absoluteSpeed, travel,
								{sweep.bx, sweep.by, sweep.bz}, lowNormal);
							prop.energyKJ = 0.5f * c.mass * prop.inwardSpeed * prop.inwardSpeed * 0.001f;
							sweep.colTap[column] = prop;
							sweep.colTapPending[column] = true;
						}
					}
					if (!destroyed) sweep.dLow[column] = hitDistance;
				}
			}
			actorRefID = 0; owner=nullptr;
			bool highSupport = false;
			NiVector3 highNormal = {};
			if (sweep.dLow[column] < sweep.reach && ray(x, y, sweep.oz + sweep.height,
				x + sweep.bx * sweep.castLen, y + sweep.by * sweep.castLen,
				sweep.oz + sweep.height + sweep.bz * sweep.castLen, fi, &frac, &actorRefID, &owner,
				nullptr, nullptr, &highNormal, &highSupport)) {
				if (actorRefID) actorRejects++;
				else if (!owner || !CarCrushClimb::OwnsResponse(veh->refID,owner->refID,
					{x+sweep.bx*sweep.castLen*frac,y+sweep.by*sweep.castLen*frac,sweep.oz+sweep.height+sweep.bz*sweep.castLen*frac})) {
					sweep.dHigh[column] = frac * sweep.castLen;
					sweep.highSupport[column] = highSupport;
				}
			}
			//dev diagnostic: the raw faces behind an obstacle reading
			if (!frame.ai && s_faceLogWait <= 0 && propProbeHit && !lowSupport && sweep.dLow[column] < sweep.reach) {
				s_faceLogWait = 0.25f;
				Log("bumper face: col %d owner %08X low %.1f n %.2f/%.2f/%.2f high %.1f n %.2f/%.2f/%.2f support %u origin %.1f/%.1f/%.1f dir %.3f/%.3f/%.3f pitch %.1f plane %.1f",
					column, sweep.colOwnerRef[column], sweep.dLow[column], lowNormal.x, lowNormal.y, lowNormal.z,
					sweep.dHigh[column], highNormal.x, highNormal.y, highNormal.z, sweep.highSupport[column] ? 1u : 0u,
					sweep.ox, sweep.oy, sweep.oz, sweep.bx, sweep.by, sweep.bz, frame.pitch, frame.planePitch * 57.29578f);
			}
		}
	}
	void Finish(Sweep& sweep, const HoverGlideRuntime::Gate& hoverGlideGate)
	{
		if (hoverGlideGate.currentBlock) {
			int wallColumn = hoverGlideGate.column == 0 ? sweep.wallColumns - 1
				: (hoverGlideGate.column == 2 ? 0 : sweep.wallColumns / 2);
			float distance = hoverGlideGate.distance;
			if (distance < sweep.dLow[wallColumn]) sweep.dLow[wallColumn] = distance;
			if (distance < sweep.dHigh[wallColumn]) {
				sweep.dHigh[wallColumn] = distance;
				sweep.highSupport[wallColumn] = false;
			}
			if (!sweep.colOwnerRef[wallColumn]) sweep.colOwnerRef[wallColumn] = hoverGlideGate.refID;
			sweep.colX[wallColumn] = hoverGlideGate.hitX;
			sweep.colY[wallColumn] = hoverGlideGate.hitY;
		}
		sweep.highReach = sweep.reach * 1.3f;
		sweep.wall = DrivingDynamics::ResolveWallEnvelope(sweep.dLow, sweep.dHigh, sweep.wallColumns,
			sweep.reach, sweep.highReach, sweep.depthTolerance, sweep.highSupport);
		for (int column = 0; column < sweep.wallColumns; column++)
			if (sweep.colTapPending[column] && !DrivingDynamics::IsWallColumn(sweep.dLow[column],
				sweep.dHigh[column], sweep.highSupport[column], sweep.reach, sweep.highReach, sweep.depthTolerance))
				VehicleImpact::SubmitContact(sweep.colTap[column]);
		sweep.dBumperL = 4096.0f; sweep.dBumperR = 4096.0f;
		for (int column = 0; column < sweep.wallColumns / 2; column++) {
			if (sweep.dLow[column] < sweep.dBumperR) sweep.dBumperR = sweep.dLow[column];
			int leftColumn = sweep.wallColumns - column - 1;
			if (sweep.dLow[leftColumn] < sweep.dBumperL) sweep.dBumperL = sweep.dLow[leftColumn];
		}
	}
}
