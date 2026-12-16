// A 2D physics enough for Mombo Quest's platforming, standing in for Unity's Box2D: dynamic bodies are moved and
// pushed out of solid colliders, triggers and collisions are reported, and Physics2D's queries are answered.
#pragma once

#include "scene.h"

namespace mq {

class Rigidbody2D;

enum class ShapeKind : uint8_t { Box, Circle, Polygon, Edge, TileSolids };

class Collider : public Component {
public:
	ShapeKind kind = ShapeKind::Box;
	bool is_trigger = false;
	bool used_by_effector = false;
	Vec2 offset;
	Vec2 size { 1, 1 };   // box, capsule
	float radius = 0.5f;  // circle; edge radius
	std::vector<std::vector<Vec2>> paths; // polygon paths, edge points (paths[0])
	std::string material;
	float friction = 0.4f, bounciness = 0;

	// World-space shape, refreshed by world_shape().
	struct World {
		Rect aabb;
		std::vector<std::vector<Vec2>> polys; // convex pieces (boxes, tile polygons) or loops
		std::vector<std::pair<Vec2, Vec2>> segments;
		Vec2 center;
		float radius = 0;
		bool circle = false;
		bool box_axis_aligned = false;
	};
	const World &world_shape();
	Rect aabb() { return world_shape().aabb; }
	Rigidbody2D *attached_body() const;
	bool one_way() const; // a PlatformEffector2D with one way on its object
	Vec2 one_way_up() const;
	std::unique_ptr<Component> clone() const override { return std::make_unique<Collider>(*this); }
	void on_enable() override;
	void on_disable() override;
	void on_destroy() override;
	bool overlap_point(Vec2 p);
	bool overlaps_rect(const Rect &r);
	bool overlaps(Collider *other);

	// Tile solids live in a grid lookup instead of polygon lists.
	std::vector<Rect> tile_rects;
	std::vector<std::vector<Vec2>> tile_polys;
	uint64_t shape_stamp = ~0ull;
	World world_;
	int registered = 0;
	// What world_ was built from: when it matches, the shape is only re-stamped, not rebuilt.
	struct Built {
		bool valid = false;
		Affine m;
		Vec2 offset, size;
		float radius = 0, sum = 0;
		ShapeKind kind = ShapeKind::Box;
		size_t n = 0;
	} built_;
	Rigidbody2D *step_body = nullptr; // attached_body(), worked out once per physics step
};

class Rigidbody2D : public Component {
public:
	int body_type = 0; // 0 dynamic, 1 kinematic, 2 static
	bool simulated = true;
	float mass = 1, drag = 0;
	float gravity_scale = 1;
	int constraints = 0; // 1 freeze x, 2 freeze y, 4 freeze rotation
	Vec2 velocity;
	float angular_velocity = 0;
	bool is_kinematic() const { return body_type == 1; }
	void move_position(Vec2 p) { target = p; has_target = true; }
	void add_force(Vec2 f, bool impulse = false);
	Vec2 target;
	bool has_target = false;
	std::unique_ptr<Component> clone() const override { return std::make_unique<Rigidbody2D>(*this); }
	// Contacts this step, for grounded-style checks.
	bool touching_below = false, touching_above = false, touching_side = false;
};

class PlatformEffector2D : public Component {
public:
	bool one_way = true;
	float surface_arc = 180;
	float rotational_offset = 0;
	std::unique_ptr<Component> clone() const override { return std::make_unique<PlatformEffector2D>(*this); }
};

class AreaEffector2D : public Component {
public:
	float angle = 0, magnitude = 0;
	std::unique_ptr<Component> clone() const override { return std::make_unique<AreaEffector2D>(*this); }
};

struct RaycastHit {
	Collider *collider = nullptr;
	Vec2 point, normal;
	float distance = 0;
	float fraction = 0;
	explicit operator bool() const { return collider != nullptr; }
	GameObject *object() const;
};

namespace physics {

constexpr float GRAVITY = -9.81f;
constexpr float FIXED_DT = 0.015f; // ProjectSettings/TimeManager: Fixed Timestep

void reset();
void print_profile(long frames);
void step(Scene &scene, float dt);
void register_collider(Collider *c);
void unregister_collider(Collider *c);

// Layer masks are Unity's: bit n for layer n. ~0 for all.
Collider *overlap_area(Vec2 a, Vec2 b, uint32_t mask, const Collider *ignore = nullptr);
Collider *overlap_circle(Vec2 c, float r, uint32_t mask, const Collider *ignore = nullptr);
Collider *overlap_point(Vec2 p, uint32_t mask);
void overlap_area_all(Vec2 a, Vec2 b, uint32_t mask, std::vector<Collider *> &out);
void overlap_circle_all(Vec2 c, float r, uint32_t mask, std::vector<Collider *> &out);
RaycastHit raycast(Vec2 origin, Vec2 direction, float distance, uint32_t mask, bool hit_triggers = false);
void raycast_all(Vec2 origin, Vec2 direction, float distance, uint32_t mask, std::vector<RaycastHit> &out);
bool layers_collide(int a, int b);
void load_layer_matrix(const std::vector<uint32_t> &rows);
int layer_from_name(const std::string &name);
uint32_t mask_from_names(std::initializer_list<const char *> names);
bool queries_hit_triggers();

} // namespace physics

} // namespace mq
