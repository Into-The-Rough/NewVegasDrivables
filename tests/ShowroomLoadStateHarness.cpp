#include "../drivables/ShowroomLoadState.h"

#include <cassert>
#include <cstdio>
#include <string>
#include <vector>

using namespace Drivables::ShowroomLoading;

struct Backend {
	struct Model { int refs = 0; } studio, car;

	struct Request { Model* result = nullptr; };

	std::vector<std::string> paths;
	Status completion = Status::Pending;
	unsigned outstanding = 0, maximum = 0, retired = 0;

	void Start(const char* path, Request&)
	{
		paths.emplace_back(path);
		assert(++outstanding == 1);
		maximum = outstanding > maximum ? outstanding : maximum;
		completion = Status::Pending;
	}

	Status Poll(Request&) { return completion; }

	Model* Take(Request& request)
	{
		assert(completion != Status::Pending && outstanding == 1);
		--outstanding;
		++retired;
		Model* result = request.result;
		request.result = nullptr;
		return result;
	}

	void Release(Model*& model)
	{
		if (model) assert(--model->refs >= 0);
		model = nullptr;
	}
};

struct Engine : Backend {
	Request* activeRequest = nullptr;

	void Start(const char* path, Request& request)
	{
		Backend::Start(path, request);
		activeRequest = &request;
	}

	void Complete(bool good = true)
	{
		assert(outstanding == 1);
		completion = good ? Status::Ready : Status::Failed;
		if (good) {
			activeRequest->result = paths.back().find("studio.nif") != std::string::npos ? &studio : &car;
			++activeRequest->result->refs;
		}
	}
};

struct Host {
	Engine engine;
	LoadState<Engine> loader{engine};
	unsigned builds = 0, attaches = 0, detaches = 0, frees = 0, clears = 0, selects = 0, resets = 0;
	uint32_t model = 0;
	bool attached = false, scene = false;

	bool Resolve(uint32_t formID, char (&path)[260])
	{
		if (formID >= 900) return false;
		std::snprintf(path, sizeof(path), "Meshes\\v%u.nif", formID);
		return true;
	}

	void Select(uint32_t formID, const char* path)
	{
		++selects;
		loader.Select(formID, path);
	}

	void Reset() { ++resets; }

	void Tick() { loader.Tick(); }

	Status Current() { return loader.Current(); }

	void Clear()
	{
		++clears;
		loader.Clear();
	}

	bool Build(uint32_t formID, const char*)
	{
		assert(!attached && loader.Current() == Status::Ready && loader.Selected() == formID);
		++builds;
		scene = true;
		model = formID;
		return true;
	}

	bool Attach()
	{
		assert(!attached && scene);
		++attaches;
		attached = true;
		return true;
	}

	void Detach()
	{
		assert(attached);
		++detaches;
		attached = false;
	}

	void Free()
	{
		assert(!attached);
		if (scene) ++frees;
		scene = false;
		model = 0;
	}
};

struct Menu {
	Host host;
	PreviewState<Host> preview{host};
	double now = 0;

	//one game frame: main loop, the garage's draw, the full screen showroom's draw over it, end of the menu frame
	View Frame(uint32_t formID, bool complete = true, bool showroom = false)
	{
		preview.Update();
		if (complete && host.engine.outstanding) host.engine.Complete();
		View view = formID ? preview.Draw(formID, now) : View::None;
		View over = formID && showroom ? preview.Draw(formID, now) : view;
		assert(over == view);
		if (view == View::Render) assert(host.attached && host.model == formID);
		preview.EndFrame();
		//the scene is in the menu scene graph only after a frame that rendered it
		assert(host.attached == (view == View::Render));
		assert(preview.Attached() == host.attached);
		now += 1.0 / 60;
		return view;
	}

	View Settle(uint32_t formID)
	{
		View view = View::None;
		for (unsigned i = 0; i < 60 && view != View::Render; ++i) view = Frame(formID);
		return view;
	}
};

