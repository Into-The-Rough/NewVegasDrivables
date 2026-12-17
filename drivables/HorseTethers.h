#pragma once

class Actor;
class TESObjectREFR;
struct NVSESerializationInterface;
namespace Drivables::SceneQueries { struct Context; }

namespace Drivables::HorseTethers
{
	void Init();
	bool IsPost(TESObjectREFR* ref);
	TESObjectREFR* NearestPost(Actor* horse);
	bool Contains(UInt32 horseRefID);
	UInt32 ListTethered(UInt32* out, UInt32 capacity);
	bool Attach(UInt32 horseRefID, UInt32 postRefID,
		bool (*isDriving)(UInt32), const SceneQueries::Context& context);
	bool ReleaseRide(UInt32 horseRefID);
	bool Release(Actor* horse);
	bool HasLeadRope(TESObjectREFR* mount);
	bool UpdateLeadRope(Actor* horse, const NiVector3& anchor, float sag);
	void ClearLeadRope(Actor* horse);
	void Forget(UInt32 refID);
	bool HasPending();
	UInt32 PendingPost();
	bool QueuePending(Actor* horse, TESObjectREFR* post);
	void CancelPending(UInt32 horseRefID);
	void CompletePending(Actor* horse, UInt32 horseRefID,
		const SceneQueries::Context& context);
	void Update(float dt, const SceneQueries::Context& context);
	void Reconcile();
	void OnWorldReset(bool loadingSave);
	void ClearPersistent(bool loadingSave);
	void PrepareLoad();
	void Save(NVSESerializationInterface* ser);
	void LoadRecord(NVSESerializationInterface* ser, UInt32 version, UInt32 length);
	void OnPostLoad(bool succeeded);
}
