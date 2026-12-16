#include <chrono>
// The game loop, in Unity's order: FixedUpdate and physics as many times as the fixed step fits, Update, the
// coroutines, animation, LateUpdate, rendering. Scene changes happen between frames, keeping the objects marked
// DontDestroyOnLoad.
#include <algorithm>
#include <cstring>

#include "anim.h"
#include "components.h"
#include "coroutine.h"
#include "game.h"
#include "input.h"
#include "physics.h"
#include "platform.h"
#include "render.h"

namespace mq::platform {
void configure_pc(int argc, char **argv);
}

namespace mq {

static double wall_now()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Time per phase over the whole run, printed at the end: physics, update, animate, draw, present.
static double phase_total[5];
static long phase_frames = 0;

// ProjectSettings/Physics2DSettings: m_LayerCollisionMatrix, 32 little-endian rows.
static const char LAYER_MATRIX[] =
	"c8000080c8000080c8000080ffffffffc8000080c8000080ffffffffffffffffc80ab5c2c81d4290c8eaa8aec8f79298c80a0080c80c0a80"
	"c80c0280c80c1280c8010080c8ea8080c8010480c8240098c8898082c8050090c8020080c80d9280c8000084c8051086c8040083c80c0880"
	"c80a2880c8040080c8010080ffffffff";

static void load_layer_matrix()
{
	std::vector<uint32_t> rows;
	auto hex = [](char c) { return (uint32_t)(c <= '9' ? c - '0' : c - 'a' + 10); };
	size_t n = std::strlen(LAYER_MATRIX) / 8;
	for (size_t i = 0; i < n; i++) {
		uint32_t v = 0;
		for (int b = 0; b < 4; b++) {
			const char *p = LAYER_MATRIX + i * 8 + b * 2;
			v |= (hex(p[0]) << 4 | hex(p[1])) << (b * 8);
		}
		rows.push_back(v);
	}
	physics::load_layer_matrix(rows);
}

static std::unique_ptr<Scene> scene;

static void collect_subtree(GameObject *g, std::vector<GameObject *> &out)
{
	out.push_back(g);
	for (auto *c : g->children)
		collect_subtree(c, out);
}

// Switches to another scene: the old one's objects are destroyed (OnDisable, OnDestroy), but those under a root
// marked DontDestroyOnLoad move over, keeping their references to each other.
static bool switch_scene(const std::string &name)
{
	using clk = std::chrono::steady_clock;
	auto t0 = clk::now();
	auto ms = [](clk::time_point a) { return (int)std::chrono::duration_cast<std::chrono::milliseconds>(clk::now() - a).count(); };
	auto next = load_scene(name);
	int t_parse = ms(t0);
	if (!next) {
		log("can't load scene %s", name.c_str());
		return false;
	}
	log("scene %s (frame %d)", name.c_str(), (int)g_time.frame);
	bump_scene_generation();
	if (scene) {
		std::vector<GameObject *> keep;
		for (auto &o : scene->objects)
			if (!o->destroyed && !o->parent && o->dont_destroy)
				collect_subtree(o.get(), keep);
		std::vector<GameObject *> roots = scene->roots();
		for (GameObject *r : roots)
			if (!r->dont_destroy)
				scene->destroy(r);
		for (auto &o : scene->objects)
			if (o->destroyed)
				for (auto &c : o->components)
					stop_all_coroutines(c.get());
		purge_finished_coroutines();
		// The kept objects get new ids, and remember their old ones for the references in their data.
		if (!keep.empty()) {
			for (GameObject *g : keep) {
				auto map = g->clone_map ? g->clone_map : std::make_shared<GameObject::CloneMap>();
				if (!g->clone_map) {
					// Built once for the whole kept tree it belongs to.
					GameObject *root = g;
					while (root->parent)
						root = root->parent;
					std::vector<GameObject *> tree;
					collect_subtree(root, tree);
					for (GameObject *t : tree) {
						map->objects[t->id] = t;
						for (auto &c : t->components)
							if (c->file_id)
								map->components[c->file_id] = c.get();
					}
					for (GameObject *t : tree)
						if (!t->clone_map)
							t->clone_map = map;
				}
			}
			std::vector<std::unique_ptr<GameObject>> moved;
			for (auto &o : scene->objects)
				if (o && !o->destroyed && std::find(keep.begin(), keep.end(), o.get()) != keep.end())
					moved.push_back(std::move(o));
			scene->objects.erase(std::remove(scene->objects.begin(), scene->objects.end(), nullptr),
				scene->objects.end());
			for (auto &o : moved) {
				o->scene = next.get();
				o->id = new_object_id();
				next->by_id[o->id] = o.get();
			}
			next->objects.insert(next->objects.begin(), std::make_move_iterator(moved.begin()),
				std::make_move_iterator(moved.end()));
			g_structure_epoch++;
		}
		scene->collect_destroyed();
		scene->unload_textures_except(next->used_textures());
	}
	scene = std::move(next);
	set_current_scene(scene.get());
	g_time.since_level_load = 0;
	int t_old = ms(t0);
	scene->load_all_textures();
	int t_tex = ms(t0);
	scene->run_awake_start();
	int t_awake = ms(t0);
	// The menus spawn nothing in play: only the levels get their prefabs ready.
	if (name != "LogoScene" && name != "XboxControllerScene" && name != "NewGame")
#ifdef __XSDK__
		preload_prefabs(*scene, 176u << 20);
#else
		preload_prefabs(*scene, 512u << 20);
#endif
	scene_loaded(*scene);
	log("switch %s: parse %d, old %d, textures %d, awake %d, prefabs %d, total %d ms", name.c_str(), t_parse,
		t_old - t_parse, t_tex - t_old, t_awake - t_tex, ms(t0) - t_awake, ms(t0));
	return true;
}

int run(int argc, char **argv)
{
	platform::configure_pc(argc, argv);
	if (!platform::init())
		return 1;
	load_layer_matrix();
	game_init();
	std::string first = argc > 0 ? start_scene(argc, argv) : "";
	if (first.empty() && !scene_list().empty())
		first = scene_list()[0];
	if (!switch_scene(first.empty() ? "LogoScene" : first))
		return 1;
	double last = platform::seconds();
	float fixed_acc = 0;
	for (;;) {
		Camera *cam = Camera::main();
		Color clear = cam ? cam->background : Color(0, 0, 0, 1);
		clear.a = 1;
		if (!platform::begin_frame(clear))
			break;
		double now = platform::seconds();
		float dt = (float)std::min(now - last, 0.1);
		last = now;
		g_time.unscaled_delta = dt;
		g_time.unscaled_time += dt;
		g_time.delta = dt * g_time.scale;
		g_time.fixed_delta = physics::FIXED_DT;

		// Fixed steps.
		double ph0 = wall_now();
		fixed_acc += g_time.delta;
		int steps = 0;
		while (fixed_acc >= physics::FIXED_DT && steps < 5) {
			fixed_acc -= physics::FIXED_DT;
			steps++;
			input::update(true);
			float saved = g_time.delta;
			g_time.delta = physics::FIXED_DT;
			scene->fixed_update(physics::FIXED_DT);
			run_coroutines(CoPhase::Fixed);
			g_time.delta = saved;
		}
		if (steps == 5)
			fixed_acc = 0;

		g_time.time += g_time.delta;
		g_time.since_level_load += g_time.delta;
		g_time.frame++;
		double ph1 = wall_now();
		input::update(false);
		scene->update(g_time.delta);
		run_coroutines(CoPhase::Update);
		double ph2 = wall_now();
		scene->animate(g_time.delta);
		scene->late_update(g_time.delta);
		game_frame(*scene);

		double ph3 = wall_now();
		if (!g_test.draw || g_test.draw()) {
			render_scene(*scene);
			render_overlay(*scene);
		}
		double ph4 = wall_now();
		platform::end_frame();
		run_coroutines(CoPhase::EndOfFrame);
		scene->collect_destroyed();
		// Frames past 22 ms (under 45 fps) are logged, at most one a second, with where the time went: what to
		// look at where the frame rate drops.
		{
			static double last_slow = 0;
			double ph5 = wall_now();
			double ph[6] = { ph0, ph1, ph2, ph3, ph4, ph5 };
			for (int i = 0; i < 5; i++)
				phase_total[i] += ph[i + 1] - ph[i];
			phase_frames++;
			if (ph5 - ph0 > 0.022 && ph5 - last_slow > 1) {
				last_slow = ph5;
				log("slow frame: %s %d ms: physics %d (%d steps), update %d, animate %d, draw %d, present %d, objects %d",
					scene->name.c_str(), (int)((ph5 - ph0) * 1000), (int)((ph1 - ph0) * 1000), steps,
					(int)((ph2 - ph1) * 1000), (int)((ph3 - ph2) * 1000), (int)((ph4 - ph3) * 1000),
					(int)((ph5 - ph4) * 1000), (int)scene->objects.size());
			}
		}

		std::string next;
		if (take_scene_request(next))
			switch_scene(next);
	}
	if (phase_frames)
		log("profile: %ld frames, ms per frame: physics %.2f, update %.2f, animate %.2f, draw %.2f, present %.2f",
			phase_frames, phase_total[0] * 1000 / phase_frames, phase_total[1] * 1000 / phase_frames,
			phase_total[2] * 1000 / phase_frames, phase_total[3] * 1000 / phase_frames,
			phase_total[4] * 1000 / phase_frames);
	physics::print_profile(phase_frames);
	scene.reset(); // before the physics statics go away
	platform::shutdown();
	return 0;
}

} // namespace mq

int main(int argc, char **argv) { return mq::run(argc, argv); }
