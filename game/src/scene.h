// The port's stand-in for Unity's scene model: GameObjects in a hierarchy, each with a transform and components.
// Scenes come from the converter's JSON (scene_load.cpp); behaviours, the game's scripts ported to C++, attach by
// their Unity class name (behaviour.h).
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "core.h"
#include "json.h"

namespace mq {

class Scene;
class GameObject;
struct AnimClip;
struct AnimController;
struct Font;

// ------------------------------------------------------------------------------------------------- assets

struct TextureInfo {
	std::string file;
	int w = 0, h = 0;
	bool linear = false, wrap = false;
	int handle = 0; // platform texture, 0 until loaded
	uint64_t last_used = 0; // the frame it was last drawn
};

struct Sprite {
	std::string name;
	int texture = -1;
	Rect uv;            // in the texture, 0..1, v down
	Vec2 rect_size;     // the full sprite rect in pixels
	Vec2 draw_offset;   // where the drawn texels sit in the full rect, pixels from its bottom-left
	Vec2 draw_size;     // the drawn texels' size in pixels
	Vec2 pivot;         // pixels from the full rect's bottom-left
	float ppu = 100;
	float border[4] = { 0, 0, 0, 0 }; // left, bottom, right, top in pixels
};

// ------------------------------------------------------------------------------------------------- components

class Component {
public:
	virtual ~Component() = default;
	GameObject *go = nullptr;
	std::string type;
	bool enabled = true;
	uint32_t file_id = 0;
	const Json *data = nullptr; // the converter's fields for scripts: data->get("f")
	int sprite_base = 0;
	int font_base = 0; // the same for fonts
	int exec_order = 0;         // Unity's Script Execution Order: lower runs its Awake, Start and Update first        // where this file's sprites start in the shared table (fields hold file indices)

	virtual void awake() {}
	virtual void start() {}
	virtual void on_enable() {}
	virtual void on_disable() {}
	virtual void update(float) {}
	virtual void fixed_update(float) {}
	virtual void late_update(float) {}
	virtual void on_destroy() {}
	// Physics callbacks (Collider2D other).
	virtual void on_trigger_enter(class Collider *) {}
	virtual void on_trigger_stay(class Collider *) {}
	virtual void on_trigger_exit(class Collider *) {}
	virtual void on_collision_enter(class Collider *, Vec2 /*normal*/) {}
	virtual void on_collision_stay(class Collider *, Vec2) {}
	virtual void on_collision_exit(class Collider *) {}
	// An animation event or SendMessage reached this component.
	virtual bool message(const std::string & /*name*/, const Json * /*arg*/) { return false; }
	// An animation curve drives one of this script's fields.
	virtual bool set_animated(const std::string & /*attr*/, float /*value*/) { return false; }
	virtual std::unique_ptr<Component> clone() const { return nullptr; }

	bool active_and_enabled() const;
	const Json &field(const char *name) const;
	Scene &scene() const;
	// A referenced object or component in a script field ({"ref": fileID}), following Instantiate's remapping.
	GameObject *ref_object(const Json &ref) const;
	Component *ref_component(const Json &ref) const;
	template <class T> T *ref(const Json &r) const;
	template <class T> T *ref_field(const char *name) const { return ref<T>(field(name)); }
	GameObject *ref_object_field(const char *name) const { return ref_object(field(name)); }
	bool started = false;
	bool awoken = false;
};

// ------------------------------------------------------------------------------------------------- objects

struct RectData {
	Vec2 anchor_min { 0.5f, 0.5f }, anchor_max { 0.5f, 0.5f };
	Vec2 anchored { 0, 0 }, size { 100, 100 }, pivot { 0.5f, 0.5f };
};

class GameObject {
public:
	uint32_t id = 0;
	std::string name;
	std::string tag = "Untagged";
	int layer = 0;
	bool active_self = true;
	GameObject *parent = nullptr;
	std::vector<GameObject *> children;
	std::vector<std::unique_ptr<Component>> components;
	Scene *scene = nullptr;
	std::shared_ptr<const Json> source; // keeps the components' data alive across scene changes
	struct CloneMap {
		std::unordered_map<uint32_t, GameObject *> objects;
		std::unordered_map<uint32_t, Component *> components;
	};
	std::shared_ptr<CloneMap> clone_map; // Instantiate's: the original's file ids to this copy's parts
	bool destroyed = false;
	bool dont_destroy = false;
	bool prefab_asset = false; // a prefab's template: never active, only copied by Instantiate

