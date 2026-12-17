#pragma once

#include <cmath>

namespace Drivables
{
	namespace AiVehiclePolicy
	{
		enum VehicleKind
		{
			kInvalid,
			kLegacyActor,
			kOneBodyHull
		};

		inline VehicleKind Classify(bool registeredActor, bool oneBodyHull)
		{
			if (oneBodyHull) return kOneBodyHull;
			return registeredActor ? kLegacyActor : kInvalid;
		}

		inline bool Alive(VehicleKind kind, bool actorDead, float hullHealth)
		{
			if (kind == kLegacyActor) return !actorDead;
			if (kind == kOneBodyHull) return std::isfinite(hullHealth) && hullHealth > 0;
			return false;
		}

		inline bool CanDrive(bool profileFound, bool havokDrive, bool exposedRider,
			bool seatedBodyIdle, bool livingMount)
		{
			//an exposed rider needs a visible seated body, a profile body idle or a
			//driver body seat with the chair idle provides it, a living mount seats its
			//rider through the saddle clips instead
			if (livingMount) return profileFound;
			return profileFound && havokDrive && (!exposedRider || seatedBodyIdle);
		}

		inline bool PendingReady(VehicleKind kind, bool alive, bool has3D,
			bool oneBodyConfigured)
		{
			if (!alive || !has3D) return false;
			return kind != kOneBodyHull || oneBodyConfigured;
		}

		inline bool LiveCellRequired(bool aiDriving, bool livingMount, bool companion, bool isActor)
		{
			//companion living mounts hold and catch up across cell detachments in UpdateAiLivingMount
			return aiDriving && !(livingMount && companion && isActor);
		}

		inline bool LiveSessionValid(bool hasVehicle, bool hasParentCell, bool cellAttached,
			bool aiDriving, bool livingMount, bool companion, bool isActor)
		{
			if (!hasVehicle) return false;
			if (!hasParentCell) return aiDriving && livingMount && companion && isActor;
			return cellAttached || !LiveCellRequired(aiDriving, livingMount, companion, isActor);
		}

		inline float ReferenceYaw(float heading, VehicleKind kind)
		{
			return kind == kOneBodyHull ? heading - 1.5707963268f : heading;
		}
	}
}
