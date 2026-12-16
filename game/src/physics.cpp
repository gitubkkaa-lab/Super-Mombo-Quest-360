#include "physics.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <set>
#include <unordered_map>

#include "components.h"

namespace mq {

namespace {

std::vector<Collider *> colliders;
std::vector<Rigidbody2D *> body_list; // the scene's bodies in scene order, while g_structure_epoch holds
uint64_t body_epoch = 0;
const Scene *body_scene = nullptr;
uint32_t layer_matrix[32];
bool matrix_loaded = false;
const char *layer_names[32] = { "Default", "TransparentFX", "Ignore Raycast", "", "Water", "UI", "", "", "Mombo",
	"Ground", "Enemies", "Objects", "WallTriggers", "MomboTrigger", "AttackTrigger", "PassThroughPlatform",
	"PassThroughObjects", "Projectiles", "Collectables", "Spikes", "BreakebleTrigger", "Exits", "AutoKill",
	"NotGroudedColliders", "EletricTarget", "EletricTargetPhysic", "EletricTargetTrigger", "FireExtraTrigger",
	"HeadSmashTrigger", "EnemyWall", "Platform", "" };

struct PairKey {
	Collider *a, *b;
	bool operator<(const PairKey &o) const { return a < o.a || (a == o.a && b < o.b); }
};
bool operator==(const PairKey &x, const PairKey &y) { return x.a == y.a && x.b == y.b; }
// A sorted vector: the same order a std::set walks, without a heap node per pair every step.
struct PairSet {
	std::vector<PairKey> v;
	size_t count(const PairKey &k) const { return std::binary_search(v.begin(), v.end(), k) ? 1 : 0; }
	void insert(const PairKey &k) { v.push_back(k); } // finish() sorts
	void finish()
	{
		std::sort(v.begin(), v.end());
		v.erase(std::unique(v.begin(), v.end()), v.end());
	}
	void clear() { v.clear(); }
	auto begin() const { return v.begin(); }
	auto end() const { return v.end(); }
	template <class F> void drop_if(F f) { v.erase(std::remove_if(v.begin(), v.end(), f), v.end()); }
};
PairSet trigger_pairs, collision_pairs;
uint64_t step_counter = 0;
// Where physics time goes, for the profile line at exit: [0] bodies, [1] triggers, [2] queries; query_scans counts
// the colliders the queries looked at.
double prof[3];
uint64_t query_calls = 0, query_scans = 0;
double prof_now();
int query_depth = 0;
struct QueryTimer {
	double t;
	QueryTimer() : t(query_depth++ ? 0 : prof_now()) { query_calls++; }
	~QueryTimer()
	{
		if (--query_depth == 0)
			prof[2] += prof_now() - t;
	}
};
double prof_now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ----------------------------------------------------------------------------------------- geometry

struct Mtv {
	bool hit = false;
	Vec2 normal; // pushes the body out
	float depth = 0;
	bool round = false; // against a rounded corner of the body
};

Mtv rect_rect(const Rect &body, const Rect &s)
{
	Mtv m;
	float ox = std::min(body.x1, s.x1) - std::max(body.x0, s.x0);
	float oy = std::min(body.y1, s.y1) - std::max(body.y0, s.y0);
	if (ox <= 0 || oy <= 0)
		return m;
	m.hit = true;
	Vec2 bc = body.center(), sc = s.center();
	if (ox < oy) {
		m.depth = ox;
		m.normal = { bc.x < sc.x ? -1.0f : 1.0f, 0 };
	} else {
		m.depth = oy;
		m.normal = { 0, bc.y < sc.y ? -1.0f : 1.0f };
	}
	return m;
}

// The body's rect with its corners rounded by r (a BoxCollider2D's edge radius: Box2D's rounded box). Where only a
// rounded corner meets the solid's corner, the push is along the line between the two corners, as Box2D's, so a
// body standing on a ledge's very end slides off it instead of resting on the square corner Unity doesn't have.
Mtv rect_rect_round(const Rect &body, const Rect &s, float r)
{
	Mtv m = rect_rect(body, s);
	if (!m.hit || r <= 0)
		return m;
	Rect c { body.x0 + r, body.y0 + r, body.x1 - r, body.y1 - r };
	bool right = s.x0 > c.x1, left = c.x0 > s.x1, above = s.y0 > c.y1, below = c.y0 > s.y1;
	if (!(right || left) || !(above || below))
		return m; // a side of the core faces the solid: the box's push
	float gx = right ? s.x0 - c.x1 : c.x0 - s.x1, gy = above ? s.y0 - c.y1 : c.y0 - s.y1;
	float d = std::sqrt(gx * gx + gy * gy);
	if (d >= r) {
		m.hit = false;
		return m;
	}
	Vec2 sp { right ? s.x0 : s.x1, above ? s.y0 : s.y1 }, cp { right ? c.x1 : c.x0, above ? c.y1 : c.y0 };
	m.normal = d > 1e-6f ? (cp - sp) / d : Vec2(0, 1);
	m.depth = r - d;
	m.round = true;
	return m;
}

void project(const Vec2 *pts, size_t n, Vec2 axis, float &lo, float &hi)
{
	lo = FLT_MAX;
	hi = -FLT_MAX;
	for (size_t i = 0; i < n; i++) {
		float d = pts[i].dot(axis);
		lo = std::min(lo, d);
		hi = std::max(hi, d);
	}
}

// SAT between the body's rect and a convex polygon or a segment (n = 2).
Mtv rect_convex(const Rect &body, const Vec2 *pts, size_t n)
{
	Mtv m;
	Vec2 box[4] = { { body.x0, body.y0 }, { body.x1, body.y0 }, { body.x1, body.y1 }, { body.x0, body.y1 } };
	Vec2 axes[34];
	size_t na = 0;
	axes[na++] = { 1, 0 };
	axes[na++] = { 0, 1 };
	for (size_t i = 0; i < n && na < 34; i++) {
		Vec2 e = pts[(i + 1) % n] - pts[i];
		if (e.sqr() < 1e-10f)
			continue;
		axes[na++] = e.perp().normalized();
		if (n == 2)
			break;
	}
	float best = FLT_MAX;
	Vec2 best_axis;
	Vec2 bc = body.center();
	Vec2 pc;
	for (size_t i = 0; i < n; i++)
		pc += pts[i];
	pc = pc / (float)n;
	for (size_t a = 0; a < na; a++) {
		float b0, b1, p0, p1;
		project(box, 4, axes[a], b0, b1);
		project(pts, n, axes[a], p0, p1);
		float o = std::min(b1, p1) - std::max(b0, p0);
		if (o <= 0)
			return m;
		if (o < best) {
			best = o;
			best_axis = axes[a];
		}
	}
	if (n == 2) {
		// A segment pushes out along its normal, toward the side the body's centre is on.
		Vec2 nrm = (pts[1] - pts[0]).perp().normalized();
		float side = (bc - pts[0]).dot(nrm);
		float b0, b1, p0, p1;
		project(box, 4, nrm, b0, b1);
		project(pts, 2, nrm, p0, p1);
		if (side >= 0) {
			m.normal = nrm;
			m.depth = p1 - b0;
		} else {
			m.normal = -nrm;
			m.depth = b1 - p0;
		}
		// Prefer the axis push when it is clearly shorter (segment ends).
		if (best < m.depth * 0.5f && std::fabs(best_axis.dot(nrm)) < 0.99f) {
			m.depth = best;
			m.normal = (bc - pc).dot(best_axis) >= 0 ? best_axis : -best_axis;
		}
		m.hit = m.depth > 0;
		return m;
	}
	m.hit = true;
	m.depth = best;
	m.normal = (bc - pc).dot(best_axis) >= 0 ? best_axis : -best_axis;
	return m;
}

// The same rounded body against a convex polygon: where the body's core is clear of it, the shortest line between the
// two shapes is the contact. Only a corner of the core against a corner of the polygon counts as a rounded contact (a
// core corner over a polygon's face is a face push, a slope keeps its own normal).
Mtv rect_convex_round(const Rect &body, const Vec2 *pts, size_t n, float r)
{
	Mtv m = rect_convex(body, pts, n);
	if (!m.hit || r <= 0 || n < 3)
		return m;
	Rect c { body.x0 + r, body.y0 + r, body.x1 - r, body.y1 - r };
	if (rect_convex(c, pts, n).hit)
		return m; // the core itself is in: the box's push
	Vec2 core[4] = { { c.x0, c.y0 }, { c.x1, c.y0 }, { c.x1, c.y1 }, { c.x0, c.y1 } };
	float best = FLT_MAX;
	Vec2 from, to; // core point, polygon point
	bool corner = false;
	auto closest = [](Vec2 a, Vec2 b, Vec2 p, bool &end) {
		Vec2 e = b - a;
		float t = e.sqr() > 1e-12f ? clampf((p - a).dot(e) / e.sqr(), 0, 1) : 0;
		end = t <= 1e-4f || t >= 1 - 1e-4f;
		return a + e * t;
	};
	for (int i = 0; i < 4; i++)
		for (size_t k = 0; k < n; k++) {
			bool end;
			Vec2 q = closest(pts[k], pts[(k + 1) % n], core[i], end);
			float d = (core[i] - q).length();
			if (d < best) {
				best = d;
				from = core[i];
				to = q;
				corner = end;
			}
		}
	for (size_t k = 0; k < n; k++)
		for (int i = 0; i < 4; i++) {
			bool end;
			Vec2 q = closest(core[i], core[(i + 1) % 4], pts[k], end);
			float d = (q - pts[k]).length();
			if (d < best) {
				best = d;
				from = q;
				to = pts[k];
				corner = end;
			}
		}
	if (best >= r) {
		m.hit = false;
		return m;
	}
	if (best < 1e-6f || !corner)
		return m;
	m.normal = (from - to) / best;
	m.depth = r - best;
	m.round = true;
	return m;
}

Mtv rect_circle(const Rect &body, Vec2 c, float r)
{
	Mtv m;
	Vec2 q { clampf(c.x, body.x0, body.x1), clampf(c.y, body.y0, body.y1) };
	Vec2 d = q - c;
	float dist = d.length();
	if (dist >= r)
		return m;
	m.hit = true;
	if (dist < 1e-6f) {
		Vec2 bc = body.center();
		m.normal = (bc - c).normalized();
		if (m.normal.sqr() == 0)
			m.normal = { 0, 1 };
		m.depth = r;
	} else {
		m.normal = d / dist;
		m.depth = r - dist;
	}
	return m;
}

bool point_in_poly(Vec2 p, const std::vector<Vec2> &poly)
{
	bool in = false;
	for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
		if ((poly[i].y > p.y) != (poly[j].y > p.y) &&
			p.x < (poly[j].x - poly[i].x) * (p.y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
			in = !in;
	}
	return in;
}

bool segment_hits_rect(Vec2 a, Vec2 b, const Rect &r)
{
	if (r.contains(a) || r.contains(b))
		return true;
	Vec2 pts[2] = { a, b };
	return rect_convex(r, pts, 2).hit;
}

bool convex(const std::vector<Vec2> &p)
{
	if (p.size() < 3)
		return false;
	float sign = 0;
	for (size_t i = 0; i < p.size(); i++) {
		Vec2 a = p[i], b = p[(i + 1) % p.size()], c = p[(i + 2) % p.size()];
		float cr = (b - a).cross(c - b);
		if (std::fabs(cr) < 1e-7f)
			continue;
		if (sign == 0)
			sign = cr;
		else if ((cr > 0) != (sign > 0))
			return false;
	}
	return true;
}

bool ray_segment(Vec2 o, Vec2 d, float maxd, Vec2 a, Vec2 b, float &t, Vec2 &n)
{
	Vec2 e = b - a;
	float den = d.cross(e);
	if (std::fabs(den) < 1e-9f)
		return false;
	Vec2 ao = a - o;
	float tt = ao.cross(e) / den;
	float s = ao.cross(d) / den;
	if (tt < 0 || tt > maxd || s < 0 || s > 1)
		return false;
	t = tt;
	n = e.perp().normalized();
	if (n.dot(d) > 0)
		n = -n;
	return true;
}

bool ray_rect(Vec2 o, Vec2 d, float maxd, const Rect &r, float &t, Vec2 &n)
{
	float tmin = 0, tmax = maxd;
	Vec2 nn;
	for (int axis = 0; axis < 2; axis++) {
		float od = axis ? o.y : o.x, dd = axis ? d.y : d.x;
		float lo = axis ? r.y0 : r.x0, hi = axis ? r.y1 : r.x1;
		if (std::fabs(dd) < 1e-9f) {
			if (od < lo || od > hi)
				return false;
			continue;
		}
		float t1 = (lo - od) / dd, t2 = (hi - od) / dd;
		Vec2 n1 = axis ? Vec2(0, -1) : Vec2(-1, 0);
		if (t1 > t2) {
			std::swap(t1, t2);
			n1 = -n1;
		}
		if (t1 > tmin) {
			tmin = t1;
			nn = n1;
		}
		tmax = std::min(tmax, t2);
		if (tmin > tmax)
			return false;
	}
	if (tmin == 0 && r.contains(o)) {
		t = 0;
		n = -d;
		return true; // Unity reports a ray starting inside a collider at distance 0
	}
	t = tmin;
	n = nn;
	return true;
}

bool ray_circle(Vec2 o, Vec2 d, float maxd, Vec2 c, float r, float &t, Vec2 &n)
{
	Vec2 m = o - c;
	float b = m.dot(d), cc = m.sqr() - r * r;
	if (cc > 0 && b > 0)
		return false;
	float disc = b * b - cc;
	if (disc < 0)
		return false;
	t = -b - std::sqrt(disc);
	if (t < 0)
		t = 0;
	if (t > maxd)
		return false;
	n = (o + d * t - c).normalized();
	return true;
}

bool layer_in(uint32_t mask, int layer) { return (mask >> (layer & 31)) & 1; }

bool usable(Collider *c)
{
	return c && c->go && !c->go->destroyed && c->enabled && c->go->active_in_hierarchy();
}

void send_pair(Collider *self, Collider *other, int kind, Vec2 normal)
{
	// kind: 0 trigger enter, 1 stay, 2 exit, 3 collision enter, 4 stay, 5 exit
	GameObject *targets[2] = { self->go, nullptr };
	if (Rigidbody2D *rb = self->attached_body(); rb && rb->go != self->go)
		targets[1] = rb->go;
	for (GameObject *g : targets) {
		if (!g || g->destroyed)
			continue;
		for (size_t i = 0; i < g->components.size(); i++) {
			Component *c = g->components[i].get();
			if (!c->enabled || !c->started)
				continue;
			switch (kind) {
			case 0: c->on_trigger_enter(other); break;
			case 1: c->on_trigger_stay(other); break;
			case 2: c->on_trigger_exit(other); break;
			case 3: c->on_collision_enter(other, normal); break;
			case 4: c->on_collision_stay(other, normal); break;
			case 5: c->on_collision_exit(other); break;
			}
		}
	}
}

Rect body_rect(Rigidbody2D *rb, std::vector<Collider *> &mine, float &round)
{
	Rect r { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	mine.clear();
	rb->go->get_all_in_children<Collider>(mine);
	bool any = false;
	int solids = 0;
	round = 0;
	for (Collider *c : mine) {
		if (!c->enabled || c->is_trigger || c->attached_body() != rb)
			continue;
		// One box with an edge radius (the Mombo's): its corners are rounded.
		if (++solids == 1 && c->kind == ShapeKind::Box && c->radius > 0)
			round = c->radius;
		else
			round = 0;
		Rect a = c->aabb();
		r.x0 = std::min(r.x0, a.x0);
		r.y0 = std::min(r.y0, a.y0);
		r.x1 = std::max(r.x1, a.x1);
		r.y1 = std::max(r.y1, a.y1);
		any = true;
	}
	if (!any)
		return { 0, 0, 0, 0 };
	return r;
}

} // namespace

// ------------------------------------------------------------------------------------------------- Collider

GameObject *RaycastHit::object() const { return collider ? collider->go : nullptr; }

Rigidbody2D *Collider::attached_body() const { return go ? go->get_in_parent<Rigidbody2D>() : nullptr; }

bool Collider::one_way() const
{
	if (!used_by_effector)
		return false;
	auto *e = go->get<PlatformEffector2D>();
	return e && e->enabled && e->one_way;
}

Vec2 Collider::one_way_up() const
{
	auto *e = go->get<PlatformEffector2D>();
	float a = (go->rotation() + (e ? e->rotational_offset : 0)) * DEG2RAD;
	return { -std::sin(a), std::cos(a) };
}

void Collider::on_enable() { physics::register_collider(this); }
void Collider::on_disable() { physics::unregister_collider(this); }
void Collider::on_destroy() { physics::unregister_collider(this); }

const Collider::World &Collider::world_shape()
{
	if (shape_stamp == step_counter && step_counter != 0)
		return world_;
	shape_stamp = step_counter;
	World &w = world_;
	// Most colliders (the tilemaps above all) don't move: rebuilding them every step was most of the physics time.
	{
		const Affine &cm = go->world();
		float sum = 0;
		size_t n = paths.size() + tile_rects.size() * 7 + tile_polys.size() * 13;
		for (auto &path : paths)
			for (Vec2 p : path)
				sum += p.x * 1.618f + p.y;
		Built &b = built_;
		if (b.valid && b.kind == kind && b.n == n && b.sum == sum && b.radius == radius && b.offset.x == offset.x &&
			b.offset.y == offset.y && b.size.x == size.x && b.size.y == size.y && b.m.a == cm.a && b.m.b == cm.b &&
			b.m.c == cm.c && b.m.d == cm.d && b.m.tx == cm.tx && b.m.ty == cm.ty)
			return w;
		b.valid = true;
		b.kind = kind;
		b.n = n;
		b.sum = sum;
		b.radius = radius;
		b.offset = offset;
		b.size = size;
		b.m = cm;
	}
	w.polys.clear();
	w.segments.clear();
	w.circle = false;
	w.box_axis_aligned = false;
	const Affine &m = go->world();
	auto grow = [&](Rect &r, Vec2 p) {
		r.x0 = std::min(r.x0, p.x);
		r.y0 = std::min(r.y0, p.y);
		r.x1 = std::max(r.x1, p.x);
		r.y1 = std::max(r.y1, p.y);
	};
	Rect box { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	switch (kind) {
	case ShapeKind::Box: {
		Vec2 h = size * 0.5f;
		std::vector<Vec2> pts = { m.apply(offset + Vec2(-h.x, -h.y)), m.apply(offset + Vec2(h.x, -h.y)),
			m.apply(offset + Vec2(h.x, h.y)), m.apply(offset + Vec2(-h.x, h.y)) };
		for (auto &p : pts)
			grow(box, p);
		w.box_axis_aligned = std::fabs(m.b) < 1e-4f && std::fabs(m.c) < 1e-4f;
		if (radius > 0) {
			box.x0 -= radius;
			box.y0 -= radius;
			box.x1 += radius;
			box.y1 += radius;
		}
		w.polys.push_back(std::move(pts));
		break;
	}
	case ShapeKind::Circle: {
		Vec2 s = m.scale();
		w.circle = true;
		w.center = m.apply(offset);
		w.radius = radius * std::max(s.x, s.y);
		box = { w.center.x - w.radius, w.center.y - w.radius, w.center.x + w.radius, w.center.y + w.radius };
		break;
	}
	case ShapeKind::Polygon:
		for (auto &path : paths) {
			std::vector<Vec2> pts;
			for (Vec2 p : path) {
				pts.push_back(m.apply(p + offset));
				grow(box, pts.back());
			}
			for (size_t i = 0; i < pts.size(); i++)
				w.segments.push_back({ pts[i], pts[(i + 1) % pts.size()] });
			w.polys.push_back(std::move(pts));
		}
		break;
	case ShapeKind::Edge:
		if (!paths.empty()) {
			std::vector<Vec2> pts;
			for (Vec2 p : paths[0]) {
				pts.push_back(m.apply(p + offset));
				grow(box, pts.back());
			}
			for (size_t i = 0; i + 1 < pts.size(); i++)
				w.segments.push_back({ pts[i], pts[i + 1] });
			box.x0 -= radius + 0.01f;
			box.y0 -= radius + 0.01f;
			box.x1 += radius + 0.01f;
			box.y1 += radius + 0.01f;
		}
		break;
	case ShapeKind::TileSolids: {
		for (const Rect &r : tile_rects) {
			Vec2 a = m.apply({ r.x0, r.y0 }), b = m.apply({ r.x1, r.y1 });
			std::vector<Vec2> pts = { { std::min(a.x, b.x), std::min(a.y, b.y) }, { std::max(a.x, b.x), std::min(a.y, b.y) },
				{ std::max(a.x, b.x), std::max(a.y, b.y) }, { std::min(a.x, b.x), std::max(a.y, b.y) } };
			grow(box, pts[0]);
			grow(box, pts[2]);
			w.polys.push_back(std::move(pts));
		}
		for (auto &poly : tile_polys) {
			std::vector<Vec2> pts;
			for (Vec2 p : poly) {
				pts.push_back(m.apply(p));
				grow(box, pts.back());
			}
			for (size_t i = 0; i < pts.size(); i++)
				w.segments.push_back({ pts[i], pts[(i + 1) % pts.size()] });
			w.polys.push_back(std::move(pts));
		}
		w.box_axis_aligned = std::fabs(m.b) < 1e-4f && std::fabs(m.c) < 1e-4f;
		break;
	}
	}
	if (box.x0 > box.x1)
		box = { 0, 0, 0, 0 };
	w.aabb = box;
	return w;
}

bool Collider::overlap_point(Vec2 p)
{
	const World &w = world_shape();
	if (!w.aabb.contains(p))
		return false;
	if (w.circle)
		return (p - w.center).sqr() <= w.radius * w.radius;
	if (kind == ShapeKind::Edge)
		return false;
	for (auto &poly : w.polys)
		if (point_in_poly(p, poly))
			return true;
	return false;
}

bool Collider::overlaps_rect(const Rect &r)
{
	const World &w = world_shape();
	if (!w.aabb.overlaps(r))
		return false;
	if (w.circle)
		return rect_circle(r, w.center, w.radius).hit;
	if (kind == ShapeKind::Box && w.box_axis_aligned)
		return true;
	for (auto &poly : w.polys) {
		if (kind == ShapeKind::TileSolids && poly.size() == 4 && w.box_axis_aligned) {
			Rect pr { poly[0].x, poly[0].y, poly[2].x, poly[2].y };
			if (pr.overlaps(r))
				return true;
			continue;
		}
		if (convex(poly)) {
			if (rect_convex(r, poly.data(), poly.size()).hit)
				return true;
		} else if (point_in_poly(r.center(), poly)) {
			return true;
		}
	}
	for (auto &s : w.segments)
		if (segment_hits_rect(s.first, s.second, r))
			return true;
	return false;
}

bool Collider::overlaps(Collider *other)
{
	const World &a = world_shape();
	const World &b = other->world_shape();
	if (!a.aabb.overlaps(b.aabb))
		return false;
	if (a.circle && b.circle)
		return (a.center - b.center).sqr() < (a.radius + b.radius) * (a.radius + b.radius);
	// Boxes and circles against anything: test the simpler side's rect against the other's exact shape.
	if (a.circle)
		return other->overlaps_rect(a.aabb) &&
			(b.circle || kind != ShapeKind::Circle || rect_circle(b.aabb, a.center, a.radius).hit);
	if (kind == ShapeKind::Box && a.box_axis_aligned)
		return other->overlaps_rect(a.aabb);
	if (other->kind == ShapeKind::Box && b.box_axis_aligned)
		return overlaps_rect(b.aabb);
	if (b.circle)
		return overlaps_rect(b.aabb);
	return overlaps_rect(b.aabb) && other->overlaps_rect(a.aabb);
}

void Rigidbody2D::add_force(Vec2 f, bool impulse)
{
	if (body_type != 0)
		return;
	if (impulse)
		velocity += f / std::max(mass, 0.0001f);
	else
		velocity += f / std::max(mass, 0.0001f) * physics::FIXED_DT;
}

// ------------------------------------------------------------------------------------------------- the world

namespace physics {

void reset()
{
	colliders.clear();
	trigger_pairs.clear();
	collision_pairs.clear();
}

void register_collider(Collider *c)
{
	if (c->registered)
		return;
	c->registered = 1;
	colliders.push_back(c);
}

void unregister_collider(Collider *c)
{
	if (!c->registered)
		return;
	c->registered = 0;
	colliders.erase(std::remove(colliders.begin(), colliders.end(), c), colliders.end());
	trigger_pairs.drop_if([c](const PairKey &k) { return k.a == c || k.b == c; });
	collision_pairs.drop_if([c](const PairKey &k) { return k.a == c || k.b == c; });
}

void load_layer_matrix(const std::vector<uint32_t> &rows)
{
	for (int i = 0; i < 32; i++)
		layer_matrix[i] = i < (int)rows.size() ? rows[i] : 0xFFFFFFFFu;
	matrix_loaded = true;
}

bool layers_collide(int a, int b)
{
	if (!matrix_loaded)
		return true;
	return (layer_matrix[a & 31] >> (b & 31)) & 1;
}

int layer_from_name(const std::string &name)
{
	for (int i = 0; i < 32; i++)
		if (name == layer_names[i])
			return i;
	return -1;
}

uint32_t mask_from_names(std::initializer_list<const char *> names)
{
	uint32_t m = 0;
	for (const char *n : names) {
		int l = layer_from_name(n);
		if (l >= 0)
			m |= 1u << l;
	}
	return m;
}

bool queries_hit_triggers() { return true; }

void step(Scene &scene, float dt)
{
	step_counter++;
	double t_step = prof_now();
	if (body_epoch != g_structure_epoch || body_scene != &scene) {
		body_list.clear();
		scene.find_objects(body_list);
		body_epoch = g_structure_epoch;
		body_scene = &scene;
	}
	// Buffers kept from step to step: on the console every heap allocation goes through a lock.
	static std::vector<Rigidbody2D *> bodies;
	bodies = body_list; // a callback may change the scene
	static std::vector<Collider *> mine, live, near, blockers, movers;
	static std::vector<Rect> boxes;
	static std::vector<PairKey> ended, gone;
	live.clear();
	for (Collider *c : colliders)
		if (usable(c)) {
			c->step_body = c->attached_body();
			live.push_back(c);
		}
	// The colliders near the body moving now, in `live` order, and the area they were gathered for.
	Rect near_area { 0, 0, 0, 0 };

	static PairSet touching, now;
	touching.clear();
	for (Rigidbody2D *rb : bodies) {
		if (!rb->enabled || !rb->simulated || rb->body_type == 2)
			continue;
		GameObject *g = rb->go;
		if (rb->body_type == 1) {
			if (rb->has_target) {
				g->set_position(Vec3(rb->target.x, rb->target.y, g->world_z()));
				rb->has_target = false;
			} else if (rb->velocity.sqr() > 0) {
				g->set_position(g->position() + rb->velocity * dt);
			}
			continue;
		}
		if (rb->has_target) {
			g->set_position(Vec3(rb->target.x, rb->target.y, g->world_z()));
			rb->has_target = false;
		}
		rb->velocity.y += GRAVITY * rb->gravity_scale * dt;
		if (rb->drag > 0)
			rb->velocity *= 1.0f / (1.0f + dt * rb->drag);
		if (rb->constraints & 1)
			rb->velocity.x = 0;
		if (rb->constraints & 2)
			rb->velocity.y = 0;
		rb->touching_below = rb->touching_above = rb->touching_side = false;
		Vec2 delta = rb->velocity * dt;
		int sub = (int)std::ceil(std::max(std::fabs(delta.x), std::fabs(delta.y)) / 0.12f);
		sub = std::clamp(sub, 1, 8);
		Vec2 pos = g->position();
		float round = 0;
		Rect start = body_rect(rb, mine, round);
		if (start.x1 <= start.x0) {
			g->set_position(pos + delta);
			continue;
		}
		Vec2 offset_from_pos = { start.x0 - pos.x, start.y0 - pos.y };
		Vec2 size = start.size();
		Rect prev = start;
		// What can block this body: the same tests as before, minus the ones that don't depend on where it is.
		blockers.clear();
		for (Collider *c : live) {
			if (c->is_trigger || c->step_body == rb)
				continue;
			if (!layers_collide(g->layer, c->go->layer))
				continue;
			bool mine_layer = false;
			for (Collider *m : mine)
				if (m->enabled && !m->is_trigger && !layers_collide(m->go->layer, c->go->layer))
					mine_layer = true;
			if (mine_layer)
				continue;
			Rigidbody2D *other_rb = c->step_body;
			if (other_rb && other_rb->body_type == 0)
				continue; // dynamic-dynamic contacts aren't resolved; the game's bodies don't stack
			blockers.push_back(c);
		}
		auto gather = [&](const Rect &body) {
			float m = 1.0f;
			near_area = { body.x0 - m, body.y0 - m, body.x1 + m, body.y1 + m };
			near.clear();
			for (Collider *c : blockers)
				if (c->world_shape().aabb.overlaps(near_area))
					near.push_back(c);
		};
		{
			Rect sweep = start;
			Rect end { start.x0 + delta.x, start.y0 + delta.y, start.x1 + delta.x, start.y1 + delta.y };
			sweep = { std::min(sweep.x0, end.x0), std::min(sweep.y0, end.y0), std::max(sweep.x1, end.x1),
				std::max(sweep.y1, end.y1) };
			gather(sweep);
		}
		for (int s = 0; s < sub; s++) {
			pos += delta / (float)sub;
			for (int iter = 0; iter < 4; iter++) {
				Rect body { pos.x + offset_from_pos.x, pos.y + offset_from_pos.y, pos.x + offset_from_pos.x + size.x,
					pos.y + offset_from_pos.y + size.y };
				Mtv best;
				Collider *best_c = nullptr;
				if (body.x0 < near_area.x0 || body.y0 < near_area.y0 || body.x1 > near_area.x1 || body.y1 > near_area.y1)
					gather(body); // pushed out of the area gathered for
				for (Collider *c : near) {
					const Collider::World &w = c->world_shape();
					if (!w.aabb.overlaps(body))
						continue;
					auto consider = [&](Mtv m) {
						if (!m.hit)
							return;
						if (c->one_way()) {
							Vec2 up = c->one_way_up();
							if (m.normal.dot(up) < 0.7f || rb->velocity.dot(up) > 0.01f)
								return;
							// Only from above: the body's bottom was over the surface last step.
							float surface = 0;
							if (!w.polys.empty()) {
								float hi = -FLT_MAX;
								for (auto &poly : w.polys)
									for (Vec2 p : poly)
										hi = std::max(hi, p.dot(up));
								surface = hi;
							} else {
								float hi = -FLT_MAX;
								for (auto &sg : w.segments)
									hi = std::max({ hi, sg.first.dot(up), sg.second.dot(up) });
								surface = hi;
							}
							float prev_bottom = std::min({ Vec2(prev.x0, prev.y0).dot(up), Vec2(prev.x1, prev.y0).dot(up) });
							if (prev_bottom < surface - 0.06f)
								return;
						}
						if (m.depth > best.depth) {
							best = m;
							best_c = c;
						}
					};
					if (w.circle) {
						consider(rect_circle(body, w.center, w.radius));
						continue;
					}
					if (c->kind == ShapeKind::Edge) {
						for (auto &sg : w.segments) {
							Vec2 pts[2] = { sg.first, sg.second };
							consider(rect_convex(body, pts, 2));
						}
						continue;
					}
					for (auto &poly : w.polys) {
						if (poly.size() == 4 && w.box_axis_aligned &&
							(c->kind == ShapeKind::TileSolids || c->kind == ShapeKind::Box)) {
							Rect r { std::min(poly[0].x, poly[2].x), std::min(poly[0].y, poly[2].y),
								std::max(poly[0].x, poly[2].x), std::max(poly[0].y, poly[2].y) };
							consider(rect_rect_round(body, r, round));
						} else if (convex(poly)) {
							consider(rect_convex_round(body, poly.data(), poly.size(), round));
						} else {
							for (size_t i = 0; i < poly.size(); i++) {
								Vec2 pts[2] = { poly[i], poly[(i + 1) % poly.size()] };
								consider(rect_convex(body, pts, 2));
							}
						}
					}
				}
				if (!best.hit || !best_c)
					break;
				// Push out, and stop the velocity going into the surface. Near-flat floors push straight up so
				// the body doesn't slide down slopes it stands on.
				Vec2 push = best.normal * (best.depth + 0.001f);
				if (!best.round && best.normal.y > 0.5f && best.normal.y < 0.999f && std::fabs(rb->velocity.x) < 0.05f)
					push = { 0, (best.depth + 0.001f) / best.normal.y };
				pos += push;
				float vn = rb->velocity.dot(best.normal);
				if (vn < 0)
					rb->velocity -= best.normal * vn;
				if (best.normal.y > 0.5f)
					rb->touching_below = true;
				else if (best.normal.y < -0.5f)
					rb->touching_above = true;
				else
					rb->touching_side = true;
				for (Collider *m : mine)
					if (m->enabled && !m->is_trigger && m->attached_body() == rb)
						touching.insert({ m, best_c });
			}
			prev = { pos.x + offset_from_pos.x, pos.y + offset_from_pos.y, pos.x + offset_from_pos.x + size.x,
				pos.y + offset_from_pos.y + size.y };
		}
		g->set_position(Vec3(pos.x, pos.y, g->world_z()));
	}

	double t_bodies = prof_now();
	prof[0] += t_bodies - t_step;
	// Collision callbacks for the contacts above.
	touching.finish();
	for (auto &p : touching) {
		if (!usable(p.a) || !usable(p.b))
			continue;
		bool was = collision_pairs.count(p) != 0;
		send_pair(p.a, p.b, was ? 4 : 3, {});
		if (usable(p.a) && usable(p.b))
			send_pair(p.b, p.a, was ? 4 : 3, {});
	}
	ended.clear();
	for (auto &p : collision_pairs)
		if (!touching.count(p))
			ended.push_back(p);
	for (auto &p : ended)
		if (usable(p.a) && usable(p.b)) {
			send_pair(p.a, p.b, 5, {});
			send_pair(p.b, p.a, 5, {});
		}
	touching.drop_if([](const PairKey &k) { return !k.a->registered || !k.b->registered; });
	collision_pairs.v.swap(touching.v);

	// Triggers: pairs where one side is a trigger and either has a rigidbody.
	now.clear();
	live.clear();
	for (Collider *c : colliders)
		if (usable(c)) {
			c->step_body = c->attached_body();
			live.push_back(c);
		}
	movers.clear();
	boxes.resize(live.size());
	for (size_t i = 0; i < live.size(); i++) {
		boxes[i] = live[i]->aabb();
		if (live[i]->step_body)
			movers.push_back(live[i]);
	}
	for (Collider *a : movers) {
		const Rect ra = a->aabb();
		for (size_t bi = 0; bi < live.size(); bi++) {
			Collider *b = live[bi];
			if (!ra.overlaps(boxes[bi]))
				continue; // first: it rules out nearly every pair
			if (a == b || (!a->is_trigger && !b->is_trigger))
				continue;
			if (b->step_body && b < a)
				continue; // the pair is checked from b's side (every collider with a body is a mover)
			if (a->step_body && a->step_body == b->step_body)
				continue;
			if (!layers_collide(a->go->layer, b->go->layer))
				continue;
			if (!a->overlaps(b))
				continue;
			PairKey k = a < b ? PairKey { a, b } : PairKey { b, a };
			now.insert(k);
		}
	}
	now.finish();
	for (auto &p : now) {
		bool was = trigger_pairs.count(p) != 0;
		if (!usable(p.a) || !usable(p.b))
			continue;
		send_pair(p.a, p.b, was ? 1 : 0, {});
		if (usable(p.a) && usable(p.b))
			send_pair(p.b, p.a, was ? 1 : 0, {});
	}
	prof[1] += prof_now() - t_bodies;
	gone.clear();
	for (auto &p : trigger_pairs)
		if (!now.count(p))
			gone.push_back(p);
	// A callback above may have disabled or destroyed a collider; unregister_collider already dropped its pairs
	// from trigger_pairs, so they must not come back through `now`.
	now.drop_if([](const PairKey &k) { return !k.a->registered || !k.b->registered; });
	trigger_pairs.v.swap(now.v);
	for (auto &p : gone) {
		if (p.a->registered && p.b->registered && p.a->go && p.b->go) {
			send_pair(p.a, p.b, 2, {});
			send_pair(p.b, p.a, 2, {});
		}
	}
}

Collider *overlap_area(Vec2 a, Vec2 b, uint32_t mask, const Collider *ignore)
{
	QueryTimer timer;
	Rect r { std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y) };
	for (Collider *c : colliders) {
		if (c == ignore || !usable(c) || !layer_in(mask, c->go->layer))
			continue;
		if (c->overlaps_rect(r))
			return c;
	}
	return nullptr;
}

void overlap_area_all(Vec2 a, Vec2 b, uint32_t mask, std::vector<Collider *> &out)
{
	QueryTimer timer;
	Rect r { std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y) };
	for (Collider *c : colliders)
		if (usable(c) && layer_in(mask, c->go->layer) && c->overlaps_rect(r))
			out.push_back(c);
}

Collider *overlap_circle(Vec2 center, float r, uint32_t mask, const Collider *ignore)
{
	QueryTimer timer;
	Rect box { center.x - r, center.y - r, center.x + r, center.y + r };
	for (Collider *c : colliders) {
		if (c == ignore || !usable(c) || !layer_in(mask, c->go->layer))
			continue;
		const Collider::World &w = c->world_shape();
		if (!w.aabb.overlaps(box))
			continue;
		if (w.circle) {
			if ((w.center - center).sqr() < (w.radius + r) * (w.radius + r))
				return c;
			continue;
		}
		if (c->overlap_point(center))
			return c;
		for (auto &poly : w.polys)
			for (size_t i = 0; i < poly.size(); i++) {
				Vec2 p = poly[i], q = poly[(i + 1) % poly.size()];
				Vec2 e = q - p;
				float t = e.sqr() > 0 ? clamp01((center - p).dot(e) / e.sqr()) : 0;
				if ((p + e * t - center).sqr() < r * r)
					return c;
			}
		for (auto &s : w.segments) {
			Vec2 e = s.second - s.first;
			float t = e.sqr() > 0 ? clamp01((center - s.first).dot(e) / e.sqr()) : 0;
			if ((s.first + e * t - center).sqr() < r * r)
				return c;
		}
	}
	return nullptr;
}

void overlap_circle_all(Vec2 center, float r, uint32_t mask, std::vector<Collider *> &out)
{
	QueryTimer timer;
	for (Collider *c : colliders) {
		if (!usable(c) || !layer_in(mask, c->go->layer))
			continue;
		Rect box { center.x - r, center.y - r, center.x + r, center.y + r };
		if (!c->aabb().overlaps(box))
			continue;
		if (overlap_circle(center, r, 1u << c->go->layer, nullptr) == c || c->overlaps_rect(box))
			out.push_back(c);
	}
}

Collider *overlap_point(Vec2 p, uint32_t mask)
{
	QueryTimer timer;
	for (Collider *c : colliders)
		if (usable(c) && layer_in(mask, c->go->layer) && c->overlap_point(p))
			return c;
	return nullptr;
}

void raycast_all(Vec2 origin, Vec2 direction, float distance, uint32_t mask, std::vector<RaycastHit> &out)
{
	QueryTimer timer;
	Vec2 d = direction.normalized();
	if (d.sqr() == 0)
		return;
	Vec2 end = origin + d * distance;
	Rect ray { std::min(origin.x, end.x), std::min(origin.y, end.y), std::max(origin.x, end.x),
		std::max(origin.y, end.y) };
	for (Collider *c : colliders) {
		if (!usable(c) || !layer_in(mask, c->go->layer))
			continue;
		const Collider::World &w = c->world_shape();
		if (!w.aabb.overlaps({ ray.x0 - 0.01f, ray.y0 - 0.01f, ray.x1 + 0.01f, ray.y1 + 0.01f }))
			continue;
		float best = FLT_MAX;
		Vec2 bn;
		float t;
		Vec2 n;
		if (w.circle) {
			if (ray_circle(origin, d, distance, w.center, w.radius, t, n) && t < best) {
				best = t;
				bn = n;
			}
		}
		for (auto &poly : w.polys) {
			if (poly.size() == 4 && w.box_axis_aligned) {
				Rect r { std::min(poly[0].x, poly[2].x), std::min(poly[0].y, poly[2].y),
					std::max(poly[0].x, poly[2].x), std::max(poly[0].y, poly[2].y) };
				if (ray_rect(origin, d, distance, r, t, n) && t < best) {
					best = t;
					bn = n;
				}
				continue;
			}
			if (point_in_poly(origin, poly) && c->kind != ShapeKind::Edge) {
				best = 0;
				bn = -d;
				continue;
			}
			for (size_t i = 0; i < poly.size(); i++)
				if (ray_segment(origin, d, distance, poly[i], poly[(i + 1) % poly.size()], t, n) && t < best) {
					best = t;
					bn = n;
				}
		}
		for (auto &s : w.segments)
			if (ray_segment(origin, d, distance, s.first, s.second, t, n) && t < best) {
				best = t;
				bn = n;
			}
		if (best <= distance) {
			RaycastHit h;
			h.collider = c;
			h.distance = best;
			h.point = origin + d * best;
			h.normal = bn;
			h.fraction = distance > 0 ? best / distance : 0;
			out.push_back(h);
		}
	}
	std::sort(out.begin(), out.end(), [](const RaycastHit &a, const RaycastHit &b) { return a.distance < b.distance; });
}

void print_profile(long frames)
{
	if (frames > 0)
		log("physics profile: ms per frame: bodies %.3f, triggers %.3f, queries %.3f (%.1f queries a frame)",
			prof[0] * 1000 / frames, prof[1] * 1000 / frames, prof[2] * 1000 / frames, (double)query_calls / frames);
}

RaycastHit raycast(Vec2 origin, Vec2 direction, float distance, uint32_t mask, bool)
{
	static std::vector<RaycastHit> hits; // kept: no allocation per ray
	hits.clear();
	raycast_all(origin, direction, distance, mask, hits);
	return hits.empty() ? RaycastHit() : hits[0];
}

} // namespace physics

} // namespace mq
