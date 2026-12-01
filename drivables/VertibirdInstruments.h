#pragma once
#include "CoreState.h"
#include "Log.h"
#include "VertibirdTelemetry.h"
#include "VertibirdInstrumentPolicy.h"

namespace Drivables::VertibirdInstruments
{
	struct State {
		UInt32 rootIdentity=0;
		float remaining=0;
		unsigned mask=0;
		bool reported=false, active=false;
	};
	inline unsigned Apply(NiAVObject* root,const VertibirdInstrumentPolicy::Needles& needles)
	{
		unsigned mask=0;
		if(!root)return mask;
		for(unsigned i=0;i<VertibirdInstrumentPolicy::kCount;++i) {
			NiFixedString name=NiFixedString::Intern(VertibirdInstrumentPolicy::kNodes[i]);
			NiAVObject* node=root->GetObjectByName(&name);
			if(!node)continue;
			mask|=1u<<i;
			const bool showing=(node->m_flags&NiAVObject::kNiFlag_Hidden)&&needles.visible[i];
			node->SetHidden(!needles.visible[i]);
			if(!needles.visible[i])continue;
			NiMatrix33 rotation;
			//0xa59540 writes rows, negated x turns the upward needle clockwise across the face
			ThisCall(kAddr_MatrixFromEuler,&rotation,-needles.angle[i],0.0f,0.0f);
			if(showing||!(node->m_transformLocal.rotate==rotation)) {
				node->m_transformLocal.rotate=rotation;
				NiUpdateData update;
				node->UpdateDownwardPass(update,0);
			}
		}
		return mask;
	}
	inline void Hide(NiAVObject* root) { Apply(root,{}); }
	inline void Update(State& state,NiAVObject* root,UInt32 hullID,float dt,bool active)
	{
		if(!root){state={};return;}
		const UInt32 identity=(UInt32)root;
		if(state.rootIdentity!=identity){state={};state.rootIdentity=identity;}
		if(state.active!=active){state.remaining=0;state.active=active;}
		state.remaining-=dt;
		if(state.remaining>0)return;
		state.remaining=.05f;
		const auto* session=active?SessionForVehicle(hullID):nullptr;
		const auto telemetry=session?VertibirdTelemetry::Read(session->flight,hullID,
			session->flightAuthority,session->flightCmdValid):VertibirdHUD::Telemetry();
		const unsigned mask=Apply(root,VertibirdInstrumentPolicy::Read(telemetry));
		if(!state.reported||mask!=state.mask) {
			Log("vertibird instruments %08X: pivots %X/F build " __DATE__ " " __TIME__,hullID,mask);
			state.reported=true;state.mask=mask;
		}
	}
}
