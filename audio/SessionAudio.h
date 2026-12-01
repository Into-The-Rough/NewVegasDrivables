#pragma once

#include "nvse/GameSound.h"
#include "TyreAudioState.h"
#include "AudioFrameState.h"

namespace Drivables
{
	constexpr unsigned kAddr_SoundStop = 0xAD88F0;
}

namespace Drivables::SessionAudio
{
	constexpr unsigned kLoopCapacity = 24;

	struct State
	{
		unsigned npcEngine = 0;
		Sound sndIdle;
		Sound sndLow;
		Sound sndHigh;
		Sound sndRoad;
		Sound sndRoadFast;
		Sound sndRoadDetail;
		Sound sndWind;
		Sound sndSkid;
		Sound sndDirt;
		Sound sndPedal;
		Sound sndFreewheel;
		Sound sndBrake;
		Sound sndHoverStrain;
		Sound sndGunFire;
		Sound sndFlightWind;
		Sound sndFlightRattle;
		Sound sndFlightWash;
		Sound sndFlightScrape;
		Sound sndSwim;
		Sound sndGearTravel;
		Sound motorcycleScrapeSound;
		Sound sndRoadOut;				//the previous surface's loops while they cross over
		Sound sndRoadFastOut;
		Sound sndRoadDetailOut;
		Sound sndGrind;
		TyreAudio::State tyreAudio;
		VehicleAudioFrame::State frame;
		float bankGain = 1.0f;
		float volIdle = -23.0f;
		float volLow = -14.6f;
		float volHigh = -15.0f;
		float volSkid = -50.0f;
		float volDirt = -50.0f;
		float volHoverStrain = -100.0f;
		float volHoverBrake = -100.0f;
		float pitchIdle = 0;
		float pitchLH = -23.0f;
		float pitchSkid = 0;
		float pitchDirt = 0;
		UInt8 roadSoundSurface = 0xFF;
		const char* roadFiles = nullptr;		//slow loop path identifies the playing set
		const char* roadOutFiles = nullptr;
		float motorcycleScrapeRetry = 0;
	};

	unsigned Collect(State& state, Sound** out);
	void Stop(State& state, bool tracePlayer);
	void Place(State& state, const NiVector3& position);
}
