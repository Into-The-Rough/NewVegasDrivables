#include "PlaneFlightSim.h"
#include "../dynamics/PlaneStunts.h"
#include <limits>

static const Aircraft& kStunt = PlaneSpec::kBiplane;

static float Bank(const Sim& sim) { return std::atan2(sim.l.z, sim.u.z); }
static float Nose(const Sim& sim) { return std::asin(Clamp(sim.f.z, -1, 1)); }

static Sim Airborne(float speed)
{
	Sim sim;sim.spec=&kStunt;sim.position.z=600;sim.velocity={speed,0,0};
	sim.s.grounded=false;sim.s.spool=1;sim.s.throttle=1;sim.rate=true;
	return sim;
}

struct Flown { float seconds=-1, bank=0, nose=0, height=0, heading=0, up=0; };

static Flown Fly(PlaneStunts::Kind kind,float speed,float rate)
{
	float dt=1/rate;
	Sim sim=Airborne(speed);
	float start=sim.position.z;
	PlaneStunts::Move move;PlaneStunts::Begin(move,kind,Bank(sim));
	Flown out;
	for(int i=0;i<int(15*rate);++i) {
		float pitch=0,roll=0;
		bool going=PlaneStunts::Steer(move,Bank(sim),Nose(sim),-sim.omega.y,dt,pitch,roll);
		sim.Step(dt,i*dt,pitch,roll,true);
		if(!going) { out.seconds=i*dt;break; }
	}
	out.bank=Bank(sim);out.nose=Nose(sim);out.height=sim.position.z-start;
	out.heading=std::atan2(sim.velocity.y,sim.velocity.x);out.up=sim.u.z;
	return out;
}

int main()
{
	using PlaneStunts::Kind;
	for(float rate:{30.0f,60.0f,144.0f}) {
		for(Kind kind:{Kind::RollLeft,Kind::RollRight}) {
			Flown f=Fly(kind,50,rate);
			std::printf("%.0f fps %s: %.2f s, ends bank %.2f nose %.2f, height %+.0f m\n",rate,PlaneStunts::Name(kind),f.seconds,f.bank,f.nose,f.height);
			assert(f.seconds>.8f&&f.seconds<2.5f&&std::fabs(f.bank)<.15f&&f.height>-30);
		}
		Flown loop=Fly(Kind::Loop,60,rate);
		std::printf("%.0f fps loop: %.2f s, ends bank %.2f nose %.2f heading %.2f, height %+.0f m\n",rate,loop.seconds,loop.bank,loop.nose,loop.heading,loop.height);
		assert(loop.seconds>2&&loop.seconds<12&&std::fabs(loop.bank)<.15f&&std::fabs(loop.nose)<.15f&&std::fabs(loop.heading)<.3f&&loop.up>.9f);
		Flown turn=Fly(Kind::Immelmann,60,rate);
		std::printf("%.0f fps Immelmann: %.2f s, ends bank %.2f nose %.2f heading %.2f, height %+.0f m\n",rate,turn.seconds,turn.bank,turn.nose,turn.heading,turn.height);
		assert(turn.seconds>2&&turn.seconds<12&&std::fabs(turn.bank)<.15f&&std::fabs(turn.nose)<.15f
			&&std::fabs(std::fabs(turn.heading)-kPi)<.35f&&turn.up>.9f&&turn.height>40);
	}
	{
		//too slow to get over the top: it pulls what it can and hands the plane back by the time limit
		Flown slow=Fly(Kind::Loop,26,60);
		std::printf("loop from 26 m/s: handed back after %.2f s\n",slow.seconds);
		assert(slow.seconds>0&&slow.seconds<=PlaneStunts::kLoopSeconds+.1f);
	}
	{
		//a double tap asks, a held key or a slow second press does not
		constexpr float dt=1.0f/60;
		PlaneStunts::Taps taps;
		bool none[4]={},left[4]={true,false,false,false},back[4]={false,false,false,true};
		Kind asked=Kind::None;
		for(int i=0;i<40;++i) asked=PlaneStunts::Tap(taps,i<6||(i>=12&&i<18)?left:none,dt)!=Kind::None?Kind::RollLeft:asked;
		assert(asked==Kind::RollLeft);
		PlaneStunts::Taps held;asked=Kind::None;
		for(int i=0;i<120;++i) { Kind k=PlaneStunts::Tap(held,i<60||i>=64?back:none,dt);if(k!=Kind::None)asked=k; }
		assert(asked==Kind::None);
		PlaneStunts::Taps slow;asked=Kind::None;
		for(int i=0;i<60;++i) { Kind k=PlaneStunts::Tap(slow,i<4||(i>=30&&i<34)?back:none,dt);if(k!=Kind::None)asked=k; }
		assert(asked==Kind::None);
		PlaneStunts::Taps quick;asked=Kind::None;
		for(int i=0;i<60;++i) { Kind k=PlaneStunts::Tap(quick,i<4||(i>=10&&i<14)?back:none,dt);if(k!=Kind::None)asked=k; }
		assert(asked==Kind::Immelmann);
		PlaneStunts::Tap(quick,none,std::numeric_limits<float>::quiet_NaN());
		PlaneStunts::Move bad;PlaneStunts::Begin(bad,Kind::Loop,0);
		float pitch=1,roll=1;
		assert(!PlaneStunts::Steer(bad,std::numeric_limits<float>::quiet_NaN(),0,0,dt,pitch,roll)&&pitch==0&&roll==0&&bad.kind==Kind::None);
	}
	std::printf("plane stunts ok\n");
}
