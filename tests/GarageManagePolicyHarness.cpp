#include <cassert>
#include <cstdio>
#include "drivables/GarageManagePolicy.h"

using namespace Drivables::GarageManagePolicy;

int main()
{
	State state;
	assert(state.Choose(Choice::Send) == Choice::Count);
	state.Open(true, true, true);
	assert(state.open && state.focus == Choice::Send);
	state.Move(-1);
	assert(state.focus == Choice::Cancel);
	state.Move(1);
	state.Move(1);
	assert(state.focus == Choice::Scrap);
	//scrap asks again and only scrap or cancel can be chosen while it does
	assert(state.Choose(Choice::Scrap) == Choice::Count && state.open && state.confirming && state.focus == Choice::Cancel);
	assert(state.Choose(Choice::Send) == Choice::Count && state.Choose(Choice::SendAll) == Choice::Count);
	state.Move(1);
	assert(state.focus == Choice::Scrap);
	state.Move(1);
	assert(state.focus == Choice::Cancel);
	state.Back();
	assert(state.open && !state.confirming && state.focus == Choice::Scrap);
	assert(state.Choose(Choice::Scrap) == Choice::Count);
	assert(state.Choose(Choice::Scrap) == Choice::Scrap && !state.open && !state.confirming);
	//a refused action is skipped by focus and cannot be clicked
	state.Open(false, false, true);
	assert(state.focus == Choice::SendAll);
	state.Move(1);
	assert(state.focus == Choice::Cancel);
	state.Move(1);
	assert(state.focus == Choice::SendAll);
	assert(state.Choose(Choice::Send) == Choice::Count && state.Choose(Choice::Scrap) == Choice::Count && !state.confirming);
	assert(state.Choose(Choice::Cancel) == Choice::Cancel && !state.open);
	state.Open(false, false, false);
	assert(state.focus == Choice::Cancel);
	state.Back();
	assert(!state.open);
	std::puts("GarageManagePolicyHarness passed");
}
