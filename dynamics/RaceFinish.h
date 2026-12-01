#pragma once
#include "RaceCore.h"

namespace RaceFinish
{
	enum Action : unsigned { None, End, Show, Close };
	struct PromptInput {
		Action action=None;
		bool armed=false, consuming=false;
		Action Update(Action next, bool down)
		{
			if (next!=action) { action=next; armed=!down; }
			if (!down) { consuming=false; armed=true; return None; }
			if (action!=None && armed) { armed=false; consuming=true; return action; }
			return None;
		}
		bool Blocks() const { return consuming || action!=None; }
	};
	struct PaceHistory {
		float time=0, distance=0, speed=0;
		bool sampled=false;
	};
	inline void Observe(PaceHistory& pace, float distance, float time)
	{
		if (!std::isfinite(distance) || !std::isfinite(time) || time<pace.time+2) return;
		float speed=(std::max)(0.0f,distance-pace.distance)/(time-pace.time);
		pace.speed=pace.sampled ? .65f*pace.speed+.35f*speed : speed;
		pace.sampled=true; pace.distance=distance; pace.time=time;
	}
	inline float Estimate(const RaceCore::Track& track, const RaceCore::Progress& progress,
		const PaceHistory& pace, unsigned laps, float now, float topSpeed)
	{
		if (progress.finished) return progress.finishTime;
		if (progress.dnf || !std::isfinite(now) || now<0 || !laps
			|| !std::isfinite(track.length) || track.length<=0 || !track.gateCount) return -1;
		float distance=(float)RaceCore::Score(track,progress);
		if (!std::isfinite(distance)) return -1;
		float maximum=std::isfinite(topSpeed) ? RaceCore::Clamp(topSpeed,12,48)*RaceCore::kUnits : 24*RaceCore::kUnits;
		float speed=maximum*.65f;
		if (pace.sampled && now>2) speed=.6f*pace.speed+.4f*(std::max)(0.0f,distance)/now;
		speed=RaceCore::Clamp(speed,2*RaceCore::kUnits,maximum);
		float remaining=(std::max)(0.0f,laps*track.length-distance);
		return now+(std::max)(.1f,remaining/speed);
	}
	struct Pass {
		bool ahead=false;
		bool Update(float gap, bool nearby)
		{
			if (!nearby) { ahead=false; return false; }
			if (gap < -180) ahead=true;
			if (ahead && gap>420) { ahead=false; return true; }
			return false;
		}
	};
	struct Row {
		char name[48]={}, car[64]={}, state[64]={}, time[24]={}, gap[24]={};
		bool player=false, estimated=false, dnf=false;
	};
	struct Board {
		Row rows[RaceCore::kRacers];
		char course[48]={}, summary[128]={}, prompt[320]={};
		char bestLap[48] = {};
		unsigned count=0, laps=0;
		bool final=false, quickFinish=false, estimated=false;
	};
}
