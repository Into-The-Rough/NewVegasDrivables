#define main IvanpahHarnessMain
#include "RaceHarness.cpp"
#undef main
int main(int argc,char** argv)
{
	assert(argc==2);
	FILE* f=std::fopen(argv[1],"r"); assert(f);
	char line[512]; unsigned count;
	while (std::fgets(line,sizeof line,f)) {
		if (std::sscanf(line,"track %u %f %f",&count,&track.length,&track.halfWidth)==3) continue;
		if (!std::strncmp(line,"point ",6)) {
			auto& p=track.points[track.count++]; assert(std::sscanf(line+6,"%f %f %f",&p.x,&p.y,&p.z)==3);
		}
		if (!std::strncmp(line,"gate ",5)) {
			auto& g=track.gates[track.gateCount++];
			assert(std::sscanf(line+5,"%f %f %f %f %f %f %f",&g.distance,&g.p.x,&g.p.y,&g.p.z,&g.forward.x,&g.forward.y,&g.halfWidth)==7);
		}
		if (!std::strncmp(line,"hazard ",7)) {
			assert(track.hazardCount<kMaxHazards);
			auto& h=track.hazards[track.hazardCount++];
			assert(std::sscanf(line+7,"%f %f %f %f",&h.distance,&h.lateral,&h.halfWidth,&h.halfLength)==4);
			assert(ValidHazard(track,h));
		}
	}
	std::fclose(f); assert(count==track.count);
 BuildLine(track);Gates();Laps();
 for(unsigned i=1;i<=8;++i){Circuit(i,.02f);Circuit(i,.1f);Circuit(i,.02f,kCatchupMax);Circuit(i,.1f,kCatchupMax);}
 PackCircuit(.02f);PackCircuit(.1f);
 std::puts("oval circuit, checkpoints, catch-up and eight-car pack contracts passed");
}
