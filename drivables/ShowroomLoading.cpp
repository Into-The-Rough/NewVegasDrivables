#include "nvse/GameAPI.h"
#include "nvse/GameTasks.h"
#include "ShowroomLoading.h"
#include "Log.h"

namespace Drivables::ShowroomLoading {

	static LONGLONG Ticks()
	{
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		return now.QuadPart;
	}

	static double Since(LONGLONG start)
	{
		LARGE_INTEGER rate;
		QueryPerformanceFrequency(&rate);
		return (double)(Ticks() - start) * 1000.0 / (double)rate.QuadPart;
	}

	class NativeLoader {
	public:
		using Model = NiAVObject;

		struct Request {
			QueuedModel* task = nullptr;
			NiAVObject* node = nullptr;
			ULONGLONG started = 0;
			char path[MAX_PATH]{};
		};

		void Start(const char* path, Request& request)
		{
			LONGLONG start = Ticks();
			request.started = GetTickCount64();
			strcpy_s(request.path, path);
			ModelLoader* loader = ModelLoader::GetSingleton();
			if (!loader || !IOManager::GetSingleton()) return;
			ThisCall<void>(0x4440D0, loader, path, &request.task, 0, nullptr, 0, true, false, false);
			if (!request.task) {
				::Model* model = nullptr;
				//cached lookup and node retention stay on the main thread with no callbacks
				ThisCall<bool>(0x4472A0, loader, path, &model);
				if (model) {
					request.node = model->niNode;
					if (request.node) InterlockedIncrement(&request.node->m_uiRefCount);
					ThisCall<void>(0x40C130, model);
				}
			}
			Log("showroom: queued %s, main thread %.2f ms%s", path, Since(start), request.task ? "" : " from the cache");
		}

		Status Poll(Request& request)
		{
			if (!request.task) return request.node ? Status::Ready : Status::Failed;
			//finish publishes state 5 before the worker and texture children drop their task refs
			LONG references = InterlockedCompareExchange((volatile LONG*)&request.task->refCounter, 0, 0);
			LONG state = InterlockedCompareExchange((volatile LONG*)&request.task->unk0C, 0, 0);
			Status status = TaskStatus(state, references);
			if (status != Status::Ready) return status;
			::Model* model = request.task->model;
			request.node = model ? model->niNode : nullptr;
			if (request.node) InterlockedIncrement(&request.node->m_uiRefCount);
			return request.node ? Status::Ready : Status::Failed;
		}

		NiAVObject* Take(Request& request)
		{
			LONGLONG start = Ticks();
			NiAVObject* node = request.node;
			if (request.task) ThisCall<void>(0x44DD60, request.task);
			//zero count only collects an unowned template and does not consume another loader's reference
			if (ModelLoader* loader = ModelLoader::GetSingleton())
				ThisCall<void>(0x445300, loader, request.path, uint8_t(1), 0);
			Log("showroom: %s %s in %llu ms, take %.2f ms", node ? "ready" : "failed", request.path,
				GetTickCount64() - request.started, Since(start));
			request = {};
			return node;
		}

		void Release(NiAVObject*& node)
		{
			if (node) NiReleaseObject(node);
			node = nullptr;
		}
	};

	static NativeLoader s_loader;
	static LoadState<NativeLoader> s_state(s_loader);

	void Select(uint32_t formID, const char* path) { s_state.Select(formID, path); }

	void Update() { s_state.Tick(); }

	void Clear() { s_state.Clear(); }

	Status Current() { return s_state.Current(); }

	NiAVObject* Studio() { return s_state.Studio(); }

	NiAVObject* Vehicle() { return s_state.Vehicle(); }
}
