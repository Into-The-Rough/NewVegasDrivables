#include "nvse/GameAPI.h"
#include "nvse/GameObjects.h"
#include "WallResponse.h"
#include "CameraShakeApi.h"
#include "VehicleDamageFx.h"
#include "Log.h"
#include <cmath>
namespace Drivables
{
	void QueueCollisionDamage(float speed, bool tumble = false, float energyKJ = 0);
}
namespace Drivables::WallResponse
{
	Result Resolve(State& state, TESObjectREFR* veh, const Config& c,
		const BumperProbe::Sweep& probe, Motion motion, Frame frame,
		Diagnostics diagnostics, Services services)
	{
		state.snagRampNear = probe.wall.stacked && !state.fWallNear;
		if (state.snagRampNear) diagnostics.rampRejects++;
		if (!state.fWallNear) {
			DrivingDynamics::UpdateWallContact(state.wallContact, false, 0, frame.dt);
		}
		else {
			diagnostics.hits++;
			int firstColumn = -1, lastColumn = -1, closestColumn = probe.wallColumns / 2;
			float closestDistance = 4096.0f;
			for (int column = 0; column < probe.wallColumns; column++) {
				if (!DrivingDynamics::IsWallColumn(probe.dLow[column], probe.dHigh[column],
					probe.highSupport[column], probe.reach, probe.highReach, probe.depthTolerance)) continue;
				if (firstColumn < 0) firstColumn = column;
				lastColumn = column;
				if (probe.dLow[column] < closestDistance) {
					closestDistance = probe.dLow[column];
					closestColumn = column;
				}
			}
			float wallSlope = 0;
			if (firstColumn >= 0 && lastColumn > firstColumn && probe.halfWidth > 0) {
				float span = probe.halfWidth * 2.0f * (lastColumn - firstColumn) / (probe.wallColumns - 1);
				wallSlope = (probe.dLow[lastColumn] - probe.dLow[firstColumn]) / span;
			}
			float normalLength = sqrtf(1.0f + wallSlope * wallSlope);
			float normalForward = 1.0f / normalLength;
			float normalLeft = -wallSlope / normalLength;
			float travelX = frame.sinHeading * frame.direction, travelY = frame.cosHeading * frame.direction;
			float normalX = travelX * normalForward + probe.lx * normalLeft;
			float normalY = travelY * normalForward + probe.ly * normalLeft;
			float incomingNormal = motion.worldX * normalX + motion.worldY * normalY;
			if (incomingNormal < 0) incomingNormal = 0;
			DrivingDynamics::WallContactDecision contact =
				DrivingDynamics::UpdateWallContact(state.wallContact, true,
					incomingNormal, frame.dt);
			if (contact.impact) {
				QueueCollisionDamage(incomingNormal);
				VehicleImpact::Contact wallHit;
				wallHit.refID = probe.colOwnerRef[closestColumn];
				wallHit.rawMaterial = probe.colMaterial[closestColumn];
				wallHit.inwardSpeed = incomingNormal;
				wallHit.energyKJ = 0.5f * c.mass * incomingNormal * incomingNormal * 0.001f;
				wallHit.distance = closestDistance;
				bool colValid = probe.colMaterial[closestColumn] >= 0 || probe.colOwnerRef[closestColumn];
				wallHit.x = colValid ? probe.colX[closestColumn] : probe.ox;
				wallHit.y = colValid ? probe.colY[closestColumn] : probe.oy;
				wallHit.z = probe.oz;
				VehicleImpact::SubmitContact(wallHit);
				float hitSide = 2.0f * closestColumn / (probe.wallColumns - 1) - 1.0f;
				//fallback contact stays at bumper reach, an incoherent 4096 sentinel
				//must not become a fabricated torque arm
				float contactDistance = closestDistance < probe.reach ? closestDistance : probe.reach;
				float contactWorldX = colValid ? probe.colX[closestColumn]
					: probe.ox + probe.lx * probe.halfWidth * hitSide + probe.bx * contactDistance;
				float contactWorldY = colValid ? probe.colY[closestColumn]
					: probe.oy + probe.ly * probe.halfWidth * hitSide + probe.by * contactDistance;
				float armX = (contactWorldX - veh->position.x) / 70.0f;
				float armY = (contactWorldY - veh->position.y) / 70.0f;
				DrivingDynamics::PlanarBodyImpact response =
					DrivingDynamics::ResolvePlanarBodyImpact(
						motion.worldX, motion.worldY, -motion.yawSpeed, armX, armY,
						c.mass, services.yawInertia(),
						normalX, normalY, 0.06f, c.wallFriction, 1.0f);
				if (response.valid) {
					if (colValid) {
						NiVector3 engineContact = {
							contactWorldX, contactWorldY, probe.oz
						};
						services.engineImpact(veh, engineContact,
							VehicleDamageFx::EngineImpactStrength(
								response.incomingNormal));
					}
					if (c.crashDetonateSpeed > 0
						&& response.incomingNormal > c.crashDetonateSpeed)
						services.queueDetonation(veh->refID);
					//rigid flight already receives native contact and planner projection
					if (frame.physicalResponse) {
						float preSpeed = sqrtf(motion.worldX * motion.worldX + motion.worldY * motion.worldY);
						motion.worldX = response.velocityX;
						motion.worldY = response.velocityY;
						//deflection model: redirect lost speed along the post-impact
						//direction instead of deleting it, a pure head-on has no
						//direction left and still stops
						if (c.wallSpeedRetain > 0) {
							float postSpeed = sqrtf(motion.worldX * motion.worldX + motion.worldY * motion.worldY);
							if (postSpeed > 0.5f && preSpeed > postSpeed) {
								float want = postSpeed
									+ (preSpeed - postSpeed) * c.wallSpeedRetain;
								motion.worldX *= want / postSpeed;
								motion.worldY *= want / postSpeed;
							}
						}
						//yawRate = -motion.yawSpeed
						motion.yawSpeed -= response.yawRateDelta;
					}
					float severity = response.incomingNormal / 20.0f;
					if (severity < 0.2f) severity = 0.2f; else if (severity > 1.0f) severity = 1.0f;
					TriggerCameraShake(0.35f + severity * 0.65f,
						0.22f + severity * 0.25f, -frame.direction, hitSide);
					if (!services.impactBlur(veh, severity - 0.15f)) return { false, false };
					Log("evt: WALL response normal %.1f rebound %.1f tangent %.1f yaw %+.3f arm %.2f/%.2f out %.1f/%.1f slope %.2f side %.2f",
						response.incomingNormal, response.rebound, response.tangent,
						response.yawRateDelta, armX, armY,
						response.velocityX, response.velocityY, wallSlope, hitSide);
					return { true };
				}
			}
			else if (frame.physicalResponse) {
				DrivingDynamics::PlanarContact constrained =
					DrivingDynamics::ConstrainPlanarContact(
						motion.worldX, motion.worldY, normalX, normalY);
				if (constrained.valid && constrained.removedNormal > 0) {
					motion.worldX = constrained.velocityX;
					motion.worldY = constrained.velocityY;
				}
			}
		}
		return {};
	}
}
