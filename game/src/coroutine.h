// Unity's coroutines on C++20 coroutines. A behaviour writes
//
//     Co ShowLogo() { co_await wait_seconds(time_to_wait); request_scene(scene_to_load); }
//     void start() override { start_coroutine(ShowLogo()); }
//
// and they run as Unity's do: up to the first wait at once, then after every Update until done. They stop with
// their component's object (destroyed or deactivated) or by stop_coroutine / stop_all_coroutines.
#pragma once

#include <coroutine>
#include <cstdint>
#include <functional>
#include <utility>

namespace mq {

class Component;

struct CoWait {
	enum Kind : uint8_t { Frame, Seconds, Realtime, Fixed, EndOfFrame, Until, While, Child } kind = Frame;
	float time = 0;
	std::function<bool()> pred;
	uint32_t child = 0;
};

class Co {
public:
	struct promise_type {
		CoWait wait;
		Co get_return_object() { return Co(std::coroutine_handle<promise_type>::from_promise(*this)); }
		std::suspend_always initial_suspend() noexcept { return {}; }
		std::suspend_always final_suspend() noexcept { return {}; }
		void return_void() {}
		void unhandled_exception() {}
	};
	using Handle = std::coroutine_handle<promise_type>;

	Co() = default;
	explicit Co(Handle h) : h_(h) {}
	Co(Co &&o) noexcept : h_(std::exchange(o.h_, {})) {}
	Co &operator=(Co &&o) noexcept
	{
		if (h_)
			h_.destroy();
		h_ = std::exchange(o.h_, {});
		return *this;
	}
	Co(const Co &) = delete;
	~Co()
	{
		if (h_)
			h_.destroy();
	}
	Handle release() { return std::exchange(h_, {}); }

	// co_await Co: runs it as a child and waits for it to end (yield return StartCoroutine(...)).
	bool await_ready() const noexcept { return false; }
	void await_suspend(Handle parent);
	void await_resume() const noexcept {}

private:
	Handle h_;
	Component *owner_for_child_ = nullptr;
};

struct CoAwait {
	CoWait w;
	bool await_ready() const noexcept { return false; }
	void await_suspend(Co::Handle h) { h.promise().wait = std::move(w); }
	void await_resume() const noexcept {}
};

inline CoAwait next_frame() { return { { CoWait::Frame } }; }                       // yield return null
inline CoAwait wait_seconds(float s) { return { { CoWait::Seconds, s } }; }          // WaitForSeconds
inline CoAwait wait_realtime(float s) { return { { CoWait::Realtime, s } }; }        // WaitForSecondsRealtime
inline CoAwait wait_fixed() { return { { CoWait::Fixed } }; }                        // WaitForFixedUpdate
inline CoAwait wait_end_of_frame() { return { { CoWait::EndOfFrame } }; }            // WaitForEndOfFrame
inline CoAwait wait_until(std::function<bool()> p) { return { { CoWait::Until, 0, std::move(p) } }; }
inline CoAwait wait_while(std::function<bool()> p) { return { { CoWait::While, 0, std::move(p) } }; }

uint32_t start_coroutine(Component *owner, Co co);
void stop_coroutine(uint32_t id);
void stop_all_coroutines(Component *owner);
bool coroutine_running(uint32_t id);

// The scene loop's phases.
enum class CoPhase { Update, Fixed, EndOfFrame };
void run_coroutines(CoPhase phase);
void drop_coroutines_of_inactive(); // objects deactivated or destroyed stop theirs, as Unity's do
void purge_finished_coroutines();   // frees the stopped ones now (before their owners are freed)

} // namespace mq
