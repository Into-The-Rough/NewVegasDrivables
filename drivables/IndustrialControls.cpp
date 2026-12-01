#ifndef INDUSTRIAL_CONTROLS_TEST
#include "nvse/GameObjects.h"
#include "nvse/GameSound.h"
#include "IndustrialControls.h"
#include "BucketLoader.h"
#include "StreetCleaner.h"
#include "SweeperCollection.h"
#include "RideControls.h"
#include "RideApi.h"
#include "SceneApi.h"
#include "HudApi.h"
#include "VehicleProfiles.h"
#include "OneBody.h"
#include "audio/LoopApi.h"
#endif
#include <cmath>

namespace Drivables::IndustrialControls
{
	constexpr UInt32 kCleaner = 0xD40, kLoader = 0xD42;
	static UInt32 s_vehicle;
	static bool s_sweeping, s_obstructed;
	static SoundHandle s_work, s_reverse;
	static bool s_loader;

	Guide CurrentGuide(UInt32 id)
	{
		if (!id || id != s_vehicle) return Guide::None;
		if (!s_loader) return Guide::Cleaner;
		if (BucketLoader::Working(id)) return Guide::LoaderWork;
		if (!BucketLoader::BlocksDriving(id)) return Guide::LoaderTravel;
		return BucketLoader::Stowing(id) && !BucketLoader::Obstructed(id)
			? Guide::LoaderStowing : Guide::LoaderBlocked;
	}

	void Stop(UInt32 id)
	{
		BucketLoader::Stop(id);
		if (id != s_vehicle) return;
		StopLoopHandle(s_work);
		StopLoopHandle(s_reverse);
		StreetCleaner::Reset();
		SweeperCollection::Reset();
		s_sweeping = s_obstructed = false;
		s_vehicle = 0;
	}

	void Pause()
	{
		StopLoopHandle(s_work);
		StopLoopHandle(s_reverse);
	}

	void Reset()
	{
		Stop(s_vehicle);
	}

	void Input(TESObjectREFR* vehicle, float dt, DriveActions& actions, bool powered, bool ready, float forwardSpeed)
	{
		if (!vehicle) return;
		const UInt32 low = BuiltinVehicleLow(OneBody::ProfileFormForRef(vehicle));
		if (low != kCleaner && low != kLoader) return;
		const UInt32 id = vehicle->refID;
		if (s_vehicle != id) {
			Stop(s_vehicle);
			s_vehicle = id;
		}
		s_loader = low == kLoader;
		if (!powered) s_sweeping = false;
		bool requested = ready && RideControls::Pressed(RideControls::Action::Work);
		bool workSound = false;
		if (low == kCleaner) {
			if (requested) {
				if (powered) {
					s_sweeping = !s_sweeping;
					CornerMessage(s_sweeping ? "Sweeper on." : "Sweeper off.");
				} else CornerMessage("Start the engine to use the sweeper.");
			}
			StreetCleaner::Update(id, GetVehicleNode(vehicle), powered, s_sweeping && ready, dt);
			workSound = powered && ready && StreetCleaner::Running();
		} else {
			if (requested) {
				const char* error = nullptr;
				if (BucketLoader::Toggle(vehicle, powered, &error))
					CornerMessage(BucketLoader::Working(id)
						? "Loader work mode: steer swings the cab, forward/back raises/lowers, jump/crouch tips/curls."
						: "Drive mode. Bucket held at its current position.");
				else if (error) CornerMessage(error);
			}
			BucketLoader::Input input;
			if (ready && powered && BucketLoader::Working(id)) {
				input.yaw = actions.steer;
				input.lift = (RideControls::Held(RideControls::Action::MoveForward) ? 1.0f : 0.0f)
					- (RideControls::Held(RideControls::Action::MoveBack) ? 1.0f : 0.0f);
				input.dump = (RideControls::Held(RideControls::Action::Jump) ? 1.0f : 0.0f)
					- (RideControls::Held(RideControls::Action::Crouch) ? 1.0f : 0.0f);
			}
			BucketLoader::SetInput(id, input, powered && ready);
			bool obstructed = BucketLoader::Obstructed(id);
			if (ready && powered && obstructed && !s_obstructed)
				CornerMessage("Loader movement blocked. Move clear or switch to drive mode.");
			s_obstructed = obstructed;
			workSound = powered && ready && BucketLoader::BlocksDriving(id)
				&& (!BucketLoader::Working(id) || input.yaw || input.lift || input.dump)
				&& !BucketLoader::Obstructed(id);
			if (BucketLoader::BlocksDriving(id)) {
				actions = {};
				actions.brake = actions.handbrake = 1;
			}
		}
		if (workSound && s_work.soundKey == 0xFFFFFFFF)
			StartLoopFile(&s_work, low == kCleaner
				? "Data\\Sound\\fx\\drivables\\street_cleaner\\sweep_loop.wav"
				: "Data\\Sound\\fx\\drivables\\bucket_loader\\work_loop.wav", 0.65f);
		if (!workSound && s_work.soundKey != 0xFFFFFFFF) StopLoopHandle(s_work);
		bool reversing = powered && ready && std::isfinite(forwardSpeed)
			&& !(s_loader && BucketLoader::BlocksDriving(id))
			&& (forwardSpeed < -.1f || (forwardSpeed <= .1f && actions.reverse > .05f && actions.throttle <= .05f));
		if (reversing && s_reverse.soundKey == 0xFFFFFFFF)
			StartLoopFile(&s_reverse, "Data\\Sound\\fx\\drivables\\industrial\\reverse_alarm.wav", .75f);
		if (!reversing && s_reverse.soundKey != 0xFFFFFFFF) StopLoopHandle(s_reverse);
		if (low == kCleaner) SweeperCollection::Update(vehicle, dt, powered && ready && s_sweeping);
	}
}
