#include "../dynamics/RaceMount.h"
#include <cstdio>

static int s_failures=0;
static void Check(bool ok, const char* what)
{
	std::printf("%s %s\n",ok ? "PASS" : "FAIL",what);
	if (!ok) ++s_failures;
}
static bool Near(float a, float b) { return std::fabs(a-b)<1e-5f; }

int main()
{
	using namespace RaceMount;
	const float sprint=1.77f, trot=.43f;
	RaceCore::Personality mid{.5f,.5f,.5f,.5f};
	Energy e;
	Check(kRemountSeconds==25,"remount window is 25 seconds");
	Check(Near(PaceScale(e,-1,mid,false,sprint,trot),1) && !e.resting,"unknown stamina keeps the cruise");
	Check(Near(PaceScale(e,-1,mid,true,sprint,trot),1),"unknown stamina never sprints");
	Check(Near(PaceScale(e,1,mid,false,sprint,trot),1) && !e.resting,"full bank cruises");
	//rest threshold for a middling rider is .285, resume .50
	Check(Near(PaceScale(e,.3f,mid,false,sprint,trot),1) && !e.resting,"above the rest line the cruise holds");
	Check(Near(PaceScale(e,.28f,mid,false,sprint,trot),trot) && e.resting,"below the rest line the rider trots");
	Check(Near(PaceScale(e,.5f,mid,false,sprint,trot),trot) && e.resting,"resting holds through the hysteresis band");
	Check(Near(PaceScale(e,.49f,mid,false,sprint,trot),trot) && e.resting,"just under the resume line still trots");
	Check(Near(PaceScale(e,.51f,mid,false,sprint,trot),1) && !e.resting,"over the resume line the cruise returns");
	Check(Near(PaceScale(e,.49f,mid,false,sprint,trot),1) && !e.resting,"back inside the band the cruise stays");
	//the finish sprint overrides the rest state while the bank has anything left
	Energy f; f.resting=true;
	Check(Near(PaceScale(f,.2f,mid,true,sprint,trot),sprint) && f.resting,"finish sprints on a resting horse");
	Check(Near(PaceScale(f,.15f,mid,true,sprint,trot),trot),"finish at the floor drops to the trot");
	Check(Near(PaceScale(f,.1f,mid,true,sprint,trot),trot) && f.resting,"finish with an empty bank trots");
	Energy g;
	Check(Near(PaceScale(g,.05f,mid,true,sprint,trot),trot) && g.resting,"an empty finish enters rest");
	//aggression lowers the rest line, composure raises the resume line
	RaceCore::Personality bold{1,1,1,0}, timid{0,0,0,1};
	Energy b, t;
	PaceScale(b,.25f,bold,false,sprint,trot); PaceScale(t,.25f,timid,false,sprint,trot);
	Check(!b.resting && t.resting,"the bold rider presses on where the timid one rests");
	PaceScale(b,.2f,bold,false,sprint,trot); Check(b.resting,"even the bold rider rests at .2");
	PaceScale(b,.5f,bold,false,sprint,trot); PaceScale(t,.5f,timid,false,sprint,trot);
	Check(!b.resting && t.resting,"the composed rider waits for a fuller bank");
	PaceScale(t,.56f,timid,false,sprint,trot); Check(!t.resting,"the composed rider resumes at .56");
	//out of range personalities and fractions clamp rather than wander
	RaceCore::Personality wild{5,-3,9,-2};
	Energy w;
	Check(Near(PaceScale(w,.1f,wild,false,sprint,trot),trot) && w.resting,"clamped aggression still rests");
	Check(Near(PaceScale(w,.46f,wild,false,sprint,trot),1) && !w.resting,"clamped composure resumes at .45");
	Check(Near(PaceScale(w,std::numeric_limits<float>::quiet_NaN(),wild,true,sprint,trot),1),"nan stamina reads as unknown");
	std::printf("%d failure%s\n",s_failures,s_failures==1 ? "" : "s");
	return s_failures ? 1 : 0;
}
