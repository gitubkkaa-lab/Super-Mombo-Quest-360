// Unity's built-in components the game uses, re-made: renderers, colliders, bodies, cameras, animators, UI.
#pragma once

#include "anim.h"
#include "scene.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- rendering

struct Material {
	bool additive = false;
	Color color { 1, 1, 1, 1 };
	int texture = -1; // scene texture index for materials that bring their own (tilemaps, raw images)
	std::string name;
	std::string shader;
};

class Renderer : public Component {
public:
	int order = 0;
	int sorting_layer = 0;
	Material material;
	bool visible = true;
	virtual Rect bounds() const { return {}; }
};

class SpriteRenderer : public Renderer {
public:
	int sprite = -1;
	Color color;
	bool flip_x = false, flip_y = false;
	int draw_mode = 0; // 0 simple, 1 sliced, 2 tiled
	int tile_mode = 0; // tiled: 0 continuous, 1 adaptive (stretched until adaptive_threshold, then tiled)
	float adaptive_threshold = 0.5f;
	Vec2 size { 1, 1 };
	int mask_interaction = 0;
	float flash = 0; // the hit flash (the game's _FlashAmount): 1 draws the sprite white
	std::unique_ptr<Component> clone() const override { return std::make_unique<SpriteRenderer>(*this); }
	Rect bounds() const override;
};

class SpriteMask : public Renderer {
public:
	int sprite = -1;
	std::unique_ptr<Component> clone() const override { return std::make_unique<SpriteMask>(*this); }
};

class Tilemap : public Renderer {
public:
	struct Quad {
		Vec2 p0, p1;
		float uv[8];
		int anim = -1;
		uint32_t flags = 0;
		int sub = -1;
	};
	struct Anim {
		float fps = 4, delay = 0;
		int loop_delay = 0;
		std::vector<Rect> frames; // Unity uv rects, v up
	};
	int texture = -1;
	Vec2 cell { 1, 1 };
	std::vector<Quad> quads;
	std::vector<Anim> anims;
	std::vector<Rect> solids;                // full tiles, merged, local space
	std::vector<std::vector<Vec2>> polygons; // other tile shapes, local space
	Color tint;
	bool is_trigger = false;
	Vec2 parallax { 1, 1 };
	Rect local_bounds;
	std::string physics_material;
	std::unique_ptr<Component> clone() const override { return std::make_unique<Tilemap>(*this); }
	Rect bounds() const override;
};

class TrailRenderer : public Renderer {
public:
	float time = 0.2f, width = 0.1f;
	Color c0, c1;
	struct Point {
		Vec2 p;
		float t;
	};
	std::vector<Point> points;
	bool emitting = true;
	void late_update(float dt) override;
	void clear() { points.clear(); }
	std::unique_ptr<Component> clone() const override { return std::make_unique<TrailRenderer>(*this); }
};

class ParticleSystem : public Renderer {
public:
	struct Particle {
		Vec2 pos, vel;
		float life, max_life, size, rot;
		Color color;
		int sprite;
	};
	struct Settings {
		float duration = 5;
		bool loop = true, prewarm = false, play_on_awake = true, world_space = true;
		float life[2] = { 5, 5 }, speed[2] = { 5, 5 }, size[2] = { 1, 1 }, rot[2] = { 0, 0 }, gravity[2] = { 0, 0 };
		float rate[2] = { 10, 10 };
		Color color;
		int max = 1000;
		std::vector<std::pair<float, float>> bursts;
		int shape = -1;
		float radius = 1, angle = 25;
		Vec3 box { 1, 1, 1 };
		std::vector<Color> fade;
		bool size_over_life = false;
		std::vector<int> sprites;
		bool has_vel = false;
		float vel_x[2] = { 0, 0 }, vel_y[2] = { 0, 0 };
	} settings;
	std::vector<Particle> particles;
	bool playing = false;
	float time = 0, emit_accum = 0;
	size_t next_burst = 0;
	int render_mode = 0;
	int default_sprite = -1;
	void play();
	void stop(bool clear = false);
	void emit(int count);
	void awake() override;
	void update(float dt) override;
	std::unique_ptr<Component> clone() const override { return std::make_unique<ParticleSystem>(*this); }
};

class Camera : public Component {
public:
	float ortho_size = 5;
	Color background { 0, 0, 0, 1 };
	float depth = 0;
	int clear_flags = 1;
	// The view: world units to screen pixels.
	Affine world_to_screen() const;
	Affine screen_to_world() const { return world_to_screen().inverse(); }
	Rect view_rect() const;
	std::unique_ptr<Component> clone() const override { return std::make_unique<Camera>(*this); }
	static Camera *main();
};

