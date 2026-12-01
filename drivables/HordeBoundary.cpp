#include "internal/prefix.h"
#include "nvse/GameObjects.h"
#include "internal/havok.h"
#include "HordeBoundary.h"
#include "HordeBoundaryPolicy.h"
#include "HavokMotionApi.h"
#include "../audio/CueApi.h"
#include "ThermalView.h"
#include "NativeUI.h"
#include "MenuDraw.h"
#include "Log.h"
#include "../third_party/imgui/imgui.h"

namespace Drivables::HordeBoundary
{
	using namespace HordeBoundaryPolicy;
	static unsigned s_vehicle=0, s_epoch=0;
	static bool s_enabled=false, s_applying=false, s_updating=false, s_hit=false, s_tick=false;
	static State s_state;
	struct View { float warning=0, flash=0, x=0, y=0, z=0; };
	static View s_view;
	static SRWLOCK s_lock=SRWLOCK_INIT;

	static void Publish(const View& view)
	{
		AcquireSRWLockExclusive(&s_lock);
		s_view=view;
		ReleaseSRWLockExclusive(&s_lock);
	}
	void Reset()
	{
		++s_epoch; s_vehicle=0; s_enabled=s_hit=s_tick=false; s_state={}; Publish({});
	}
	void Begin(unsigned vehicle)
	{
		Reset(); s_vehicle=vehicle;
		Log("horde boundary: vehicle %08X centre %.0f/%.0f radius %.0f",vehicle,kCentreX,kCentreY,kRadius);
	}
	bool AllowsSpawn(float x, float y, bool pickup)
	{
		return !s_vehicle || Inside(x,y,pickup ? kPickupInset : kSpawnInset);
	}
	void Update(bool playing)
	{
		if (s_updating) return;
		s_enabled=playing && s_vehicle;
		bool hit=s_hit, tick=s_tick;
		s_hit=s_tick=false;
		if (!s_enabled) { Publish({}); return; }
		s_updating=true;
		unsigned epoch=s_epoch;
		if (hit) {
			Log("horde boundary: repelled %08X",s_vehicle);
			PlayOneShotVol("Data\\Sound\\fx\\fx\\plasma\\impact\\fx_plasma_impact_01.wav",0.55f);
		}
		else if (tick) PlayOneShotVol("Data\\Sound\\fx\\ui\\hacking\\char\\single\\ui_hacking_charsingle_01.wav",0.3f);
		if (epoch!=s_epoch) s_enabled=false;
		s_updating=false;
	}
	bool Apply(unsigned vehicle, hkpRigidBody* body, const NiVector3& position, float scale, float dt)
	{
		if (s_applying || !s_enabled || !vehicle || vehicle!=s_vehicle || !body
			|| !std::isfinite(scale) || scale<=0 || !std::isfinite(position.z)) return false;
		float units=kHavokPerGameVel*70.0f*scale;
		hkVector4 velocity=body->motion.linVelocity;
		if (!std::isfinite(velocity.z)) return false;
		s_applying=true;
		unsigned epoch=s_epoch;
		Result result=Step(s_state,position.x,position.y,velocity.x/units,velocity.y/units,dt);
		s_hit|=result.hit; s_tick|=result.tick;
		Publish({result.warning,result.flash,position.x,position.y,position.z});
		if (result.changed) {
			velocity.x=result.vx*units; velocity.y=result.vy*units;
			//hkpMotion slot 0x40 copies the aligned vector to +0xd0; z and angular velocity stay intact.
			body->motion.SetLinearVelocity(&velocity);
		}
		s_applying=false;
		return result.changed && epoch==s_epoch;
	}

	void Draw(ImDrawList* draw, const ImVec2& display)
	{
		if (!draw || !std::isfinite(display.x) || !std::isfinite(display.y) || display.x<=0 || display.y<=0) return;
		View view;
		AcquireSRWLockShared(&s_lock); view=s_view; ReleaseSRWLockShared(&s_lock);
		if (view.warning<=0 && view.flash<=0) return;
		MenuDraw::Canvas canvas; canvas.scale=display.y/960.0f;
		ImU32 colour=IM_COL32(145,225,255,220);
		NativeUI::Text(draw,canvas,GameFonts::kLarge,display.x/canvas.scale/2,176,22,colour,
			"Stay in the horde arena! Turn back!",NativeUI::Align::Centre);
		float bearing=std::atan2(view.y-kCentreY,view.x-kCentreX);
		constexpr unsigned segments=24, rows=6;
		double time=ImGui::GetTime();
		ImVec2 points[segments+1][rows+1]; bool visible[segments+1][rows+1]={};
		float shimmer[segments+1][rows+1];
		for (unsigned i=0; i<=segments; ++i) {
			float angle=bearing-0.5f+float(i)/segments;
			float arcFade=std::sin(3.1415927f*float(i)/segments);
			for (unsigned j=0; j<=rows; ++j) {
				float height=float(j)/rows;
				float wave=float(std::sin(angle*32-height*8+time*2.4));
				float ripple=float(std::sin(angle*57+height*13-time*1.7));
				shimmer[i][j]=(0.55f+0.3f*wave+0.15f*ripple)*arcFade;
				float radius=kRadius+12*wave;
				NiVector3 at{kCentreX+std::cos(angle)*radius,kCentreY+std::sin(angle)*radius,
					view.z-200+900*height+8*ripple};
				float x=0,y=0;
				visible[i][j]=ThermalView::WorldToScreen(at,&x,&y) && std::isfinite(x) && std::isfinite(y)
					&& x>=-0.2f && x<=1.2f && y>=-0.2f && y<=1.2f;
				points[i][j]={x*display.x,y*display.y};
			}
		}
		float strength=0.35f+0.65f*view.warning;
		for (unsigned i=1; i<=segments; ++i) for (unsigned j=1; j<=rows; ++j) {
			if (!visible[i-1][j-1] || !visible[i][j-1] || !visible[i][j] || !visible[i-1][j]) continue;
			float light=(shimmer[i-1][j-1]+shimmer[i][j-1]+shimmer[i][j]+shimmer[i-1][j])*0.25f;
			draw->AddQuadFilled(points[i-1][j-1],points[i][j-1],points[i][j],points[i-1][j],
				IM_COL32(65,180,245,int((5+21*light+14*view.flash)*strength)));
		}
		for (unsigned i=0; i<=segments; ++i) for (unsigned j=0; j<=rows; ++j) {
			if (!visible[i][j]) continue;
			float light=shimmer[i][j];
			if (i && visible[i-1][j]) {
				draw->AddLine(points[i-1][j],points[i][j],
					IM_COL32(65,175,255,int((8+20*light)*strength)),5*canvas.scale);
				draw->AddLine(points[i-1][j],points[i][j],
					IM_COL32(155,230,255,int((20+75*light+60*view.flash)*strength)),canvas.scale);
			}
			if (j && visible[i][j-1]) draw->AddLine(points[i][j-1],points[i][j],
				IM_COL32(115,210,255,int((12+28*light+30*view.flash)*strength)),canvas.scale);
		}
		if (view.flash>0) draw->AddRect({2,2},{display.x-2,display.y-2},
			IM_COL32(190,240,255,int(160*view.flash)),0,0,12*canvas.scale);
	}
}
