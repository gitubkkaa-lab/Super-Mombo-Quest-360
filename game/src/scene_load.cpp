// Reads the converter's scene files (tools/convert_scene.py) into Scenes.
#include <algorithm>

#include "anim.h"
#include "components.h"
#include "physics.h"
#include "platform.h"

namespace mq {

static std::string requested;
static bool has_request = false;

void request_scene(const std::string &name)
{
	requested = name;
	has_request = true;
}

bool take_scene_request(std::string &name)
{
	if (!has_request)
		return false;
	has_request = false;
	name = requested;
	return true;
}

const std::vector<std::string> &scene_list()
{
	static std::vector<std::string> list;
	static bool loaded = false;
	if (!loaded) {
		loaded = true;
		std::vector<uint8_t> bytes;
		if (platform::read_file("scenes/index.json", bytes)) {
			Json j = Json::parse((const char *)bytes.data(), bytes.size());
			for (const Json &s : j.elements())
				list.push_back(s.str());
		}
	}
	return list;
}

static void load_assets(const Json &root, LoadMap &map)
{
	Assets &a = assets();
	for (const Json &t : root["textures"].elements()) {
		const std::string &file = t["file"].str();
		auto it = a.texture_by_file.find(file);
		if (it != a.texture_by_file.end()) {
			map.textures.push_back(it->second);
			continue;
		}
		TextureInfo info;
		info.file = file;
		info.w = t["w"].i();
		info.h = t["h"].i();
		info.linear = t["filter"].i() != 0;
		info.wrap = t["wrap"].i() == 0;
		int idx = (int)a.textures.size();
		a.textures.push_back(info);
		a.texture_by_file[file] = idx;
		map.textures.push_back(idx);
	}
	map.sprites = (int)a.sprites.size();
	for (const Json &s : root["sprites"].elements()) {
		Sprite sp;
		if (s["name"].is_string())
			sp.name = s["name"].str();
		sp.texture = map.texture(s["t"].i(-1));
		const TextureInfo *tex = sp.texture >= 0 ? &a.textures[sp.texture] : nullptr;
		float tw = tex && tex->w ? (float)tex->w : 1, th = tex && tex->h ? (float)tex->h : 1;
		const Json &r = s["r"];
		sp.uv = { r[(size_t)0].f() / tw, r[1].f() / th, (r[(size_t)0].f() + r[2].f()) / tw, (r[1].f() + r[3].f()) / th };
		sp.draw_size = { r[2].f(), r[3].f() };
		sp.draw_offset = json_vec2(s["o"]);
		sp.rect_size = json_vec2(s["s"], sp.draw_size);
		sp.pivot = json_vec2(s["p"]);
		sp.ppu = s["ppu"].f(100);
		const Json &b = s["b"];
		for (int k = 0; k < 4 && k < (int)b.size(); k++)
			sp.border[k] = b[(size_t)k].f();
		a.sprites.push_back(sp);
	}
	map.clips = (int)a.clips.size();
	for (const Json &c : root["clips"].elements()) {
		auto clip = AnimClip::load(c);
		for (auto &b : clip->bindings)
			for (auto &k : b.sprite_keys)
				k.second = map.sprite(k.second);
		a.clips.push_back(std::move(clip));
	}
	map.controllers = (int)a.controllers.size();
	for (const Json &c : root["controllers"].elements()) {
		auto ctrl = AnimController::load(c);
		if (ctrl->base >= 0) {
			ctrl->base = map.controller(ctrl->base);
			std::unordered_map<int, int> o;
			for (auto &kv : ctrl->overrides)
				o[map.clip(kv.first)] = map.clip(kv.second);
			ctrl->overrides = std::move(o);
		}
		for (auto &l : ctrl->layers)
			for (auto &s : l.states) {
				s.clip = map.clip(s.clip);
				for (auto &b : s.blend)
					b.second = map.clip(b.second);
			}
		a.controllers.push_back(std::move(ctrl));
	}
	map.fonts = (int)a.fonts.size();
	for (const Json &f : root["fonts"].elements()) {
		auto font = Font::load(f);
		font->texture = map.texture(font->texture);
		a.fonts.push_back(std::move(font));
	}
}

static std::unordered_map<std::string, Json> &scriptables()
{
	static std::unordered_map<std::string, Json> m;
	return m;
}

const Json &scriptable(const std::string &guid)
{
	auto it = scriptables().find(guid);
	return it == scriptables().end() ? Json::null_value() : it->second;
}

static void load_scriptables(const Json &root)
{
	for (const auto &kv : root["assets"].items())
		if (!scriptables().count(kv.first))
			scriptables()[kv.first] = kv.second;
}

// Makes the objects of a converted file in a scene: parents, transforms, components.
static void build_objects(Scene &scene, const std::shared_ptr<Json> &src, const LoadMap &map, bool prefab)
{
	const Json &objs = (*src)["objects"];
	std::vector<GameObject *> made;
	made.reserve(objs.size());
	for (const Json &o : objs.elements()) {
		auto g = std::make_unique<GameObject>();
		g->id = (uint32_t)(int64_t)o["id"].num();
		g->name = o["name"].is_string() ? o["name"].str() : "";
		g->active_self = o["active"].b(true);
		g->prefab_asset = prefab;
		g->layer = o["layer"].i();
		if (o["tag"].is_string())
			g->tag = o["tag"].str();
		const Json &p = o["pos"];
		g->local_pos = { p[(size_t)0].f(), p[1].f(), p[2].f() };
		g->local_rot = o["rot"].f();
		const Json &s = o["scale"];
		g->local_scale = { s[(size_t)0].f(1), s[1].f(1), s[2].f(1) };
		g->mirror_y = o["roty"].i() == 180;
		g->mirror_x = o["rotx"].i() == 180;
		if (o.has("rect")) {
			const Json &r = o["rect"];
			g->is_rect = true;
			g->rect.anchor_min = json_vec2(r["amin"], { 0.5f, 0.5f });
			g->rect.anchor_max = json_vec2(r["amax"], { 0.5f, 0.5f });
			g->rect.anchored = json_vec2(r["pos"]);
			g->rect.size = json_vec2(r["size"], { 100, 100 });
			g->rect.pivot = json_vec2(r["pivot"], { 0.5f, 0.5f });
		}
		g->scene = &scene;
		g->source = src;
		int parent = o["parent"].i(-1);
		if (parent >= 0 && parent < (int)made.size()) {
			// A RectTransform under a plain Transform sits at its anchored position (the parent has no rect): the
			// shopkeepers' and Thoma's dialog points over their heads. Unity's saved localPosition is stale there.
			if (g->is_rect && !made[parent]->is_rect) {
				g->local_pos.x = g->rect.anchored.x;
				g->local_pos.y = g->rect.anchored.y;
			}
			g->parent = made[parent];
			made[parent]->children.push_back(g.get());
		}
		made.push_back(g.get());
		scene.by_id[g->id] = g.get();
		scene.objects.push_back(std::move(g));
		g_structure_epoch++;
	}
	for (size_t i = 0; i < made.size(); i++) {
		GameObject *g = made[i];
		for (const Json &c : objs[i]["c"].elements()) {
			auto comp = make_component(c, scene, g, map);
			if (!comp)
				continue;
			if (comp->file_id)
				scene.comp_by_id[comp->file_id] = comp.get();
			g->components.push_back(std::move(comp));
		}
		// A TextMeshPro in the world sorts by its MeshRenderer's sorting order (the coin door's "get N coins"
		// sits over the door), not the TMP component's own.
		if (Text *t = g->get<Text>())
			for (const Json &c : objs[i]["c"].elements())
				if (c["type"].str() == "MeshRenderer")
					t->order = c["order"].i();
	}
	// Canvases point at their cameras.
	for (size_t i = 0; i < made.size(); i++)
		if (auto *cv = made[i]->get<Canvas>())
			for (const Json &c : objs[i]["c"].elements())
				if (c["type"].str() == "Canvas") {
					int ci = c["camera"].i(-1);
					cv->camera = ci >= 0 && ci < (int)made.size() ? made[ci] : nullptr;
				}
}

static std::shared_ptr<Json> read_json(const std::string &path)
{
	std::vector<uint8_t> bytes;
	if (!platform::read_file(path, bytes)) {
		log("%s not found", path.c_str());
		return nullptr;
	}
	std::string error;
	auto src = std::make_shared<Json>(Json::parse((const char *)bytes.data(), bytes.size(), &error));
	if (!src->is_object()) {
		log("%s: %s", path.c_str(), error.c_str());
		return nullptr;
	}
	return src;
}

static Scene &prefab_holder()
{
	static Scene s;
	s.name = "(prefabs)";
	return s;
}

static std::unordered_map<std::string, std::shared_ptr<Json>> &prefab_sources()
{
	static std::unordered_map<std::string, std::shared_ptr<Json>> m;
	return m;
}

static bool ensure_prefab(const std::string &guid)
{
	static std::unordered_map<std::string, bool> loaded;
	auto it = loaded.find(guid);
	if (it != loaded.end())
		return it->second;
	loaded[guid] = false;
	auto src = read_json("prefabs/" + guid + ".json");
	if (!src)
		return false;
	Scene &holder = prefab_holder();
	holder.loading = true;
	LoadMap map;
	load_assets(*src, map);
	load_scriptables(*src);
	build_objects(holder, src, map, true);
	holder.loading = false;
	loaded[guid] = true;
	prefab_sources()[guid] = src;
	return true;
}

// The prefabs a scene's fields name (spawned enemies, attacks, effects), read and their textures decoded while
// the scene loads, not the first time one is instantiated in play: no hitch at a boss's first attack.
static void collect_prefabs(const Json &j, std::vector<std::string> &out, int depth = 0)
{
	if (depth > 40)
		return;
	if (j.is_object()) {
		for (const auto &kv : j.items()) {
			if (kv.first == "prefab" && kv.second.is_string()) {
				if (std::find(out.begin(), out.end(), kv.second.str()) == out.end())
					out.push_back(kv.second.str());
			} else if (kv.second.is_object() || kv.second.is_array())
				collect_prefabs(kv.second, out, depth + 1);
		}
	} else if (j.is_array())
		for (const Json &e : j.elements())
			if (e.is_object() || e.is_array())
				collect_prefabs(e, out, depth + 1);
}

void preload_prefabs(const Scene &scene, size_t texture_budget)
{
	if (!scene.source)
		return;
	std::vector<std::string> guids;
	collect_prefabs(*scene.source, guids);
	// Prefabs that name others (a portal's enemies, an enemy's shots): one level down too.
	size_t direct = guids.size();
	for (size_t i = 0; i < direct; i++) {
		if (!ensure_prefab(guids[i]))
			continue;
		auto it = prefab_sources().find(guids[i]);
		if (it != prefab_sources().end() && it->second)
			collect_prefabs(*it->second, guids);
	}
	for (size_t i = direct; i < guids.size(); i++)
		ensure_prefab(guids[i]);
	Scene &h = prefab_holder();
	size_t bytes = 0;
	for (const TextureInfo &t : h.textures)
		if (t.handle > 0)
			bytes += (size_t)t.w * t.h * 4;
	std::vector<int> want;
	for (int i : h.used_textures(false)) {
		TextureInfo &t = h.textures[i];
		if (t.handle)
			continue;
		size_t sz = (size_t)t.w * t.h * 4;
		if (bytes + sz > texture_budget)
			continue;
		want.push_back(i);
		bytes += sz;
	}
	h.load_textures(want);
}

GameObject *prefab_object(const std::string &guid, uint32_t id)
{
	if (!ensure_prefab(guid))
		return nullptr;
	auto &m = prefab_holder().by_id;
	auto it = m.find(id);
	return it == m.end() ? nullptr : it->second;
}

Component *prefab_component(const std::string &guid, uint32_t id)
{
	if (!ensure_prefab(guid))
		return nullptr;
	return prefab_holder().component_by_file_id(id);
}

std::unique_ptr<Scene> load_scene(const std::string &name)
{
	auto src = read_json("scenes/" + name + ".json");
	if (!src)
		return nullptr;
	auto scene = std::make_unique<Scene>();
	scene->name = name;
	scene->source = src;
	scene->loading = true;
	LoadMap map;
	load_assets(*src, map);
	load_scriptables(*src);
	scene->scene_textures = map.textures;
	build_objects(*scene, src, map, false);
	scene->loading = false;
	return scene;
}

} // namespace mq
