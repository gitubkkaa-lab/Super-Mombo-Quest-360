#include "scene.h"

#include <algorithm>
#include <functional>

#include "anim.h"
#include "components.h"
#include "physics.h"
#include "platform.h"
#include <chrono>

#include "jobs.h"
#include "png.h"

namespace mq {

GameTime g_time;

Assets &assets()
{
	static Assets a;
	return a;
}

namespace {
Scene *g_scene = nullptr;
}

Scene *current_scene() { return g_scene; }
static int g_scene_generation = 0;
int scene_generation() { return g_scene_generation; }
void bump_scene_generation() { g_scene_generation++; }

uint32_t new_object_id()
{
	static uint32_t next = 0x40000000u;
	return next++;
}

void dont_destroy_on_load(GameObject *go)
{
	while (go && go->parent)
		go = go->parent;
	if (go)
		go->dont_destroy = true;
}
void set_current_scene(Scene *scene) { g_scene = scene; }

// ------------------------------------------------------------------------------------------------- Component

bool Component::active_and_enabled() const { return enabled && go && !go->destroyed && go->active_in_hierarchy(); }

const Json &Component::field(const char *name) const
{
	if (!data)
		return Json::null_value();
	return (*data)["f"][name];
}

Scene &Component::scene() const { return go && go->scene ? *go->scene : *current_scene(); }

GameObject *Component::ref_object(const Json &r) const
{
	if (!r.is_object())
		return nullptr;
	uint32_t fid = (uint32_t)(int64_t)r["ref"].num();
	if (fid == 0)
		return nullptr;
	if (go && go->clone_map) {
		auto it = go->clone_map->objects.find(fid);
		if (it != go->clone_map->objects.end())
			return it->second;
		auto ct = go->clone_map->components.find(fid);
		if (ct != go->clone_map->components.end())
			return ct->second->go;
	}
	// Ids are only unique within a file: an object from another file (a prefab's copy, one kept from an earlier
	// scene) reaches only what its map holds, and prefabs.
	if (go && go->source && go->source != scene().source) {
		if (r["prefab"].is_string()) {
			if (GameObject *g = prefab_object(r["prefab"].str(), fid))
				return g;
			if (Component *c = prefab_component(r["prefab"].str(), fid))
				return c->go;
		}
		return nullptr;
	}
	return scene().object_by_ref(r);
}

Component *Component::ref_component(const Json &r) const
{
	if (!r.is_object())
		return nullptr;
	uint32_t fid = (uint32_t)(int64_t)r["ref"].num();
	if (fid == 0)
		return nullptr;
	if (go && go->clone_map) {
		auto ct = go->clone_map->components.find(fid);
		if (ct != go->clone_map->components.end())
			return ct->second;
	}
	if (r["prefab"].is_string())
		return prefab_component(r["prefab"].str(), fid);
	if (go && go->source && go->source != scene().source)
		return nullptr;
	return scene().component_by_file_id(fid);
}

// ------------------------------------------------------------------------------------------------- GameObject

bool GameObject::active_in_hierarchy() const
{
	if (active_cache_valid_)
		return active_cache_;
	active_cache_ = active_self && !destroyed && !prefab_asset && (!parent || parent->active_in_hierarchy());
	active_cache_valid_ = true;
	return active_cache_;
}

uint64_t g_structure_epoch = 1;

void GameObject::invalidate_active() const
{
	g_structure_epoch++;
	active_cache_valid_ = false;
	for (auto *c : children)
		c->invalidate_active();
}

static void collect_components(GameObject *g, std::vector<Component *> &out)
{
	for (auto &c : g->components)
		out.push_back(c.get());
	for (auto *ch : g->children)
		if (ch->active_self)
			collect_components(ch, out);
}

static void activation_changed(GameObject *g, bool now)
{
	std::vector<Component *> comps;
	collect_components(g, comps);
	if (now) {
		for (Component *c : comps) {
			if (!c->awoken)
				g->scene->activate(c);
			else if (c->enabled)
				c->on_enable();
		}
	} else {
		for (Component *c : comps)
			if (c->awoken && c->enabled)
				c->on_disable();
	}
}

void GameObject::set_active(bool active)
{
	if (active_self == active || destroyed)
		return;
	bool was = active_in_hierarchy();
	active_self = active;
	invalidate_active();
	if (was != active_in_hierarchy())
		activation_changed(this, !was);
}

void GameObject::invalidate() const
{
	if (world_dirty_)
		return;
	world_dirty_ = true;
	for (auto *c : children)
		c->invalidate();
}

const Affine &GameObject::world() const
{
	if (!world_dirty_)
		return world_;
	float cs = std::cos(local_rot * DEG2RAD), sn = std::sin(local_rot * DEG2RAD);
	float mx = mirror_y ? -1.0f : 1.0f, my = mirror_x ? -1.0f : 1.0f;
	// T * M * R * S, M the mirror from a half turn about y or x.
	Affine local { mx * cs * local_scale.x, my * sn * local_scale.x, mx * -sn * local_scale.y, my * cs * local_scale.y,
		local_pos.x, local_pos.y };
	world_ = parent ? parent->world() * local : local;
	world_dirty_ = false;
	return world_;
}

float GameObject::world_z() const { return local_pos.z + (parent ? parent->world_z() : 0); }

Vec2 GameObject::position() const
{
	if (placed_by_rect())
		return ui_transform(this).apply({ 0, 0 });
	const Affine &w = world();
	return { w.tx, w.ty };
}

void GameObject::set_position(Vec2 p)
{
	if (placed_by_rect()) {
		Vec2 d = p - position();
		rect.anchored += ui_transform(parent).inverse().apply_dir(d);
		invalidate();
		return;
	}
	if (parent) {
		Vec2 l = parent->world().inverse().apply(p);
		local_pos.x = l.x;
		local_pos.y = l.y;
	} else {
		local_pos.x = p.x;
		local_pos.y = p.y;
	}
	invalidate();
}

void GameObject::set_position(Vec3 p)
{
	set_position(Vec2(p.x, p.y));
	local_pos.z = p.z - (parent ? parent->world_z() : 0);
}

float GameObject::rotation() const
{
	const Affine &w = world();
	float r = std::atan2(w.b, w.a) * RAD2DEG;
	if (w.a * w.d - w.b * w.c < 0)
		r = std::atan2(-w.b, -w.a) * RAD2DEG; // mirrored: report the rotation without the mirror's half turn
	return r;
}

Vec2 GameObject::lossy_scale() const
{
	const Affine &w = world();
	Vec2 s = w.scale();
	if (w.a * w.d - w.b * w.c < 0)
		s.x = -s.x;
	return s;
}

void GameObject::set_parent(GameObject *p, bool keep_world)
{
	if (p == parent)
		return;
	Affine w = world();
	float wz = world_z();
	if (parent) {
		auto &v = parent->children;
		v.erase(std::remove(v.begin(), v.end(), this), v.end());
	}
	bool was = active_in_hierarchy();
	parent = p;
	if (p)
		p->children.push_back(this);
	if (keep_world) {
		Affine l = p ? p->world().inverse() * w : w;
		local_pos = { l.tx, l.ty, wz - (p ? p->world_z() : 0) };
		float det = l.a * l.d - l.b * l.c;
		Vec2 sc = l.scale();
		mirror_y = det < 0;
		mirror_x = false;
		float a = l.a * (mirror_y ? -1.0f : 1.0f), b = l.b;
		local_rot = std::atan2(b, a) * RAD2DEG;
		local_scale.x = sc.x;
		local_scale.y = sc.y;
	}
	invalidate_active();
	world_dirty_ = false;
	invalidate();
	if (was != active_in_hierarchy())
		activation_changed(this, !was);
}

Component *GameObject::get(const std::string &type) const
{
	for (auto &c : components)
		if (c->type == type)
			return c.get();
	return nullptr;
}

GameObject *GameObject::find_child(const std::string &path) const
{
	const GameObject *g = this;
	size_t start = 0;
	while (start <= path.size()) {
		size_t slash = path.find('/', start);
		std::string part = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
		const GameObject *next = nullptr;
		for (auto *c : g->children)
			if (!c->destroyed && c->name == part) {
				next = c;
				break;
			}
		if (!next)
			return nullptr;
		g = next;
		if (slash == std::string::npos)
			break;
		start = slash + 1;
	}
	return const_cast<GameObject *>(g);
}

GameObject *GameObject::find_descendant(const std::string &n) const
{
	for (auto *c : children) {
		if (c->destroyed)
			continue;
		if (c->name == n)
			return c;
		if (auto *d = c->find_descendant(n))
			return d;
	}
	return nullptr;
}

std::string GameObject::path() const { return parent ? parent->path() + "/" + name : name; }

bool GameObject::send(const std::string &message, const Json *arg)
{
	bool handled = false;
	for (size_t i = 0; i < components.size(); i++) {
		Component *c = components[i].get();
		if (c->message(message, arg))
			handled = true;
		if (destroyed)
			break;
	}
	return handled;
}

void GameObject::broadcast(const std::string &message, const Json *arg)
{
	send(message, arg);
	for (size_t i = 0; i < children.size(); i++)
		children[i]->broadcast(message, arg);
}

// ------------------------------------------------------------------------------------------------- Scene

Scene::~Scene()
{
	for (auto &o : objects)
		for (auto &c : o->components)
			if (auto *col = dynamic_cast<Collider *>(c.get()))
				physics::unregister_collider(col);
}

GameObject *Scene::find(const std::string &n) const
{
	for (auto &o : objects)
		if (!o->destroyed && o->name == n && o->active_in_hierarchy())
			return o.get();
	return nullptr;
}

GameObject *Scene::find_any(const std::string &n) const
{
	for (auto &o : objects)
		if (!o->destroyed && o->name == n)
			return o.get();
	return nullptr;
}

GameObject *Scene::find_with_tag(const std::string &tag) const
{
	for (auto &o : objects)
		if (!o->destroyed && o->tag == tag && o->active_in_hierarchy())
			return o.get();
	return nullptr;
}

std::vector<GameObject *> Scene::roots() const
{
	std::vector<GameObject *> r;
	for (auto &o : objects)
		if (!o->parent && !o->destroyed)
			r.push_back(o.get());
	return r;
}

Component *Scene::component_by_file_id(uint32_t fid) const
{
	auto it = comp_by_id.find(fid);
	return it == comp_by_id.end() ? nullptr : it->second;
}

GameObject *Scene::object_by_ref(const Json &ref) const
{
	if (!ref.is_object())
		return nullptr;
	uint32_t fid = (uint32_t)(int64_t)ref["ref"].num();
	if (fid == 0)
		return nullptr;
	auto it = by_id.find(fid);
	if (it != by_id.end())
		return it->second->destroyed ? nullptr : it->second;
	if (Component *c = component_by_file_id(fid))
		return c->go && !c->go->destroyed ? c->go : nullptr;
	if (ref["prefab"].is_string()) {
		if (GameObject *g = prefab_object(ref["prefab"].str(), fid))
			return g;
		if (Component *c = prefab_component(ref["prefab"].str(), fid))
			return c->go;
	}
	return nullptr;
}

GameObject *Scene::create(const std::string &n, GameObject *parent)
{
	auto g = std::make_unique<GameObject>();
	g->name = n;
	g->scene = this;
	g->id = new_object_id();
	g->source = source;
	GameObject *raw = g.get();
	objects.push_back(std::move(g));
	g_structure_epoch++;
	by_id[raw->id] = raw;
	if (parent) {
		raw->parent = parent;
		parent->children.push_back(raw);
	}
	return raw;
}

void Scene::activate(Component *c)
{
	if (c->awoken || !c->go || c->go->destroyed || !c->go->active_in_hierarchy())
		return;
	c->awoken = true;
	pending_starts = true;
	c->awake();
	if (c->enabled && c->go && !c->go->destroyed && c->go->active_in_hierarchy())
		c->on_enable();
}

Component *Scene::add_component(GameObject *g, std::unique_ptr<Component> c)
{
	c->go = g;
	Component *raw = c.get();
	g->components.push_back(std::move(c));
	g_structure_epoch++;
	if (!loading)
		activate(raw);
	return raw;
}

GameObject *Scene::clone_tree(const GameObject *src, GameObject *parent, GameObject::CloneMap &map)
{
	GameObject *g = create(src->name, nullptr);
	g->tag = src->tag;
	g->layer = src->layer;
	g->active_self = src->active_self;
	g->local_pos = src->local_pos;
	g->local_rot = src->local_rot;
	g->local_scale = src->local_scale;
	g->mirror_x = src->mirror_x;
	g->mirror_y = src->mirror_y;
	g->is_rect = src->is_rect;
	g->rect = src->rect;
	g->source = src->source;
	if (parent) {
		g->parent = parent;
		parent->children.push_back(g);
	}
	map.objects[src->id] = g;
	for (auto &c : src->components) {
		std::unique_ptr<Component> copy = c->clone();
		if (!copy)
			continue;
		copy->go = g;
		copy->awoken = copy->started = false;
		if (auto *col = dynamic_cast<Collider *>(copy.get())) {
			col->registered = 0;
			col->shape_stamp = ~0ull;
		}
		map.components[c->file_id] = copy.get();
		g->components.push_back(std::move(copy));
	}
	for (auto *ch : src->children)
		if (!ch->destroyed)
			clone_tree(ch, g, map);
	return g;
}

GameObject *Scene::instantiate(const GameObject *original, GameObject *parent, const Vec3 *at, float rot)
{
	auto map = std::make_shared<GameObject::CloneMap>();
	// A clone of a clone resolves its references through the original's map first.
	if (original->clone_map) {
		for (auto &kv : original->clone_map->objects)
			map->objects[kv.first] = kv.second;
		for (auto &kv : original->clone_map->components)
			map->components[kv.first] = kv.second;
	}
	bool was_loading = loading;
	loading = true;
	GameObject *root = clone_tree(original, parent, *map);
	loading = was_loading;
	std::vector<GameObject *> all;
	std::function<void(GameObject *)> walk = [&](GameObject *g) {
		g->clone_map = map;
		all.push_back(g);
		for (auto *c : g->children)
			walk(c);
	};
	walk(root);
	if (!parent) {
		Affine w = original->world();
		root->local_pos = { w.tx, w.ty, original->world_z() };
	}
	root->invalidate();
	if (at) {
		root->set_position(*at);
		if (rot != 0)
			root->set_local_rotation(rot);
	}
	if (!loading)
		for (GameObject *g : all)
			if (g->active_in_hierarchy())
				for (size_t i = 0; i < g->components.size(); i++)
					activate(g->components[i].get());
	return root;
}

static void destroy_now(GameObject *g)
{
	if (g->destroyed)
		return;
	bool active = g->active_in_hierarchy();
	for (size_t i = 0; i < g->children.size(); i++)
		destroy_now(g->children[i]);
	for (auto &c : g->components) {
		if (active && c->awoken && c->enabled)
			c->on_disable();
		if (c->awoken)
			c->on_destroy();
		if (auto *col = dynamic_cast<Collider *>(c.get()))
			physics::unregister_collider(col);
	}
	g->destroyed = true;
	g->invalidate_active();
}

void Scene::destroy(GameObject *g, float delay)
{
	if (!g || g->destroyed)
		return;
	if (delay > 0) {
		pending_destroy.push_back({ g, delay });
		return;
	}
	destroy_now(g);
	if (g->parent) {
		auto &v = g->parent->children;
		v.erase(std::remove(v.begin(), v.end(), g), v.end());
		g->parent = nullptr;
	}
}

void Scene::collect_destroyed()
{
	for (size_t i = 0; i < pending_destroy.size();) {
		Pending &p = pending_destroy[i];
		p.time -= g_time.delta;
		if (p.go->destroyed) {
			pending_destroy.erase(pending_destroy.begin() + i);
			continue;
		}
		if (p.time <= 0) {
			GameObject *g = p.go;
			pending_destroy.erase(pending_destroy.begin() + i);
			destroy(g);
			continue;
		}
		i++;
	}
	bool any = false;
	for (auto &o : objects)
		if (o->destroyed) {
			any = true;
			break;
		}
	if (!any)
		return;
	for (auto it = by_id.begin(); it != by_id.end();)
		it = it->second->destroyed ? by_id.erase(it) : std::next(it);
	for (auto it = comp_by_id.begin(); it != comp_by_id.end();)
		it = !it->second->go || it->second->go->destroyed ? comp_by_id.erase(it) : std::next(it);
	// Live objects may still point at destroyed ones through their child lists if they were destroyed with a
	// delay through a parent; drop those links before freeing.
	for (auto &o : objects) {
		if (o->destroyed)
			continue;
		auto &ch = o->children;
		ch.erase(std::remove_if(ch.begin(), ch.end(), [](GameObject *c) { return c->destroyed; }), ch.end());
	}
	objects.erase(std::remove_if(objects.begin(), objects.end(), [](const std::unique_ptr<GameObject> &o) {
		return o->destroyed;
	}), objects.end());
	g_structure_epoch++;
}

int Scene::texture_handle(int index)
{
	if (index < 0 || index >= (int)textures.size())
		return 0;
	TextureInfo &t = textures[index];
	t.last_used = g_time.frame;
	if (t.handle)
		return t.handle;
	std::vector<uint8_t> bytes;
	if (!platform::read_file(t.file, bytes)) {
		log("missing texture %s", t.file.c_str());
		t.handle = -1;
		return 0;
	}
	std::vector<uint32_t> pixels;
	int w = 0, h = 0;
	if (!png_decode(bytes.data(), bytes.size(), pixels, w, h)) {
		log("bad texture %s", t.file.c_str());
		t.handle = -1;
		return 0;
	}
	t.w = w;
	t.h = h;
	t.handle = platform::create_texture(pixels.data(), w, h, t.linear, t.wrap);
	return t.handle > 0 ? t.handle : 0;
}

// Real time, for the load logs (the PC build's game clock is fixed at 60 fps).
static double wall_seconds()
{
	return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void Scene::load_textures(const std::vector<int> &indices)
{
	struct Job {
		int index;
		std::vector<uint8_t> bytes;
		std::vector<uint32_t> pixels;
		int w = 0, h = 0;
		bool ok = false;
	};
	// In batches of about 24 MB of pixels, so the decoded copies waiting for the GPU stay small.
	const size_t batch_bytes = 24u << 20;
	double t_read = 0, t_decode = 0, t_upload = 0;
	size_t k = 0;
	while (k < indices.size()) {
		std::vector<Job> jobs;
		size_t bytes = 0;
		double t0 = wall_seconds();
		for (; k < indices.size() && (jobs.empty() || bytes < batch_bytes); k++) {
			int i = indices[k];
			if (i < 0 || i >= (int)textures.size() || textures[i].handle)
				continue;
			Job j;
			j.index = i;
			if (!platform::read_file(textures[i].file, j.bytes)) {
				log("missing texture %s", textures[i].file.c_str());
				textures[i].handle = -1;
				continue;
			}
			bytes += (size_t)textures[i].w * textures[i].h * 4;
			jobs.push_back(std::move(j));
		}
		double t1 = wall_seconds();
		parallel_for((int)jobs.size(), [&](int n) {
			Job &j = jobs[(size_t)n];
			j.ok = png_decode(j.bytes.data(), j.bytes.size(), j.pixels, j.w, j.h);
			std::vector<uint8_t>().swap(j.bytes);
		});
		double t2 = wall_seconds();
		for (Job &j : jobs) {
			TextureInfo &t = textures[j.index];
			t.last_used = g_time.frame;
			if (!j.ok) {
				log("bad texture %s", t.file.c_str());
				t.handle = -1;
				continue;
			}
			t.w = j.w;
			t.h = j.h;
			t.handle = platform::create_texture(j.pixels.data(), j.w, j.h, t.linear, t.wrap);
		}
		t_read += t1 - t0;
		t_decode += t2 - t1;
		t_upload += wall_seconds() - t2;
	}
	if (t_read + t_decode + t_upload > 0.2)
		log("textures: %d read %d ms, decoded %d ms, made %d ms", (int)indices.size(), (int)(t_read * 1000),
			(int)(t_decode * 1000), (int)(t_upload * 1000));
}

std::vector<int> Scene::used_textures(bool active_only) const
{
	std::vector<char> mark(textures.size(), 0);
	auto tex = [&](int t) {
		if (t >= 0 && t < (int)mark.size())
			mark[t] = 1;
	};
	auto spr = [&](int s) {
		if (s >= 0 && s < (int)sprites.size())
			tex(sprites[s].texture);
	};
	std::vector<char> clip_seen(clips.size(), 0);
	auto clip = [&](int c) {
		if (c < 0 || c >= (int)clips.size() || clip_seen[c] || !clips[c])
			return;
		clip_seen[c] = 1;
		for (const auto &b : clips[c]->bindings)
			for (const auto &k : b.sprite_keys)
				spr(k.second);
	};
	std::vector<char> ctrl_seen(controllers.size(), 0);
	std::function<void(int)> ctrl = [&](int ci) {
		if (ci < 0 || ci >= (int)controllers.size() || ctrl_seen[ci] || !controllers[ci])
			return;
		ctrl_seen[ci] = 1;
		const AnimController &c = *controllers[ci];
		ctrl(c.base);
		for (const auto &kv : c.overrides)
			clip(kv.second);
		for (const auto &L : c.layers)
			for (const auto &s : L.states) {
				clip(s.clip);
				for (const auto &b : s.blend)
					clip(b.second);
			}
	};
	for (const auto &o : objects) {
		if (!o || o->destroyed || (active_only && !o->active_in_hierarchy()))
			continue;
		for (const auto &cp : o->components) {
			Component *c = cp.get();
			if (auto *sr = dynamic_cast<SpriteRenderer *>(c))
				spr(sr->sprite);
			else if (auto *img = dynamic_cast<Image *>(c)) {
				spr(img->sprite);
				tex(img->raw_texture);
			} else if (auto *tx = dynamic_cast<Text *>(c)) {
				if (tx->font >= 0 && tx->font < (int)fonts.size() && fonts[tx->font])
					tex(fonts[tx->font]->texture);
			} else if (auto *tm = dynamic_cast<Tilemap *>(c))
				tex(tm->texture);
			else if (auto *ps = dynamic_cast<ParticleSystem *>(c)) {
				spr(ps->default_sprite);
				for (int s : ps->settings.sprites)
					spr(s);
			} else if (auto *sm = dynamic_cast<SpriteMask *>(c))
				spr(sm->sprite);
			else if (auto *an = dynamic_cast<Animator *>(c))
				ctrl(an->controller);
		}
	}
	std::vector<int> out;
	for (int i = 0; i < (int)mark.size(); i++)
		if (mark[i])
			out.push_back(i);
	return out;
}

// Loading behind the scene change, so nothing stops a frame to decode a PNG while playing. Only what the scene's
// objects can draw: a scene's file also lists textures nothing draws (the menu's 106 come to 300 MB on the
// console), which load when first drawn, if ever.
void Scene::load_all_textures()
{
	auto loaded_bytes = [&] {
		size_t b = 0;
		for (const TextureInfo &t : textures)
			if (t.handle > 0)
				b += (size_t)t.w * t.h * 4;
		return b;
	};
	// What shows now first; then what hidden objects (pooled effects, closed panels) can show, while it fits.
#ifdef __XSDK__
	const size_t budget = 160u << 20;
#else
	const size_t budget = ~(size_t)0;
#endif
	std::vector<int> want;
	std::vector<char> listed(textures.size(), 0);
	size_t bytes = loaded_bytes();
	for (int i : used_textures(true))
		if (!textures[i].handle) {
			want.push_back(i);
			listed[i] = 1;
			bytes += (size_t)textures[i].w * textures[i].h * 4;
		}
	for (int i : used_textures(false)) {
		TextureInfo &t = textures[i];
		if (t.handle || listed[i])
			continue;
		size_t sz = (size_t)t.w * t.h * 4;
		if (bytes + sz > budget)
			continue;
		want.push_back(i);
		bytes += sz;
	}
	load_textures(want);
	int n = 0;
	for (const TextureInfo &t : textures)
		n += t.handle > 0;
	log("textures: %s, %d loaded, %u KB", name.c_str(), n, (unsigned)(loaded_bytes() / 1024));
}

// A scene change frees what the next scene can't draw, the least recently drawn first, only while the textures
// left loaded pass a budget: rooms walked back and forth through (and the arenas' common enemies) stay loaded, and
// coming back doesn't decode them again.
void Scene::unload_textures_except(const std::vector<int> &keep)
{
#ifdef __XSDK__
	const size_t budget = 112u << 20;
#else
	const size_t budget = 256u << 20;
#endif
	std::vector<char> k(textures.size(), 0);
	for (int i : keep)
		if (i >= 0 && i < (int)k.size())
			k[i] = 1;
	size_t bytes = 0;
	std::vector<int> spare;
	for (int i = 0; i < (int)textures.size(); i++) {
		TextureInfo &t = textures[i];
		if (t.handle <= 0)
			continue;
		bytes += (size_t)t.w * t.h * 4;
		if (!k[i])
			spare.push_back(i);
	}
	std::sort(spare.begin(), spare.end(), [&](int a, int b) { return textures[a].last_used < textures[b].last_used; });
	for (int i : spare) {
		if (bytes <= budget)
			break;
		TextureInfo &t = textures[i];
		bytes -= (size_t)t.w * t.h * 4;
		platform::destroy_texture(t.handle);
		t.handle = 0;
	}
}

void Scene::unload_textures()
{
	for (auto &t : textures)
		if (t.handle > 0) {
			platform::destroy_texture(t.handle);
			t.handle = 0;
		}
}

// ------------------------------------------------------------------------------------------------- loops

// A scene's first Awakes, as Unity runs them: by the scripts' execution order, then by the file's order.
void Scene::run_awake_start()
{
	std::vector<Component *> all;
	for (size_t i = 0; i < objects.size(); i++) {
		GameObject *g = objects[i].get();
		if (g->destroyed || !g->active_in_hierarchy())
			continue;
		for (size_t k = 0; k < g->components.size(); k++)
			all.push_back(g->components[k].get());
	}
	std::stable_sort(all.begin(), all.end(), [](const Component *a, const Component *b) { return a->exec_order < b->exec_order; });
	// Awake can destroy objects (a duplicate manager): those are only marked, so the pointers stay valid here.
	// The slow ones are logged, to find what holds a scene change.
	for (Component *c : all) {
		double t = wall_seconds();
		activate(c);
		int ms = (int)((wall_seconds() - t) * 1000);
		if (ms >= 40)
			log("awake: %s on %s, %d ms", c->type.c_str(), c->go ? c->go->name.c_str() : "?", ms);
	}
}

void Scene::run_pending_starts()
{
	if (!pending_starts)
		return;
	pending_starts = false;
	std::vector<Component *> due;
	for (size_t i = 0; i < objects.size(); i++) {
		GameObject *g = objects[i].get();
		if (g->destroyed || !g->active_in_hierarchy())
			continue;
		for (size_t k = 0; k < g->components.size(); k++) {
			Component *c = g->components[k].get();
			if (c->awoken && c->enabled && !c->started)
				due.push_back(c);
		}
	}
	std::stable_sort(due.begin(), due.end(), [](const Component *a, const Component *b) { return a->exec_order < b->exec_order; });
	for (Component *c : due) {
		if (c->started || !c->enabled || !c->go || c->go->destroyed || !c->go->active_in_hierarchy())
			continue;
		c->started = true;
		c->start();
	}
}

template <class F> static void for_each_live(Scene &s, F &&f)
{
	size_t n = s.objects.size();
	for (size_t i = 0; i < n && i < s.objects.size(); i++) {
		GameObject *g = s.objects[i].get();
		if (g->destroyed || !g->active_in_hierarchy())
			continue;
		for (size_t k = 0; k < g->components.size(); k++) {
			Component *c = g->components[k].get();
			if (!c->enabled || !c->awoken)
				continue;
			if (!c->started) {
				c->started = true;
				c->start();
				if (g->destroyed || !g->active_in_hierarchy())
					break;
				if (!c->enabled)
					continue;
			}
			f(c);
			if (g->destroyed || !g->active_in_hierarchy())
				break;
		}
	}
}

void Scene::fixed_update(float dt)
{
	run_pending_starts();
	g_time.in_fixed = true;
	for_each_live(*this, [dt](Component *c) { c->fixed_update(dt); });
	physics::step(*this, dt);
	g_time.in_fixed = false;
}

void Scene::update(float dt)
{
	run_pending_starts();
	for_each_live(*this, [dt](Component *c) { c->update(dt); });
}

void Scene::animate(float dt)
{
	// The list is rebuilt only when the scene's objects change: going through every component with a dynamic_cast
	// each frame cost more than the animating on the console.
	static std::vector<Animator *> found, anims;
	static uint64_t found_epoch = 0;
	static const Scene *found_scene = nullptr;
	if (found_epoch != g_structure_epoch || found_scene != this) {
		found.clear();
		find_objects(found);
		found_epoch = g_structure_epoch;
		found_scene = this;
	}
	anims = found; // an animation event may change the scene
	for (Animator *a : anims)
		if (a->enabled && a->awoken && !a->go->destroyed)
			a->evaluate(a->update_mode == 2 ? g_time.unscaled_delta : dt);
}

void Scene::late_update(float dt)
{
	for_each_live(*this, [dt](Component *c) { c->late_update(dt); });
}

} // namespace mq
