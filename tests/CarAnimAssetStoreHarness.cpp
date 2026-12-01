#include "../drivables/CarAnimAssetStore.h"
#include <cassert>
#include <cstdio>

struct Definition { std::string id; };
struct Runtime { int form = 0; };
using Assets = CarAnimAssets::Store<Definition, Runtime>;

int main()
{
	Assets store;
	std::vector<Definition> definitions;
	for (unsigned i = 0; i < CarAnimAssets::kCapacity; ++i)
		definitions.push_back({"example:car" + std::to_string(i)});
	assert(store.Bind(definitions));
	assert(!store.Bind(definitions));
	auto last = store.Find("example:car1023");
	assert(last == 1023);
	assert(store.Find("missing:car") == CarAnimAssets::kInvalid);
	assert(!store.Get(last));
	unsigned builds = 0;
	assert(store.Prepare(last, [&](const Definition& d, Runtime& r) {
		++builds;
		assert(d.id == "example:car1023");
		assert(!store.Get(last));
		assert(!store.Prepare(last, [](const auto&, auto&) { assert(false); return true; }));
		assert(store.Prepare(1, [](const auto&, auto& other) { other.form = 2; return true; }));
		r.form = 10;
		return true;
	}));
	assert(builds == 1 && store.Get(last)->form == 10 && store.Get(1)->form == 2);
	const Runtime* published = store.Get(last);
	assert(store.Prepare(last, [](const auto&, auto&) { assert(false); return false; }));
	assert(!store.Prepare(0, [](const auto&, auto& r) { r.form = 123; return false; }));
	assert(!store.Get(0));
	assert(!store.Prepare(0, [](const auto&, auto&) { assert(false); return true; }));
	assert(store.Get(last) == published && published->form == 10);
	Assets overflow;
	auto tooMany = definitions;
	tooMany.push_back({"example:overflow"});
	assert(!overflow.Bind(tooMany));
	assert(!overflow.Get(0));
	assert(overflow.Find("example:car0") == CarAnimAssets::kInvalid);
	assert(!store.Get(CarAnimAssets::kInvalid));
	assert(!store.Prepare(CarAnimAssets::kInvalid, [](const auto&, auto&) { assert(false); return true; }));
	std::puts("car animation asset store: passed");
}
