#include "nvse/GameAPI.h"
#include "nvse/GameForms.h"
#include "nvse/GameObjects.h"
#include "nvse/GameProcess.h"
#include "internal/havok.h"
#include "HorseTravel.h"

namespace Drivables::HorseTravel {
	static Stream s_stream;

	uint32_t Bind(uint32_t horseID) { return s_stream.Bind(horseID); }
	uint32_t Invalidate() { return s_stream.Invalidate(); }
	void Reset() { s_stream.Reset(); }
	uint32_t CurrentGeneration() { return s_stream.Generation(); }
	bool CurrentBinding(uint32_t refID, uint32_t generation) { return s_stream.CurrentBinding(refID, generation); }
	uint32_t Continuity() { return s_stream.Continuity(); }
	void Tick(float dt) { s_stream.Tick(dt); }
	Ticket BeginStep(const Snapshot& snapshot) { return s_stream.BeginStep(snapshot); }
	void CompleteStep(const Ticket& ticket, bool succeeded) { s_stream.CompleteStep(ticket, succeeded); }
	bool TakeObservation(Observation& observation) { return s_stream.TakeObservation(observation); }
	uint32_t Rejected() { return s_stream.Rejected(); }

	Snapshot CaptureAtEntry(Actor* actor, bhkCharacterController* controller,
		float dt, Vector commandDelta, float forwardSpeed)
	{
		Snapshot sample;
		if (!actor) return sample;
		sample.refID = actor->refID;
		if (!controller || !controller->refObject || !actor->parentCell) return sample;
		sample.controller = reinterpret_cast<uintptr_t>(controller);
		sample.proxy = reinterpret_cast<uintptr_t>(controller->refObject);
		sample.cell = reinterpret_cast<uintptr_t>(actor->parentCell);
		sample.position = {actor->position.x, actor->position.y, actor->position.z};
		sample.commandDelta = commandDelta;
		sample.dt = dt;
		sample.forwardSpeed = forwardSpeed;
		//0xc73170 uses chrContext state, listener support normal/flags and surface velocity.
		sample.state = controller->chrContext.hkState;
		sample.support = controller->surfaceInfo.supportedState;
		sample.supported = (controller->chrListener.flags & bhkCharacterListener::kSupported) != 0;
		sample.landed = (controller->chrListener.flags & bhkCharacterListener::kLanded) != 0;
		sample.swimming = sample.state == Swimming;
		const auto& normal = controller->chrListener.supportNormal;
		sample.normal = {normal.x, normal.y, normal.z};
		const auto& velocity = controller->surfaceInfo.surfaceVelocity;
		Vector surface{velocity.x, velocity.y, velocity.z};
		sample.movingSupport = !Finite(surface) || Dot(surface, surface) > 0.00000001f;
		sample.valid = Finite(sample.position) && Finite(sample.commandDelta);
		return sample;
	}
}