	// Transform, local to the parent.
	Vec3 local_pos;
	float local_rot = 0;     // degrees about z
	Vec3 local_scale { 1, 1, 1 };
	bool mirror_y = false;   // a 180 degree turn about y, which mirrors x
	bool mirror_x = false;   // the same about x, which mirrors y
	bool is_rect = false;
	RectData rect;

	bool active_in_hierarchy() const;
	void set_active(bool active);

	// World transform (2D), cached until the transform or a parent's changes.
	const Affine &world() const;
	// transform.position. A UI object under another one is placed by its RectTransform, so its position is where
	// its pivot is drawn: world units under a world-space canvas, screen pixels under an overlay one.
	Vec2 position() const;
	bool placed_by_rect() const { return is_rect && parent && parent->is_rect; }
	float world_z() const;
	void set_position(Vec2 p);
	void set_position(Vec3 p);
	float rotation() const;
	Vec2 lossy_scale() const;
	void set_local_position(Vec3 p) { local_pos = p; invalidate(); }
	void set_local_scale(Vec3 s) { local_scale = s; invalidate(); }
	void set_local_rotation(float deg) { local_rot = deg; invalidate(); }
	void invalidate() const;
	void set_parent(GameObject *p, bool keep_world = true);

	template <class T> T *get() const
	{
		for (auto &c : components)
			if (auto *t = dynamic_cast<T *>(c.get()))
				return t;
		return nullptr;
	}
	template <class T> T *get_in_children(bool include_inactive = false) const;
	template <class T> T *get_in_parent() const;
	template <class T> void get_all_in_children(std::vector<T *> &out, bool include_inactive = false) const;
	Component *get(const std::string &type) const;
	GameObject *find_child(const std::string &path) const; // "a/b/c", as Transform.Find
	GameObject *find_descendant(const std::string &name) const;
	std::string path() const;

	// SendMessage: to every component of this object.
	bool send(const std::string &message, const Json *arg = nullptr);
	void broadcast(const std::string &message, const Json *arg = nullptr);
	void invalidate_active() const;

private:
	friend class Scene;
	mutable Affine world_;
	mutable bool world_dirty_ = true;
	mutable bool active_cache_valid_ = false;
	mutable bool active_cache_ = true;
};

template <class T> T *GameObject::get_in_children(bool include_inactive) const
{
	if (!include_inactive && !active_in_hierarchy())
		return nullptr;
	if (auto *t = get<T>())
		return t;
	for (auto *c : children)
		if (auto *t = c->get_in_children<T>(include_inactive))
			return t;
	return nullptr;
}

template <class T> T *GameObject::get_in_parent() const
{
	for (const GameObject *g = this; g; g = g->parent)
		if (auto *t = g->get<T>())
			return t;
	return nullptr;
}

template <class T> void GameObject::get_all_in_children(std::vector<T *> &out, bool include_inactive) const
{
	if (!include_inactive && !active_in_hierarchy())
		return;
	for (auto &c : components)
		if (auto *t = dynamic_cast<T *>(c.get()))
			out.push_back(t);
	for (auto *c : children)
		c->get_all_in_children<T>(out, include_inactive);
}

// ------------------------------------------------------------------------------------------------- the scene

// Every scene's assets, appended as scenes load, so objects kept across scenes keep working.
struct Assets {
	std::vector<TextureInfo> textures;
	std::vector<Sprite> sprites;
	std::vector<std::unique_ptr<AnimClip>> clips;
	std::vector<std::unique_ptr<AnimController>> controllers;
	std::vector<std::unique_ptr<Font>> fonts;
	std::unordered_map<std::string, int> texture_by_file;
};
Assets &assets();

// Time, as UnityEngine.Time.
struct GameTime {
	float time = 0, delta = 0, unscaled_time = 0, unscaled_delta = 0, scale = 1;
	float fixed_delta = 0.015f;
	float since_level_load = 0;
	uint64_t frame = 0;
	bool in_fixed = false;
};
extern GameTime g_time;

class Scene {
public:
	std::string name;
	std::vector<TextureInfo> &textures = assets().textures;
	std::vector<Sprite> &sprites = assets().sprites;
	std::vector<std::unique_ptr<AnimClip>> &clips = assets().clips;
	std::vector<std::unique_ptr<AnimController>> &controllers = assets().controllers;
	std::vector<std::unique_ptr<Font>> &fonts = assets().fonts;
	std::vector<std::unique_ptr<GameObject>> objects;
	std::shared_ptr<const Json> source; // the converter's JSON, which components' data points into
	std::unordered_map<uint32_t, GameObject *> by_id;
	std::unordered_map<uint32_t, Component *> comp_by_id;
	std::vector<int> scene_textures; // the textures this scene's file lists, to load up front

