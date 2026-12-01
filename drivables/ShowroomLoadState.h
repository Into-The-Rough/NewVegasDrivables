#pragma once

#include <cstdint>
#include <cstring>

namespace Drivables::ShowroomLoading {

	enum class Status {
		Empty,
		Pending,
		Ready,
		Failed
	};

	inline Status TaskStatus(uint32_t state, uint32_t references)
	{
		constexpr uint32_t kQueued = 1, kFinished = 5, kCancelled = 6;
		if (state == kCancelled || (state <= kQueued && references == 1)) return Status::Failed;
		return state == kFinished && references == 1 ? Status::Ready : Status::Pending;
	}

	template<class Backend>
	class LoadState {
		using Model = typename Backend::Model;
		Backend& backend;
		typename Backend::Request request{};
		Model* studio = nullptr;
		Model* vehicle = nullptr;
		uint32_t selected = 0;
		uint64_t generation = 0, epoch = 0, requestGeneration = 0, requestEpoch = 0;
		char path[260]{};
		bool active = false, loadingStudio = false, failed = false;

	public:
		explicit LoadState(Backend& owner) : backend(owner) {}

		LoadState(const LoadState&) = delete;
		LoadState& operator=(const LoadState&) = delete;

		void Select(uint32_t formID, const char* modelPath)
		{
			if (selected == formID && modelPath && !std::strcmp(path, modelPath)) return;
			++generation;
			selected = formID;
			backend.Release(vehicle);
			failed = !formID || !modelPath || !*modelPath || std::strlen(modelPath) >= sizeof(path);
			path[0] = 0;
			if (!failed) std::strcpy(path, modelPath);
		}

		void Clear()
		{
			++generation;
			++epoch;
			selected = 0;
			path[0] = 0;
			failed = false;
			backend.Release(vehicle);
			backend.Release(studio);
		}

		void Tick()
		{
			if (active) {
				Status status = backend.Poll(request);
				if (status == Status::Pending) return;
				bool current = selected && requestEpoch == epoch && (loadingStudio || requestGeneration == generation);
				Model* result = backend.Take(request);
				active = false;
				if (current && status == Status::Ready && result) {
					if (loadingStudio) studio = result;
					else vehicle = result;
				} else {
					backend.Release(result);
					if (current) failed = true;
				}
			}
			if (!selected || failed || (studio && vehicle)) return;
			loadingStudio = !studio;
			requestGeneration = generation;
			requestEpoch = epoch;
			active = true;
			backend.Start(loadingStudio ? "Meshes\\Drivables\\Showroom\\studio.nif" : path, request);
		}

		Status Current() const
		{
			if (!selected) return Status::Empty;
			if (failed) return Status::Failed;
			return studio && vehicle ? Status::Ready : Status::Pending;
		}

		uint32_t Selected() const { return selected; }

		const char* Path() const { return path; }

		Model* Studio() const { return studio; }

		Model* Vehicle() const { return vehicle; }
	};

	//a held key repeats every 55 ms and quick taps fall well inside this, so only a row the user stops on loads
	constexpr double kSelectionRest = 0.25;
	//undrawn frames before the request is dropped, the next draw then asks again without the rest
	constexpr uint32_t kFrameLimit = 2;

	enum class View {
		None,
		Loading,
		Render
	};

	//the scene is in the menu scene graph only on frames it is rendered, the built scene and loaded models outlive a hide
	template<class Host>
	class PreviewState {
		Host& host;
		uint32_t requested = 0, built = 0, failed = 0, shown = 0, candidate = 0;
		uint32_t frame = 0, drawnFrame = 0;
		double since = 0;
		char path[260]{};
		bool attached = false, rendered = false;

		void Detach()
		{
			host.Detach();
			attached = false;
		}

	public:
		explicit PreviewState(Host& owner) : host(owner) {}

		PreviewState(const PreviewState&) = delete;
		PreviewState& operator=(const PreviewState&) = delete;

		View Draw(uint32_t formID, double now)
		{
			drawnFrame = frame;
			shown = formID;
			if (formID == requested) candidate = 0;
			else {
				if (formID != candidate) {
					candidate = formID;
					since = now;
				}
				if (requested && now - since < kSelectionRest) {
					char scratch[sizeof(path)];
					return host.Resolve(formID, scratch) ? View::Loading : View::None;
				}
				candidate = 0;
				requested = formID;
				failed = host.Resolve(formID, path) ? 0 : formID;
				if (failed) path[0] = 0;
				else if (built != formID) host.Select(formID, path);
				host.Reset();
			}
			if (formID == failed) return View::None;
			if (built != formID) return View::Loading;
			if (!attached && !(attached = host.Attach())) {
				failed = formID;
				return View::None;
			}
			rendered = true;
			return View::Render;
		}

		void Update()
		{
			host.Tick();
			if (attached && built != requested) Detach();
			if (!requested || shown != requested || requested == failed || built == requested) return;
			Status status = host.Current();
			if (status == Status::Failed) failed = requested;
			if (status != Status::Ready) return;
			built = host.Build(requested, path) ? requested : 0;
			if (!built) failed = requested;
		}

		void EndFrame()
		{
			if (requested && frame - drawnFrame >= kFrameLimit) Hide();
			else if (attached && !rendered) Detach();
			rendered = false;
			frame++;
		}

		void Hide()
		{
			if (attached) Detach();
			if (failed && failed == requested && path[0]) host.Clear();
			requested = shown = candidate = failed = 0;
			path[0] = 0;
		}

		void Release()
		{
			Hide();
			host.Free();
			host.Clear();
			built = 0;
		}

		bool Attached() const { return attached; }

		uint32_t Requested() const { return requested; }

		uint32_t Built() const { return built; }
	};
}
