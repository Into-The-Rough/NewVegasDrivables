#pragma once
#include <cstdint>

struct ModelLoader;

namespace HorseAnimationPreparation {
	class Work {
		bool acquired;

	public:
		Work();
		~Work();
		Work(const Work&) = delete;
		Work& operator=(const Work&) = delete;

		explicit operator bool() const { return acquired; }
	};

	enum class Stage : uint8_t {
		Load,
		Validate,
		Clone,
		Bind,
		Activate,
		Count
	};

	class Timer {
		Stage stage;
		int64_t start = 0;

	public:
		explicit Timer(Stage value);
		~Timer();
	};

	void BeginFrame();
	void FinishFrame();
	void CancelFrame();
	void ReleaseSource(ModelLoader* loader, const char* path);
	void Report();
}
