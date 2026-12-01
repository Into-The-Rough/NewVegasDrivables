#define REAR_LIGHT_MESH_TEST
#include "RearLightsHarness.cpp"

int main()
{
	constexpr unsigned motorcycle=0xAE9;
	Fixture bike(1,motorcycle);
	const auto& profile=*BumperProfiles::Find(motorcycle);
	NiAVObject* parts[]={&bike.front,&bike.rear};
	for(unsigned side=0;side<2;++side){
		const auto& p=profile.parts[side];
		auto node=parts[side];node->name=p.node;node->m_transformWorld.scale=p.debrisScale;
		node->LocalTranslate()={4,5,6};node->LocalRotate().cr[0][1]=.2f;
		float contact[3],normal[3]={side ? -1.f:1.f,0,0};
		for(unsigned a=0;a<3;++a)contact[a]=(p.minimum[a]+p.maximum[a])*.5f;
		auto shot=Bumpers::CaptureCrash(&bike.ref,contact,normal,12,nullptr);
		assert(shot.refID==1&&shot.side==side);
		contact[2]=120;assert(!Bumpers::CaptureCrash(&bike.ref,contact,normal,20,nullptr).refID);
		contact[2]=(p.minimum[2]+p.maximum[2])*.5f;
		contact[1]=100;assert(!Bumpers::CaptureCrash(&bike.ref,contact,normal,20,nullptr).refID);
		shot.damage=p.health*.5f;
		Bumpers::ApplyShot(shot);
		assert(node->LocalTranslate().z==6&&node->LocalRotate().cr[0][1]==.2f&&!(node->m_flags&1));
		unsigned prior=spawns;Bumpers::ApplyShot(shot);
		assert(spawns==prior+1&&(node->m_flags&1)&&launch.scale==1);
		Bumpers::ApplyShot(shot);assert(spawns==prior+1);
		assert(node->LocalTranslate().z==6&&node->LocalRotate().cr[0][1]==.2f);
	}
	NVSESerializationInterface ser;Bumpers::Save(&ser);Bumpers::Reset();Bumpers::Load(&ser,1,ser.bytes.size());
	NiAVObject newGuard;newGuard.name=profile.parts[0].node;
	newGuard.LocalTranslate()={10,20,30};bike.root.child[0]=&newGuard;
	Bumpers::Apply(&bike.ref);assert(newGuard.m_flags&1);assert(newGuard.LocalTranslate().z==30);
	Bumpers::Repair(&bike.ref);assert(!(newGuard.m_flags&1)&&!(bike.rear.m_flags&1));
	assert(newGuard.LocalTranslate().z==30&&bike.rear.LocalTranslate().z==6);
	newGuard.m_transformWorld.scale=.5f;
	Bumpers::Shot shot={1,bike.base.refID,motorcycle,Bumpers::s_generation,0,100};
	unsigned prior=spawns;Bumpers::ApplyShot(shot);assert(spawns==prior&&!(newGuard.m_flags&1));
	LampFixture lamps(2,motorcycle);
	NiAVObject intact[4];
	for(unsigned side=0;side<2;++side)for(unsigned kind=0;kind<2;++kind){
			unsigned i = side * 2 + kind;
			intact[i].name = VehicleAddonParts::RearLampNode(motorcycle, side, kind, false, true);
			lamps.root.child[8 + i] = &intact[i];
	}
	//the motorcycle has a brake assembly and a reverse assembly, not four mirrored glows
	lamps.root.child[2]=lamps.root.child[3]=lamps.root.child[4]=lamps.root.child[5]=nullptr;
	RearLights::ApplyShot(RearLights::CaptureCrash(&lamps.ref,2));assert(RearLights::Mask(2)==2);
	assert(!(intact[0].m_flags&1)&&(intact[1].m_flags&1));
	assert((intact[2].m_flags&1)&&(intact[3].m_flags&1));
	assert((lamps.lamps[6].m_flags&1)&&!(lamps.lamps[7].m_flags&1));
	RearLights::ApplyShot(RearLights::CaptureCrash(&lamps.ref,1));assert(RearLights::Mask(2)==3);
	NVSESerializationInterface saved;RearLights::Save(&saved);RearLights::Reset();RearLights::Load(&saved,1,saved.bytes.size());
	RearLights::Apply(&lamps.ref);for(auto& n:intact)assert(n.m_flags&1);
	RearLights::Repair(&lamps.ref);
	for(unsigned i=0;i<4;++i)assert(bool(intact[i].m_flags&1)==bool(i%2));
	puts("motorcycle damage: localized trim, follower preservation, scaled debris, duplicate hits, replaced 3D, save/load, repair and every rear glow passed");
}
