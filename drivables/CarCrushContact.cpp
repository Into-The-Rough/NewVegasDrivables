#include "internal/prefix.h"
#include "drivables/CarCrushContact.h"
#include "drivables/CarCrushClimb.h"
#include "drivables/ContactSampling.h"
#include "drivables/Config.h"
#include "drivables/SuspensionRuntime.h"
#include "nvse/GameObjects.h"
#include "dynamics/DynamicsCore.h"

namespace Drivables { extern Config s_cfgGlobal; }

namespace Drivables::CarCrushContact
{
	//a soft monster tyre spreads over a car roof this far ahead of and behind its contact, as a share of its radius
	constexpr float kTyreFootprint=.4f;
	static CarCrushField::Belt s_belts[CarCrushField::kMaxBelts];
	static unsigned s_count=0;
	static void Store(const CarCrushField::Belt& belt)
	{
		unsigned slot=0;
		while (slot<s_count && (s_belts[slot].vehicle!=belt.vehicle || s_belts[slot].side!=belt.side)) ++slot;
		if (slot==CarCrushField::kMaxBelts) return;
		if (slot==s_count) ++s_count;
		s_belts[slot]=belt;
	}
	void CaptureContact(const CarCrushField::Belt& belt)
	{
		if (!s_cfgGlobal.carCrush || !belt.vehicle || !belt.owner[0] || !belt.contactOnly || belt.side<2 || belt.side>=CarCrushField::kBeltsPerVehicle
			|| !BodyDent::Finite(belt.front) || !BodyDent::Finite(belt.rear)
			|| !std::isfinite(belt.endFalloff) || belt.endFalloff<0
			|| !std::isfinite(belt.halfWidth) || belt.halfWidth<=0 || !std::isfinite(belt.load) || belt.load<=0
			|| !std::isfinite(belt.dt) || belt.dt<=0 || belt.dt>.1f) return;
		Store(belt);
	}

	void Capture(TESObjectREFR* vehicle,const Config& config,const SuspensionContactFrame& contacts,
		const DrivingDynamics::State& dynamics,float dt)
	{
		if (!vehicle || !s_cfgGlobal.carCrush || !CarCrushClimb::Supports(config)
			|| !std::isfinite(dt) || dt<=0 || !std::isfinite(config.mass)
			|| !std::isfinite(s_cfgGlobal.carCrushTrackHalfWidth) || s_cfgGlobal.carCrushTrackHalfWidth<=0
			|| !std::isfinite(s_cfgGlobal.carCrushRate) || s_cfgGlobal.carCrushRate<=0
			|| !std::isfinite(s_cfgGlobal.carCrushContactSlack) || s_cfgGlobal.carCrushContactSlack<0) return;
		if (config.monsterTruck) {
			auto root=vehicle->GetRefNiNode();
			if (!root) return;
			NiVector3 forward(root->m_transformWorld.rotate.MultiplyVector(_mm_set_ps(0,0,0,1)));
			float length=std::sqrt(forward.x*forward.x+forward.y*forward.y);
			float scale=root->m_transformWorld.scale;
			if (!std::isfinite(length) || length<.01f || !std::isfinite(scale) || scale<=0) return;
			for (unsigned w=0;w<4;++w) {
				const auto& trace=contacts.groundTrace[w]; const auto& patch=dynamics.patch[w];
				if (!contacts.hit[w] || !trace.valid || !trace.ownerRefID || !patch.supported
					|| !std::isfinite(patch.normalLoad) || patch.normalLoad<=0) continue;
				CarCrushField::Belt belt;
				//entry contacts use 2/3 and the belly uses 4; rear tyres use the spare hull slots
				belt.vehicle=vehicle->refID; belt.side=w<2 ? w : w+3; belt.contactOnly=true;
				belt.owner[0]=belt.owner[1]=trace.ownerRefID;
				float halfLength=(w<2 ? config.wheelRadF : config.wheelRadR)*kTyreFootprint*scale;
				belt.halfWidth=(w<2 ? config.wheelHalfWidthF : config.wheelHalfWidthR)*scale;
				if (!std::isfinite(halfLength) || halfLength<=0 || !std::isfinite(belt.halfWidth) || belt.halfWidth<=0) continue;
				belt.rear={trace.rayX-forward.x*halfLength/length,trace.rayY-forward.y*halfLength/length,contacts.ground[w]};
				belt.front={trace.rayX+forward.x*halfLength/length,trace.rayY+forward.y*halfLength/length,contacts.ground[w]};
				if (!BodyDent::Finite(belt.rear) || !BodyDent::Finite(belt.front)) continue;
				belt.load=patch.normalLoad*config.crushPress; belt.dt=(std::min)(dt,.1f);
				Store(belt);
			}
			return;
		}
		bool authority=SuspensionRuntime::Ready(vehicle,config);
		for (unsigned side=0;side<2;++side) {
			unsigned front=side,rear=side+2;
			const auto& a=contacts.groundTrace[front]; const auto& b=contacts.groundTrace[rear];
			if (!contacts.hit[front] || !contacts.hit[rear] || !a.valid || !b.valid) continue;
			float load=0;
			for (unsigned w:{front,rear}) if (dynamics.patch[w].supported) load+=dynamics.patch[w].normalLoad;
			if (!std::isfinite(load) || load<=0) continue;
			CarCrushField::Belt belt;
			belt.vehicle=vehicle->refID; belt.side=side;
			belt.front={a.rayX,a.rayY,contacts.ground[front]};
			belt.rear={b.rayX,b.rayY,contacts.ground[rear]};
			if (authority) {
				const auto& f=SuspensionRuntime::Wheel(front).contact.hitPoint;
				const auto& r=SuspensionRuntime::Wheel(rear).contact.hitPoint;
				belt.front={f.x,f.y,f.z}; belt.rear={r.x,r.y,r.z};
			}
			if (!BodyDent::Finite(belt.front) || !BodyDent::Finite(belt.rear)) continue;
			belt.owner[0]=a.ownerRefID; belt.owner[1]=b.ownerRefID;
			belt.halfWidth=s_cfgGlobal.carCrushTrackHalfWidth;
			belt.load=load*config.crushPress; belt.dt=(std::min)(dt,.1f);
			Store(belt);
		}
	}

	unsigned Take(CarCrushField::Belt* out,unsigned capacity)
	{
		unsigned count=(std::min)(capacity,s_count);
		for (unsigned i=0;i<count;++i) out[i]=s_belts[i];
		s_count=0;
		return count;
	}
	void Reset() { s_count=0; }
}
