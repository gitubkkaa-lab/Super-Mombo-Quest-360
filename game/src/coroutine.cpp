#include "coroutine.h"

#include <algorithm>
#include <vector>

#include "scene.h"

namespace mq {

namespace {

struct Running {
	uint32_t id;
	Component *owner;
	Co::Handle h;
	float timer;
	bool finished = false;
	bool fresh = true; // started this frame: Unity's next frame begins after the current Update
};

std::vector<Running> running;
uint32_t next_id = 1;
Component *starting_owner = nullptr;

Running *find(uint32_t id)
{
	for (auto &r : running)
		if (r.id == id)
			return &r;
	return nullptr;
}

void setup_wait(Running &r)
{
	auto &w = r.h.promise().wait;
	if (w.kind == CoWait::Seconds || w.kind == CoWait::Realtime)
		r.timer = w.time;
}

// Resumes once; marks it finished at its end.
void resume(Running &r)
{
	uint32_t id = r.id;
	Component *prev = starting_owner;
	starting_owner = r.owner;
	Co::Handle h = r.h;
	h.resume();
	starting_owner = prev;
	// The vector may have grown: find it again.
	Running *again = find(id);
	if (!again)
		return;
	if (h.done())
		again->finished = true;
	else
		setup_wait(*again);
}

bool owner_alive(const Running &r)
{
	Component *c = r.owner;
	return c && c->go && !c->go->destroyed && c->go->active_in_hierarchy();
}

void reap()
{
	for (auto &r : running)
		if (r.finished && r.h) {
			r.h.destroy();
			r.h = {};
		}
	running.erase(std::remove_if(running.begin(), running.end(), [](const Running &r) { return !r.h; }),
		running.end());
}

} // namespace

uint32_t start_coroutine(Component *owner, Co co)
{
	Co::Handle h = co.release();
	if (!h)
		return 0;
	uint32_t id = next_id++;
	running.push_back({ id, owner, h, 0 });
	resume(*find(id));
	return id;
}

void Co::await_suspend(Handle parent)
{
	uint32_t child = start_coroutine(starting_owner, std::move(*this));
	auto &w = parent.promise().wait;
	w = CoWait {};
	w.kind = CoWait::Child;
	w.child = child;
}

void stop_coroutine(uint32_t id)
{
	if (Running *r = find(id))
		r->finished = true;
}

void stop_all_coroutines(Component *owner)
{
	for (auto &r : running)
		if (r.owner == owner)
			r.finished = true;
}

bool coroutine_running(uint32_t id)
{
	Running *r = find(id);
	return r && !r->finished;
}

void drop_coroutines_of_inactive()
{
	for (auto &r : running)
		if (!r.finished && !owner_alive(r))
			r.finished = true;
}

void purge_finished_coroutines() { reap(); }

void run_coroutines(CoPhase phase)
{
	drop_coroutines_of_inactive();
	// Only those running now: ones started while stepping wait for the next pass.
	std::vector<uint32_t> ids;
	ids.reserve(running.size());
	for (auto &r : running)
		if (!r.finished)
			ids.push_back(r.id);
	for (uint32_t id : ids) {
		Running *r = find(id);
		if (!r || r->finished)
			continue;
		if (!owner_alive(*r)) {
			r->finished = true;
			continue;
		}
		if (r->fresh && phase == CoPhase::Update) {
			// Started during this frame's Update: "yield return null" waits for the next frame.
			r->fresh = false;
			if (r->h.promise().wait.kind == CoWait::Frame)
				continue;
		}
		r->fresh = false;
		auto &w = r->h.promise().wait;
		bool go = false;
		switch (w.kind) {
		case CoWait::Frame: go = phase == CoPhase::Update; break;
		case CoWait::Seconds:
			if (phase == CoPhase::Update) {
				r->timer -= g_time.delta;
				go = r->timer <= 0;
			}
			break;
		case CoWait::Realtime:
			if (phase == CoPhase::Update) {
				r->timer -= g_time.unscaled_delta;
				go = r->timer <= 0;
			}
			break;
		case CoWait::Fixed: go = phase == CoPhase::Fixed; break;
		case CoWait::EndOfFrame: go = phase == CoPhase::EndOfFrame; break;
		case CoWait::Until: go = phase == CoPhase::Update && (!w.pred || w.pred()); break;
		case CoWait::While: go = phase == CoPhase::Update && (!w.pred || !w.pred()); break;
		case CoWait::Child: go = phase == CoPhase::Update && !coroutine_running(w.child); break;
		}
		if (go)
			resume(*find(id));
	}
	reap();
}

} // namespace mq
