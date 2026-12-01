#include "dynamics/RaceCorridor.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>

static RaceCore::Track track;
static bool Contains(const RaceCorridor::Plan& plan, RaceCorridor::Coord c)
{
	for (unsigned i=0;i<plan.count;++i) if (plan.cells[i]==c) return true;
	return false;
}
int main(int argc,char** argv)
{
	assert(argc==2);
	FILE* file=std::fopen(argv[1],"r"); assert(file);
	char line[512]; unsigned count=0;
	while (std::fgets(line,sizeof line,file)) {
		if (std::sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3) continue;
		if (!std::strncmp(line,"point ",6)) {
			auto& p=track.points[track.count++];
			assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);
		}
	}
	std::fclose(file); assert(track.count==count);
	assert(RaceCorridor::CellAt({-.25f,-4096.25f,0})==RaceCorridor::Coord({-1,-2}));
	assert(RaceCorridor::Build(track,std::numeric_limits<float>::infinity(),20).full);
	unsigned maxHeld=0, maxWanted=0, samples=0;
	for (float speed:{12.0f,20.0f,35.0f,48.0f}) {
		struct Held { RaceCorridor::Coord coord; float until; };
		Held held[RaceCorridor::kMaxCells]; unsigned heldCount=0;
		float step=track.length/track.count;
		for (unsigned sample=0;sample<track.count*2;++sample) {
			float distance=sample*step;
			auto plan=RaceCorridor::Build(track,distance,speed);
			assert(!plan.full);
			maxWanted=(std::max)(maxWanted,plan.count);
			float now=distance/(speed*RaceCore::kUnits);
			for (unsigned i=0;i<heldCount;) {
				if (held[i].until<now) held[i]=held[--heldCount]; else ++i;
			}
			for (unsigned i=0;i<plan.count;++i) {
				unsigned j=0;for (;j<heldCount;++j) if (held[j].coord==plan.cells[i]) break;
				if (j==heldCount) { assert(heldCount<RaceCorridor::kMaxCells); held[heldCount++].coord=plan.cells[i]; }
				held[j].until=now+RaceCorridor::kReleaseDelay;
			}
			maxHeld=(std::max)(maxHeld,heldCount);
			float horizon=speed*speed*RaceCore::kUnits/10+1200;
			for (float ahead=-4096;ahead<=horizon;ahead+=256) {
				auto road=RaceCore::At(track,distance+ahead);
				RaceCore::Point side{road.forward.y,-road.forward.x,0};
				for (int lane=-1;lane<=1;++lane)
					assert(Contains(plan,RaceCorridor::CellAt(road.p+side*(lane*track.halfWidth))));
			}
			++samples;
		}
	}
	std::printf("corridor coverage: %u route/speed samples across two laps; max wanted %u, retained %u / %u\n",
		samples,maxWanted,maxHeld,RaceCorridor::kMaxCells);
}