// ------------------------------------------------------------------------------------------------- UI

class Canvas : public Component {
public:
	GameObject *camera = nullptr;
	int render_mode = 0; // 0 overlay, 1 camera, 2 world
	int sort_order = 0;
	bool override_sorting = false;
	Vec2 reference { 800, 600 };
	int scale_mode = 0;
	float match = 0;
	float scale_factor = 1;
	float ref_ppu = 100; // CanvasScaler.referencePixelsPerUnit
	float plane_distance = 100;
	std::unique_ptr<Component> clone() const override { return std::make_unique<Canvas>(*this); }
	// Pixels of the 1280x720 frame per canvas unit, for screen-space canvases.
	float screen_scale() const;
};

class CanvasGroup : public Component {
public:
	float alpha = 1;
	bool interactable = true;
	std::unique_ptr<Component> clone() const override { return std::make_unique<CanvasGroup>(*this); }
};

class Graphic : public Component {
public:
	Color color;
	bool raycast = true;
	Material material;
};

class Image : public Graphic {
public:
	int sprite = -1;
	int image_type = 0; // simple, sliced, tiled, filled
	int fill_method = 0, fill_origin = 0;
	float fill_amount = 1;
	bool fill_clockwise = true;
	bool preserve_aspect = false;
	float ppu_multiplier = 1;
	int raw_texture = -1; // RawImage
	std::unique_ptr<Component> clone() const override { return std::make_unique<Image>(*this); }
};

class Text : public Graphic {
public:
	std::string text;
	std::string term; // I2 localization term
	float size = 36;
	int align = 2;    // TMP horizontal: 1 left, 2 center, 4 right, 8 justified
	int valign = 512; // TMP vertical: 256 top, 512 middle, 1024 bottom, 4096 baseline
	int font = -1;
	bool auto_size = false;
	float min_size = 18, max_size = 72;
	bool wrap = true;
	bool world = false; // TextMeshPro (3D) rather than UGUI
	int order = 0;
	float char_spacing = 0, line_spacing = 0;
	int style = 0;
	std::unique_ptr<Component> clone() const override { return std::make_unique<Text>(*this); }
};

class Button : public Component {
public:
	const Json *on_click = nullptr;
	bool interactable = true;
	std::unique_ptr<Component> clone() const override { return std::make_unique<Button>(*this); }
};

// A RectTransform's rect around its pivot, in its own units (y up), and the transform from those units to its
// canvas's: screen-space canvases are 1280x720 pixels scaled by the canvas scaler, y up from the bottom-left;
// world-space canvases are world units.
Rect rect_of(const GameObject *go);
Affine ui_transform(const GameObject *go);
Canvas *canvas_of(const GameObject *go);

// A script the port hasn't re-made: it keeps its fields for the scripts that read them.
class Script : public Component {
public:
	std::unique_ptr<Component> clone() const override { return std::make_unique<Script>(*this); }
};

// How a scene file's asset indices map into the shared asset tables.
struct LoadMap {
	std::vector<int> textures;
	int sprites = 0, clips = 0, controllers = 0, fonts = 0;
	int texture(int i) const { return i >= 0 && i < (int)textures.size() ? textures[i] : -1; }
	int sprite(int i) const { return i >= 0 ? i + sprites : -1; }
	int clip(int i) const { return i >= 0 ? i + clips : -1; }
	int controller(int i) const { return i >= 0 ? i + controllers : -1; }
	int font(int i) const { return i >= 0 ? i + fonts : -1; }
};

// Creates the component a converted entry describes, or a generic script holder; null for entries that only
// add to another component (ParticleSystemRenderer, CanvasScaler).
std::unique_ptr<Component> make_component(const Json &c, Scene &scene, GameObject *go, const LoadMap &map);
Material load_material(const Json &m, const LoadMap &map);
Color json_color(const Json &c, Color fallback = Color());
Vec2 json_vec2(const Json &v, Vec2 fallback = Vec2());

// Scenes, by the build settings' order (data/scenes/index.json).
std::unique_ptr<Scene> load_scene(const std::string &name);
const std::vector<std::string> &scene_list();
void request_scene(const std::string &name); // SceneManager.LoadScene: switches at the end of the frame
bool take_scene_request(std::string &name);

} // namespace mq
