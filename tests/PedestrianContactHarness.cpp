#include "dynamics/PedestrianContact.h"
#include <cassert>
#include <cstdio>
#include <cstring>
#include <limits>
#include <thread>

using namespace PedestrianContact;

int main()
{
	float nan = std::numeric_limits<float>::quiet_NaN();
	auto reason = [](const char* actual, const char* expected) { assert(actual && !std::strcmp(actual, expected)); };
	assert(!SnagRelease(0.01f, 10, 30));
	assert(!SnagRelease(4.9f, 0, 30));
	reason(SnagRelease(0.01f, 31, 30), "snag-stretched");
	reason(SnagRelease(5, 0, 30), "safety-timeout");
	reason(SnagRelease(nan, 0, 30), "nonfinite");
	reason(SnagRelease(0, nan, 30), "nonfinite");
	reason(SnagRelease(0, 0, nan), "nonfinite");

	Mailbox mail;
	Binding b{1, 100, {200, 201, 202, 203}};
	mail.Bind(0, b);
	Contact contact;
	assert(!mail.Match(101, 200, contact));
	assert(!mail.Match(100, 999, contact));
	assert(mail.Match(100, 202, contact) && contact.ticket == 1 && contact.bone == 2);
	contact.hullPivot[0] = 12;
	mail.Push(contact);
	assert(!mail.Match(100, 202, contact));
	auto got = mail.Take(0);
	assert(got.ticket == 1 && got.hullPivot[0] == 12);
	assert(!mail.Match(100, 202, contact));
	assert(!mail.Take(0).ticket);

	b.ticket = 2;
	mail.Bind(0, b);
	mail.Push(got);
	assert(!mail.Take(0).ticket);
	assert(mail.Match(100, 202, contact) && contact.ticket == 2);
	mail.Reset();
	mail.Push(contact);
	assert(!mail.Take(0).ticket);
	for (unsigned i = 0; i < kCapacity; ++i) {
		Binding item{i + 10, i + 1000, {i + 2000, 0, 0, 0}};
		mail.Bind(i, item);
	}
	for (unsigned i = 0; i < kCapacity; ++i) {
		assert(mail.Match(i + 1000, i + 2000, contact));
		assert(contact.ticket == i + 10);
		mail.Push(contact);
	}
	for (unsigned i = 0; i < kCapacity; ++i) assert(mail.Take(i).ticket == i + 10);

	std::atomic<bool> running{true};
	std::thread solver([&] {
		while (running.load()) {
			Contact c;
			if (mail.Match(100, 200, c)) { c.hullPivot[0] = (float)c.ticket; mail.Push(c); }
		}
	});
	for (unsigned ticket = 100; ticket < 100100; ++ticket) {
		mail.Bind(0, {ticket, 100, {200, 0, 0, 0}});
		auto c = mail.Take(0);
		assert(!c.ticket || (c.ticket == ticket && c.hullPivot[0] == (float)ticket));
		if (!(ticket % 7)) mail.Reset();
	}
	running.store(false);
	solver.join();
	puts("PASS pedestrian stretch release, exact-body contact, stale tickets and concurrent reset");
}
