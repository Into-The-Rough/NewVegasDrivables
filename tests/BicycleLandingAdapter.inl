int main()
{
	using namespace Drivables;
	NiAVObject parent, fork, front, rear;
	lean.m_parent = &parent;
	lean.children[0] = &fork;
	lean.children[1] = &rear;
	fork.m_parent = &lean;
	fork.children[0] = &front;
	fork.m_transformLocal.translate = {43.029f, 0, 50.6887f};
	front.m_parent = &fork;
	front.m_transformLocal.translate.z = -26.1887f;
	rear.m_parent = &lean;
	rear.m_transformLocal.translate = {-43.029f, 0, 24.5f};
	const auto frontLocal = front.m_transformLocal;
	const auto rearLocal = rear.m_transformLocal;
	Config config;
	Form base;
	TESObjectREFR vehicle{&base};
	WheelClearance::Scene scene{&vehicle, nullptr, (uint8_t*)&parent, 0, 42};
	WheelClearance::Motion motion;
	WheelClearance::State state;
	SuspensionWheelVisualFrame wheels;
	wheels.node[0] = (uint8_t*)&front;
	wheels.node[2] = (uint8_t*)&rear;
	wheels.hit[0] = wheels.hit[2] = true;
	wheels.support[0] = wheels.support[2] = 1;
	float radius[6] = {24.5f, 24.5f, 24.5f, 24.5f, 24.5f, 24.5f};
	BicycleGroundDiagnostics::Result trace;
	auto call = [&]() {
		trace = {};
		return BicyclePresentation::Correct(state, config, scene, motion, wheels, radius, &trace);
	};
	for (float angle : {0.0f, 0.7f, 1.4f}) {
		parent.m_transformWorld.rotate.cr[0][0] = std::cos(angle);
		parent.m_transformWorld.rotate.cr[0][1] = -std::sin(angle);
		parent.m_transformWorld.rotate.cr[1][0] = std::sin(angle);
		parent.m_transformWorld.rotate.cr[1][1] = std::cos(angle);
		parent.m_transformWorld.scale = 1.3f;
		for (int supported : {1, 2, 3}) {
			for (auto* node : {&front, &rear}) node->m_transformLocal.rotate = {};
			parent.m_transformWorld.GetInverse(lean.m_transformLocal);
			UpdateSceneObject((uint8_t*)&lean);
			wheels.support[0] = supported & 1 ? 1 : 0;
			wheels.support[2] = supported & 2 ? 1 : 0;
			groundF = supported == 2 ? -13.2192f : 11.8613f;
			groundR = supported == 2 ? 11.8613f : -13.2192f;
			int beforeQueries = queries;
			assert(call() && trace.applied && trace.fit.status == Fit::Status::Protected);
			assert(trace.fit.pitch == 0 && queries - beforeQueries <= 78);
			assert(front.m_transformWorld.translate.z - 24.5f - groundF >= 0.079f);
			assert(rear.m_transformWorld.translate.z - 24.5f - groundR >= 0.079f);
			assert(!std::memcmp(&frontLocal, &front.m_transformLocal, sizeof(frontLocal)));
			assert(!std::memcmp(&rearLocal, &rear.m_transformLocal, sizeof(rearLocal)));
		}
	}
	wheels.support[0] = wheels.support[2] = 1;
	groundF = 11.8613f;
	groundR = -13.2192f;
	int beforeQueries = queries, beforeUpdates = updates;
	for (bool* flag : {&motion.airborne, &motion.flight, &motion.rollover, &motion.havokRollover}) {
		*flag = true;
		assert(!call());
		*flag = false;
	}
	s_jumpGrace = 0.1f;
	assert(!call());
	s_jumpGrace = 0;
	s_playerSession.cyclePresentation.wheelieTime = 0.1f;
	assert(!call());
	s_playerSession.cyclePresentation.wheelieTime = 0;
	assert(queries == beforeQueries && updates == beforeUpdates);
	parent.m_transformWorld.GetInverse(lean.m_transformLocal);
	UpdateSceneObject((uint8_t*)&lean);
	groundF = groundR = 0;
	beforeUpdates = updates;
	assert(call() && trace.fit.lift == 0 && trace.fit.pitch == 0 && updates == beforeUpdates);
	s_mountPhase = 1;
	beforeQueries = queries;
	active = false;
	assert(!call() && queries == beforeQueries);
	active = true;
	wheels.hit[0] = wheels.hit[2] = false;
	assert(!call() && queries == beforeQueries);
	wheels.hit[0] = wheels.hit[2] = true;
	wheels.support[0] = wheels.support[2] = 0;
	assert(!call() && queries == beforeQueries);
	wheels.support[0] = wheels.support[2] = 1;
	for (bool* flag : {&motion.airborne, &motion.flight, &motion.rollover, &motion.rolloverActive, &motion.havokRollover}) {
		*flag = true;
		assert(!call() && queries == beforeQueries);
		*flag = false;
	}
	s_jumpGrace = 0.1f;
	assert(!call() && queries == beforeQueries);
	s_jumpGrace = 0;
	s_playerSession.cyclePresentation.wheelieTime = 0.1f;
	assert(!call() && queries == beforeQueries);
	s_playerSession.cyclePresentation.wheelieTime = 0;
	missing = true;
	assert(!call() && updates == beforeUpdates);
	missing = false;
	assert(call() && trace.fit.lift == 0 && trace.fit.pitch == 0 && updates == beforeUpdates);
	//planes reproduce the mount log's pre-correction depths, not its full terrain
	const float depths[][2] = {{7.9834f, 3.9033f}, {4.0557f, 2.42f}, {4.6347f, 0.956f}};
	for (const auto& depth : depths) {
		groundF = depth[0];
		groundR = depth[1];
		for (int hz : {30, 60, 144}) {
			for (int frame = 0; frame < hz * 2; ++frame) {
				parent.m_transformWorld.GetInverse(lean.m_transformLocal);
				lean.m_transformLocal.translate.z += 0.25f * std::sin(float(frame) / hz) / parent.m_transformWorld.scale;
				const auto uncorrected = lean.m_transformLocal;
				UpdateSceneObject((uint8_t*)&lean);
				s_mountPhase = frame < hz ? 1 : 0;
				beforeQueries = queries;
				beforeUpdates = updates;
				//the riding pose is compared from the same drawn history the mounting pose started from
				const auto history = state;
				assert(call() && trace.applied && queries - beforeQueries <= 156);
				assert(updates == beforeUpdates + 4);
				assert(front.m_transformWorld.translate.z - 24.5f - groundF >= 0.079f);
				assert(rear.m_transformWorld.translate.z - 24.5f - groundR >= 0.079f);
				assert(!std::memcmp(&frontLocal, &front.m_transformLocal, sizeof(frontLocal)));
				assert(!std::memcmp(&rearLocal, &rear.m_transformLocal, sizeof(rearLocal)));
				const auto mounted = lean.m_transformWorld;
				lean.m_transformLocal = uncorrected;
				UpdateSceneObject((uint8_t*)&lean);
				s_mountPhase = 0;
				state = history;
				assert(call());
				assert(!std::memcmp(&mounted, &lean.m_transformWorld, sizeof(mounted)));
			}
		}
	}
	std::puts("PASS bicycle landing adapter: full child world propagation, fork-relative front axle, scaled/rotated parent, either single contact, airborne/stunt exclusion, unchanged wheel locals and resting pose");
	std::puts("PASS bicycle mounting: physics/support/stunt gates, both tyres clear, no resting lift, bounded queries, rigid wheel mounts and identical riding pose at 30/60/144 Hz");
}
