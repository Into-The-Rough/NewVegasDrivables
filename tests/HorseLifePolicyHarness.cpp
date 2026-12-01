#include "../drivables/HorseLifePolicy.h"
#include <cassert>
#include <cstdio>
#include <limits>

static HorseLifePolicy::State Run(float dt)
{
    HorseLifePolicy::State state;
    for (int i=0;i<=int(8/dt);++i) {
        float t=i*dt;
        float speed=t<2?180*t:t<4?360:t<5?360*(5-t):0;
        state.Step(speed,.5f,dt,true);
        float weights[4];state.Weights(t>=5,weights);
        float sum=0;for(float w:weights){assert(w>=0&&w<=1);sum+=w;}
        assert(std::fabs(sum-1)<.00001f);
        if(t>1&&t<1.5f)assert(state.balance>.45f);
        if(t>3.7f&&t<4)assert(std::fabs(state.balance)<.07f);
        if(t>4.7f&&t<4.9f)assert(state.balance<-.6f);
    }
    assert(std::fabs(state.balance)<.005f&&state.resting>2.9f);
    return state;
}
int main()
{
    auto a=Run(1.f/30),b=Run(1.f/60),c=Run(1.f/144);
    assert(std::fabs(a.recovery-c.recovery)<.006f);
    HorseLifePolicy::State state;
    state.Step(0,0,.016f,true);state.Step(100,0,.016f,true);
    assert(state.balance==0);
    for(int i=1;i<120;++i)state.Step(-i*2,0,1.f/60,true);
    assert(state.balance<-.2f);
    state.Step(-240,0,1.f/60,false);assert(state.balance==0);
    state.Step(-240,0,1.f/60,true);assert(state.balance==0);
    auto previous=state;state.Step(100,.8f,0,true);assert(state.lastSpeed==previous.lastSpeed);
    state.Step(500,.8f,2,true);assert(state.balance==0&&state.lastSpeed==500);
    state.Step(std::numeric_limits<float>::quiet_NaN(),0,.016f,true);assert(state.lastSpeed==500);
    for(int i=0;i<600;++i)state.Step(0,1,1.f/60,true);
    assert(state.recovery>.9f);
    float recovery=state.recovery;state.Step(0,0,1.f/60,true);assert(state.recovery<recovery&&state.recovery>.9f);
    puts("horse life policy: acceleration, coast, brake, reverse, pause, interruption and recovery passed");
}