	~Scene();
	GameObject *find(const std::string &name) const;            // GameObject.Find: active objects only
	GameObject *find_any(const std::string &name) const;        // including inactive ones
	GameObject *find_with_tag(const std::string &tag) const;
	std::vector<GameObject *> roots() const;
	template <class T> T *find_object() const
	{
		for (auto &o : objects)
			if (!o->destroyed && o->active_in_hierarchy())
				if (auto *t = o->get<T>())
					return t;
		return nullptr;
	}
	template <class T> void find_objects(std::vector<T *> &out, bool include_inactive = false) const
	{
		for (auto &o : objects)
			if (!o->destroyed && (include_inactive || o->active_in_hierarchy()))
				for (auto &c : o->components)
					if (auto *t = dynamic_cast<T *>(c.get()))
						out.push_back(t);
	}
	Component *component_by_file_id(uint32_t fid) const;
	GameObject *object_by_ref(const Json &ref) const; // {"ref": fileID}
	template <class T> T *component_by_ref(const Json &ref) const
	{
		uint32_t fid = (uint32_t)ref["ref"].num();
		if (auto *c = component_by_file_id(fid))
			if (auto *t = dynamic_cast<T *>(c))
				return t;
		if (auto *g = object_by_ref(ref))
			return g->get<T>();
		return nullptr;
	}

	GameObject *create(const std::string &name, GameObject *parent = nullptr);
	// at: where the clone goes (world position, rotation in degrees) before its components wake, as Unity's
	// Instantiate(original, position, rotation) has Awake see it there.
	GameObject *instantiate(const GameObject *original, GameObject *parent = nullptr, const Vec3 *at = nullptr, float rot = 0);
	void destroy(GameObject *go, float delay = 0);
	void collect_destroyed();

	int texture_handle(int index); // loads on first use
	// Loads these textures at once: the files read in turn, the PNGs decoded on all the cores, then made textures.
	void load_textures(const std::vector<int> &indices);
	void load_all_textures();
	void unload_textures();
	// The ones its objects can draw: renderers, images, text, animations; active_only: just the active objects'.
	std::vector<int> used_textures(bool active_only = false) const;
	void unload_textures_except(const std::vector<int> &keep);

	// The loop's calls into every component.
	void run_awake_start();
	void update(float dt);
	void animate(float dt); // every Animator, after Update and the coroutines
	void fixed_update(float dt);
	void late_update(float dt);

	struct Pending {
		GameObject *go;
		float time;
	};
	std::vector<Pending> pending_destroy;
	bool loading = false;
	bool pending_starts = false; // components were activated since the last start pass
	void run_pending_starts();   // Start for every component due one, by execution order

	// Awake and OnEnable for a component whose object is active, once.
	void activate(Component *c);
	// Adds a component made at run time (AddComponent).
	Component *add_component(GameObject *go, std::unique_ptr<Component> c);
	template <class T> T *add_component(GameObject *go)
	{
		return static_cast<T *>(add_component(go, std::make_unique<T>()));
	}

private:
	GameObject *clone_tree(const GameObject *src, GameObject *parent, GameObject::CloneMap &map);
};

template <class T> T *Component::ref(const Json &r) const
{
	if (Component *c = ref_component(r))
		if (T *t = dynamic_cast<T *>(c))
			return t;
	if (GameObject *g = ref_object(r))
		return g->get<T>();
	return nullptr;
}

// Every update loop and query goes through the current scene, and objects marked DontDestroyOnLoad move across.
Scene *current_scene();
// Counts scene switches: a script kept across scenes compares it to drop pointers into the scene it left.
int scene_generation();
void bump_scene_generation();
void set_current_scene(Scene *scene);

// Ids for objects made at run time: past every file's (prefab ids end below 0x20000000).
uint32_t new_object_id();
// Bumped whenever objects come or go, turn on or off or gain components: lists built from the scene stay good
// while it holds.
extern uint64_t g_structure_epoch;

// Marks an object's root to move to the next scene with it.
void dont_destroy_on_load(GameObject *go);

// Prefabs, loaded from data/prefabs/<guid>.json on first use and kept: their ids are the same in every file.
GameObject *prefab_object(const std::string &guid, uint32_t id);
// Reads the prefabs a scene names and decodes their textures, up to a budget of loaded texture bytes.
void preload_prefabs(const Scene &scene, size_t texture_budget);
Component *prefab_component(const std::string &guid, uint32_t id);
// ScriptableObject assets by guid: {"type", "name", "f": fields}; null when unknown.
const Json &scriptable(const std::string &guid);

} // namespace mq