static void Preview()
{
	Menu menu;
	Host& host = menu.host;
	Engine& engine = host.engine;
	assert(menu.Settle(1) == View::Render);
	assert(engine.paths.size() == 2 && host.builds == 1 && host.attaches == 1);
	assert(menu.Frame(1, true, true) == View::Render);

	//close and reopen on the same ride keeps the scene and both models, the first frame back renders
	unsigned selects = host.selects, resets = host.resets;
	menu.preview.Hide();
	assert(!host.attached && host.scene && engine.studio.refs == 1 && engine.car.refs == 1);
	assert(menu.Frame(1) == View::Render);
	assert(engine.paths.size() == 2 && host.builds == 1 && host.attaches == 2 && host.clears == 0);
	assert(host.selects == selects && host.resets == resets + 1);

	//another tab draws no preview, the scene leaves the graph that frame and the request after the limit
	for (unsigned i = 0; i < kFrameLimit + 1; ++i) menu.Frame(0);
	assert(!menu.preview.Requested() && host.scene && host.detaches == 2);
	assert(menu.Frame(1) == View::Render && host.builds == 1 && engine.paths.size() == 2);

	//rows passed at key repeat speed never reach the loader
	for (uint32_t row = 2; row <= 9; ++row)
		for (unsigned i = 0; i < 3; ++i) assert(menu.Frame(row) == View::Loading);
	assert(engine.paths.size() == 2 && host.builds == 1 && host.selects == selects);
	assert(menu.preview.Requested() == 1);

	//resting on a row loads only its vehicle, the studio stays
	unsigned frames = 1;
	while (menu.Frame(9) != View::Render) assert(++frames < 60);
	assert(frames >= kSelectionRest * 60 - 1);
	assert(host.selects == selects + 1 && engine.paths.size() == 3 && engine.paths.back() == "Meshes\\v9.nif");
	assert(host.builds == 2 && engine.studio.refs == 1 && engine.car.refs == 1);

	//going back to the built row also waits for the rest
	assert(menu.Frame(8) == View::Loading && menu.Frame(9) == View::Render);

	//a ride with no model shows no preview and never loads, returning to the built ride does not reload it
	unsigned before = engine.paths.size();
	selects = host.selects;
	for (unsigned i = 0; i < 30; ++i) assert(menu.Frame(950) == View::None);
	assert(menu.Settle(9) == View::Render);
	assert(engine.paths.size() == before && host.selects == selects && host.builds == 2);

	//a failed load shows no preview, does not retry every frame, and retries on the next open
	for (unsigned i = 0; i < 30; ++i) menu.Frame(10, false);
	assert(engine.outstanding == 1 && engine.paths.back() == "Meshes\\v10.nif");
	engine.Complete(false);
	assert(menu.Frame(10) == View::None);
	before = engine.paths.size();
	for (unsigned i = 0; i < 10; ++i) assert(menu.Frame(10) == View::None);
	assert(engine.paths.size() == before);
	menu.preview.Hide();
	assert(host.clears == 1);
	assert(menu.Settle(10) == View::Render);

	//world reset frees the scene and both models, the next open loads from scratch
	menu.preview.Release();
	assert(!host.attached && !host.scene && host.frees == 1 && host.clears == 2);
	assert(engine.studio.refs == 0 && engine.car.refs == 0);
	before = engine.paths.size();
	assert(menu.Settle(10) == View::Render);
	assert(engine.paths.size() == before + 2 && host.builds == 4);

	//a reset while a load is in flight drops its result
	menu.preview.Release();
	menu.Frame(11, false);
	menu.Frame(11, false);
	assert(engine.outstanding == 1);
	menu.preview.Release();
	engine.Complete();
	host.Tick();
	assert(engine.outstanding == 0 && engine.studio.refs == 0 && engine.car.refs == 0 && !host.scene);
	assert(engine.maximum == 1);
	std::puts("PASS showroom preview: kept across close and tab switch, selection rest, scrolled rows never load, reset release");
}

int main()
{
	assert(TaskStatus(1, 2) == Status::Pending);
	assert(TaskStatus(3, 2) == Status::Pending);
	assert(TaskStatus(4, 2) == Status::Pending);
	assert(TaskStatus(5, 2) == Status::Pending);
	assert(TaskStatus(5, 1) == Status::Ready);
	assert(TaskStatus(6, 2) == Status::Failed);
	assert(TaskStatus(0, 1) == Status::Failed);
	assert(TaskStatus(1, 1) == Status::Failed);
	Engine engine;
	LoadState<Engine> state(engine);
	assert(state.Current() == Status::Empty);
	state.Select(1, "Meshes\\a.nif");
	state.Tick();
	assert(state.Current() == Status::Pending && engine.paths.size() == 1);
	for (unsigned i = 0; i < 100; ++i) state.Tick();
	assert(engine.paths.size() == 1 && engine.outstanding == 1);
	state.Select(2, "Meshes\\b.nif");
	state.Select(3, "Meshes\\c.nif");
	engine.Complete();
	state.Tick();
	assert(engine.paths.size() == 2 && engine.paths.back() == "Meshes\\c.nif");
	assert(engine.studio.refs == 1 && state.Current() == Status::Pending);
	state.Select(4, "Meshes\\d.nif");
	engine.Complete();
	state.Tick();
	assert(engine.car.refs == 0 && engine.paths.back() == "Meshes\\d.nif");
	engine.Complete();
	state.Tick();
	assert(state.Current() == Status::Ready && state.Selected() == 4);
	assert(state.Studio() == &engine.studio && state.Vehicle() == &engine.car);
	state.Select(4, "Meshes\\replacement.nif");
	assert(state.Current() == Status::Pending && engine.car.refs == 0);
	state.Tick();
	engine.Complete(false);
	state.Tick();
	assert(state.Current() == Status::Failed && engine.outstanding == 0);
	unsigned requests = engine.paths.size();
	for (unsigned i = 0; i < 10; ++i) state.Tick();
	assert(engine.paths.size() == requests);
	state.Select(5, "Meshes\\e.nif");
	state.Tick();
	state.Clear();
	assert(state.Current() == Status::Empty && engine.outstanding == 1 && engine.studio.refs == 0);
	state.Select(5, "Meshes\\e.nif");
	state.Tick();
	assert(engine.paths.size() == requests + 1);
	engine.Complete();
	state.Tick();
	assert(engine.car.refs == 0 && engine.paths.back().find("studio.nif") != std::string::npos);
	state.Clear();
	engine.Complete();
	state.Tick();
	assert(state.Current() == Status::Empty && engine.outstanding == 0 && engine.studio.refs == 0);
	state.Select(6, "Meshes\\f.nif");
	state.Tick();
	engine.Complete(false);
	state.Tick();
	assert(state.Current() == Status::Failed && engine.outstanding == 0);
	state.Clear();
	state.Select(7, "Meshes\\g.nif");
	state.Tick();
	engine.Complete();
	state.Tick();
	engine.Complete();
	state.Tick();
	assert(state.Current() == Status::Ready);
	state.Clear();
	assert(engine.studio.refs == 0 && engine.car.refs == 0 && engine.outstanding == 0 && engine.maximum == 1);
	std::puts("PASS showroom loading: completion, failure, coalescing, path changes, close/reopen, stale generations and ownership");
	Preview();
}
