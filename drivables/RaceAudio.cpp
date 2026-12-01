#include "nvse/GameAPI.h"
#include "nvse/GameSound.h"
#include "drivables/RaceAudio.h"
#include "drivables/Log.h"
#include "dynamics/RaceCore.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace Drivables::RaceAudio
{
	enum Cue { CountCue, GoCue, CueCount };
	static constexpr const char* kPaths[] = {
		"Data\\Sound\\fx\\drivables\\race\\count.wav",
		"Data\\Sound\\fx\\drivables\\race\\go.wav",
	};
	static_assert(sizeof kPaths/sizeof *kPaths==CueCount);
	//the crowd: one bed loop at the finish, one at the stands, the finish cheer, near shouts and clapping
	static constexpr const char* kBeds[2] = {
		"Data\\Sound\\fx\\drivables\\race\\crowd\\bed_finish.wav",
		"Data\\Sound\\fx\\drivables\\race\\crowd\\bed_stand.wav",
	};
	static constexpr const char* kCheer = "Data\\Sound\\fx\\drivables\\race\\crowd\\cheer.wav";
	static constexpr const char* kNear[2] = {
		"Data\\Sound\\fx\\drivables\\race\\crowd\\shout.wav",
		"Data\\Sound\\fx\\drivables\\race\\crowd\\clap.wav",
	};
	constexpr UInt32 kStop=0xAD88F0, kSetVolume=0xAD89E0, kIsPlaying=0xAD8930, kSetMinMax=0xAD8BE0;
	constexpr UInt32 kFlags2D=BSGameSound::kFlag_2D | BSGameSound::kFlag_UnkBit8;
	//0x182, the file sound flags the engine places in the world before SetPos
	constexpr UInt32 kFlags3D=BSGameSound::kFlag_3D | BSGameSound::kFlag_UnkBit7 | BSGameSound::kFlag_UnkBit8;
	//the beds carry across the course, the near layer is heard from the stands only
	constexpr float kBedNear=1800, kBedFar=11000, kNearNear=400, kNearFar=4500, kCheerNear=1500, kCheerFar=12000;
	//racers inside kExciteRange lift an emitter from its resting level to full over kExciteEase seconds
	constexpr float kExciteRange=2200, kExciteEase=1.6f, kRestLevel=.55f;
	//the last lap lifts the resting level for the rest of the race
	constexpr float kFinalLapRestLevel = .8f, kFinalLapCheer = .9f;
	constexpr float kNearMin=.9f, kNearMax=2.6f;
	constexpr unsigned kShots=4;

	struct Voice { Sound sound; float gain=-1, age=0; };
	struct Emitter { NiVector3 at{}; Voice loop; float excitement=0, wait=0, check=0; bool placed=false; };
	static Emitter s_emitters[2];
	static Voice s_signal, s_shots[kShots];
	static unsigned s_shot=0;
	static bool s_allowed=false, s_countdown=true, s_go=false, s_failed=false, s_checkpointFailed=false;
	static float s_volume=.65f, s_cheerWait=0, s_roarWait=0;
	static float s_rest = kRestLevel;
	constexpr float kRoarLevel=.6f, kRoarGap=6.0f;
	static unsigned s_count=0, s_finished=0;
	static const RaceCore::Track* s_track=nullptr;

	static bool Live(const Voice& voice) { return voice.sound.soundKey!=0xFFFFFFFF; }
	static void Stop(Voice& voice)
	{
		if (Live(voice)) ThisCall<bool>(kStop,&voice.sound);
		voice=Voice();
	}
	static void Gain(Voice& voice, float gain)
	{
		if (!Live(voice) || !std::isfinite(gain)) return;
		gain=(std::max)(0.0f,(std::min)(gain,1.0f));
		if (std::fabs(gain-voice.gain)<.01f && gain!=0) return;
		ThisCall<bool>(kSetVolume,&voice.sound,gain);
		voice.gain=gain;
	}
	static bool Open(Voice& voice, const char* path, UInt32 flags)
	{
		Stop(voice);
		BSAudioManager::Get()->InitSoundPath(voice.sound,path,flags);
		if (Live(voice)) return true;
		if (!s_failed) Log("race audio: unavailable %s",path);
		s_failed=true;
		return false;
	}
	static bool PlayAt(Voice& voice, const char* path, const NiVector3& at, float gain, float nearDistance, float farDistance, bool loop)
	{
		if (!Open(voice,path,kFlags3D | (loop ? BSGameSound::kFlag_Loop : 0))) return false;
		voice.sound.SetPos(at);
		ThisCall<void>(kSetMinMax,&voice.sound,nearDistance,farDistance);
		Gain(voice,gain);
		voice.sound.Play();
		return true;
	}
	static void PlaySignal(Cue cue)
	{
		if (!s_countdown || !Open(s_signal,kPaths[cue],kFlags2D)) return;
		Gain(s_signal,.85f);
		s_signal.sound.Play();
	}
	static Voice& NextShot()
	{
		Voice& voice=s_shots[s_shot++%kShots];
		Stop(voice);
		return voice;
	}
	static void Silence()
	{
		for (auto& e:s_emitters) { Stop(e.loop); e.excitement=0; e.wait=0; e.check=0; e.placed=false; }
		for (auto& shot:s_shots) Stop(shot);
		Stop(s_signal);
		s_track=nullptr;
	}

	void Checkpoint()
	{
		if (!s_allowed) return;
		char path[MAX_PATH]="Data\\Sound\\fx\\drivables\\race\\checkpoint\\";
		BSWin32Audio* audio=BSWin32Audio::Get();
		//native picker fills a 260-byte path; InitSoundPath copies it into the owned sound.
		if (!audio || !audio->PickSoundFileFromFolder || !audio->PickSoundFileFromFolder(path)) {
			if (!s_checkpointFailed) Log("race audio: checkpoint folder unavailable");
			s_checkpointFailed=true;
			return;
		}
		Voice voice;
		BSAudioManager::Get()->InitSoundPath(voice.sound,path,kFlags2D);
		if (Live(voice)) {
			s_checkpointFailed=false;
			Gain(voice,.25f);
			voice.sound.Play();
		} else {
			if (!s_checkpointFailed) Log("race audio: checkpoint unavailable %s",path);
			s_checkpointFailed=true;
		}
	}

	//the finish bed sits at gate zero, the stand bed at the middle of the first stand,
	//or a third of the lap round where a course has no stands
	static void PlaceEmitters(const RaceCore::Track& track)
	{
		const RaceCore::Point finish=track.gates[0].p;
		s_emitters[0].at={finish.x,finish.y,finish.z+120};
		if (track.standCount) {
			const RaceCore::Stand& st=track.stands[0];
			s_emitters[1].at={(st.x0+st.x1)*.5f,st.y,st.z+150};
		}
		else {
			const RaceCore::Point other=track.gates[track.gateCount/3].p;
			s_emitters[1].at={other.x,other.y,other.z+120};
		}
		for (auto& e:s_emitters) e.placed=true;
	}

	void ReloadSettings(const char* path)
	{
		s_countdown=GetPrivateProfileIntA("Race","bCountdownBeep",1,path)!=0;
		int volume=(int)GetPrivateProfileIntA("Race","iCrowdVolume",65,path);
		s_volume=(std::max)(0,(std::min)(100,volume))*.01f;
		if (!s_countdown) Stop(s_signal);
		if (!s_volume) { for (auto& e:s_emitters) Stop(e.loop); for (auto& shot:s_shots) Stop(shot); }
		Log("race audio: countdown %u crowd volume %.0f%%",s_countdown,s_volume*100);
	}

	void Update(const RaceCore::Track* track, const RaceCore::Point* racers, unsigned count, float dt)
	{
		s_allowed=track && track->gateCount && std::isfinite(dt) && dt>0;
		if (!s_allowed) { if (s_track) Silence(); return; }
		dt=(std::min)(dt,.1f);
		if (track!=s_track) { Silence(); s_track=track; PlaceEmitters(*track); }
		s_cheerWait=(std::max)(0.0f,s_cheerWait-dt);
		s_roarWait=(std::max)(0.0f,s_roarWait-dt);
		if (Live(s_signal) && (s_signal.age+=dt)>1) Stop(s_signal);
		for (auto& shot:s_shots) if (Live(shot) && (shot.age+=dt)>6) Stop(shot);
		if (s_volume<=0) { for (auto& e:s_emitters) Stop(e.loop); return; }
		for (unsigned i=0;i<2;++i) {
			Emitter& e=s_emitters[i];
			float nearest=kExciteRange;
			for (unsigned r=0;r<count;++r) {
				float dx=racers[r].x-e.at.x, dy=racers[r].y-e.at.y;
				nearest=(std::min)(nearest,std::sqrt(dx*dx+dy*dy));
			}
			float target=1-nearest/kExciteRange;
			e.excitement+=(target-e.excitement)*(1-std::exp(-dt/kExciteEase));
			float level = s_volume * (s_rest + (1 - s_rest) * e.excitement);
			//sound loading is asynchronous; a new voice gets three seconds before its first query
			if ((e.check-=dt)<=0) {
				e.check=3;
				if (!Live(e.loop) || !ThisCall<bool>(kIsPlaying,&e.loop.sound))
					PlayAt(e.loop,kBeds[i],e.at,level,kBedNear,kBedFar,true);
			}
			Gain(e.loop,level);
			//the stands shout and clap while racers are close, more often the closer they are
			if (i==1 || !track->standCount) {
				e.wait-=dt;
				if (e.excitement>.35f && e.wait<=0) {
					NiVector3 at=e.at;
					at.x+=(float)(std::rand()%1200-600); at.y+=(float)(std::rand()%240-120);
					Voice& shot=NextShot();
					PlayAt(shot,kNear[std::rand()%2],at,s_volume*(.5f+.5f*e.excitement),kNearNear,kNearFar,false);
					e.wait=kNearMax-(kNearMax-kNearMin)*e.excitement+(float)(std::rand()%100)*.006f;
				}
			}
		}
	}

	static void Cheer(float strength)
	{
		if (!s_allowed || s_volume<=0 || !s_emitters[0].placed) return;
		Voice& shot=NextShot();
		PlayAt(shot,kCheer,s_emitters[0].at,s_volume*strength,kCheerNear,kCheerFar,false);
		s_cheerWait=1.1f;
	}
	void Roar(const RaceCore::Point& at)
	{
		if (!s_allowed || s_volume <= 0 || s_roarWait > 0) return;
		Voice& shot = NextShot();
		PlayAt(shot, kCheer, { at.x, at.y, at.z + 120 }, s_volume * kRoarLevel, kCheerNear, kCheerFar, false);
		s_roarWait = kRoarGap;
	}
	void Start()
	{
		Stop(s_signal);
		for (auto& shot:s_shots) Stop(shot);
		s_count=s_finished=0; s_go=false; s_cheerWait=0;
		s_rest = kRestLevel;
	}
	void Count(unsigned number)
	{
		if (number<1 || number>3 || s_go || (s_count && number>=s_count)) return;
		s_count=number;
		PlaySignal(CountCue);
	}
	bool CountdownSounds() { return s_countdown; }
	void Go()
	{
		if (s_go) return;
		s_go=true;
		PlaySignal(GoCue);
		Cheer(.55f);
	}
	void Cancel()
	{
		Stop(s_signal);
		s_go=true;
	}
	void Finished(unsigned racer)
	{
		if (racer>=RaceCore::kRacers || (s_finished&(1u<<racer))) return;
		s_finished|=1u<<racer;
		//the player's finish always cheers, a field finish waits out the last cheer
		if (racer==0) Cheer(1.0f);
		else if (s_cheerWait<=0) Cheer(.75f);
	}
	void FinalLap()
	{
		if (s_rest == kFinalLapRestLevel) return;
		s_rest = kFinalLapRestLevel;
		Cheer(kFinalLapCheer);
	}
	void Reset()
	{
		Silence();
		s_allowed=s_go=false;
		s_count=s_finished=0; s_cheerWait=0;
		s_rest = kRestLevel;
	}
}
