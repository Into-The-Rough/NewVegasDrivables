int main()
{
	using namespace Drivables;
	NiAVObject parent, wheel[4];
	lean.m_parent = &parent;
	const float radius[6] = {7.938f, 7.938f, 28, 28, 28, 28};
	Form base{0x2A000B01};
	TESObjectREFR vehicle{&base};
	WheelClearance::Scene scene{&vehicle, nullptr, (uint8_t*)&parent, 0, 42};
	WheelClearance::Motion motion;
	WheelClearance::State state;
	Config config;
	SuspensionWheelVisualFrame wheels;
	for (int w = 0; w < 4; ++w) {
		wheel[w].m_transformWorld.translate = {w < 2 ? 12.f : -23.787f, w % 2 ? -24.f : 24.f, radius[w]};
		wheel[w].m_transformLocal.translate.z = w < 2 ? -12.23186f : 28.f;
		wheels.node[w] = (uint8_t*)&wheel[w];
		wheels.hit[w] = true;
		wheels.support[w] = 1;
	}
	auto call = [&]() {
		return WheelchairGround::Correct(state, config, scene, motion, wheels, radius);
	};
	for (uint32_t id : {0x2A000AE6u, 0x2A000AF6u, 0x01000B01u, 0u}) {
		base.refID = id;
		assert(!call() && queries == 0 && updates == 0);
	}
	base.refID = 0x2A000B01;
	bool* gates[] = {&motion.airborne, &motion.flight, &motion.rollover, &motion.rolloverActive,
		&motion.havokRollover, &s_playerSession.passiveMotion};
	for (auto flag : gates) {
		*flag = true;
		assert(!call());
		*flag = false;
	}
	for (auto flag : {&config.humanPowered, &config.rigidDeck, &config.oneBody, &active}) {
		*flag = false;
		assert(!call());
		*flag = true;
	}
	s_cur = &ai;
	assert(!call());
	s_cur = &s_playerSession;
	s_mountPhase = 1;
	assert(!call());
	s_mountPhase = 0;
	s_jumpGrace = 1;
	assert(!call());
	s_jumpGrace = 0;
	s_playerSession.cyclePresentation.wheelieTime = 1;
	assert(!call());
	s_playerSession.cyclePresentation.wheelieTime = 0;
	for (int w = 0; w < 4; ++w) {
		wheels.hit[w] = false;
		assert(!call());
		wheels.hit[w] = true;
		wheels.support[w] = 0;
		assert(!call());
		wheels.support[w] = 1;
	}
	assert(queries == 0 && updates == 0);
	missing = true;
	assert(!call() && updates == 0);
	missing = false;
	queries = 0;
	assert(call() && updates == 0 && queries <= 84);
	for (int corner = 0; corner < 4; ++corner)
		for (float tilt : {0.f, .4f}) {
			for (auto& z : ground) { z = 0; }
			ground[corner] = 3;
			parent.m_transformWorld.rotate.cr[0][0] = std::cos(tilt);
			parent.m_transformWorld.rotate.cr[0][2] = std::sin(tilt);
			parent.m_transformWorld.rotate.cr[2][0] = -std::sin(tilt);
			parent.m_transformWorld.rotate.cr[2][2] = std::cos(tilt);
			parent.m_transformWorld.scale = 1.3f;
			parent.m_transformWorld.GetInverse(lean.m_transformLocal);
			UpdateSceneObject((uint8_t*)&lean);
			int before = updates;
			queries = 0;
			assert(call());
			assert(updates == before + 1 && queries <= 84);
			assert(std::fabs(lean.m_transformWorld.translate.z - 3.08f) < .001f);
			for (int w = 0; w < 4; ++w) assert(wheel[w].m_transformLocal.translate.z == (w < 2 ? -12.23186f : 28.f));
		}
	ground[0] = 3;
	ground[1] = 0;
	ground[2] = ground[3] = -6;
	assert(call());
	for (auto& z : ground) { z = -20; }
	int before = updates;
	assert(!call() && updates == before);
	for (auto& z : ground) { z = 20; }
	assert(!call() && updates == before);
	std::puts("PASS wheelchair adapter: four real wheels, negative caster rest, fleet/stunt/support gates, world lift under tilted/scaled parent, bounded queries and single scene update");
}
