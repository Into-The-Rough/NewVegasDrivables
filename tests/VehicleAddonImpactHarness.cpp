#include "../audio/VehicleImpactMixer.h"
#include <cassert>
#include <cstring>
#include <cstdio>
int main()
{
	using namespace VehicleImpact;
	ImpactProfile global, red, blue;
	global.banks[kClass_GenericRigid].hitFolder = "fx\\global\\";
	global.globalCooldown = 0;
	global.sameTargetCooldown = 0.5f;
	red.banks[kClass_GenericRigid].hitFolder = "fx\\red\\";
	blue.banks[kClass_GenericRigid].hitFolder = "fx\\blue\\";
	Dispatcher dispatcher;
	dispatcher.SetProfile(&global);
	dispatcher.SetBanks(&red, 1u << kClass_GenericRigid);
	Contact contact;
	contact.refID = 7;
	contact.inwardSpeed = 12;
	contact.energyKJ = 25;
	contact.destructibleClass = kClass_GenericRigid;
	dispatcher.BeginFrame(0.016f);
	dispatcher.Submit(contact);
	Frame frame;
	dispatcher.EndFrame(frame);
	assert(frame.requestCount == 1 && !std::strcmp(frame.requests[0].folder, "fx\\red\\"));
	const char* retained = frame.requests[0].folder;
	dispatcher.SetBanks(&blue, 1u << kClass_GenericRigid);
	dispatcher.BeginFrame(0.016f);
	dispatcher.Submit(contact);
	dispatcher.EndFrame(frame);
	assert(frame.requestCount == 0);
	dispatcher.BeginFrame(0.6f);
	dispatcher.Submit(contact);
	dispatcher.EndFrame(frame);
	assert(frame.requestCount == 1 && !std::strcmp(frame.requests[0].folder, "fx\\blue\\"));
	assert(!std::strcmp(retained, "fx\\red\\"));
	dispatcher.SetBanks(nullptr, 0);
	dispatcher.BeginFrame(0.6f);
	dispatcher.Submit(contact);
	dispatcher.EndFrame(frame);
	assert(frame.requestCount == 1 && !std::strcmp(frame.requests[0].folder, "fx\\global\\"));
	std::puts("vehicle addon impact routing: passed");
}
