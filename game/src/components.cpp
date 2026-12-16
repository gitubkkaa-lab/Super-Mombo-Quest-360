#include "components.h"

#include <algorithm>
#include <cfloat>
#include <unordered_map>

#include "behaviour.h"
#include "physics.h"
#include "platform.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- registry

static std::unordered_map<std::string, BehaviourFactory> &registry()
{
	static std::unordered_map<std::string, BehaviourFactory> r;
	return r;
}

void register_behaviour(const char *name, BehaviourFactory factory) { registry()[name] = factory; }

// The Script Execution Order settings, by class name (tools/convert_scene.py writes data/exec_order.json).
static int execution_order(const std::string &type)
{
	static std::unordered_map<std::string, int> order;
	static bool loaded = false;
	if (!loaded) {
		loaded = true;
		std::vector<uint8_t> bytes;
		if (platform::read_file("exec_order.json", bytes)) {
			Json j = Json::parse((const char *)bytes.data(), bytes.size());
			for (const auto &kv : j.items())
				order[kv.first] = kv.second.i();
		}
	}
	auto it = order.find(type);
	return it == order.end() ? 0 : it->second;
}

std::unique_ptr<Component> create_behaviour(const std::string &name)
{
	auto it = registry().find(name);
	return it == registry().end() ? nullptr : it->second();
}

// ------------------------------------------------------------------------------------------------- helpers

Color json_color(const Json &c, Color fallback)
{
	if (!c.is_array() || c.size() < 3)
		return fallback;
	return { c[(size_t)0].f(), c[1].f(), c[2].f(), c.size() > 3 ? c[3].f(1) : 1.0f };
}

Vec2 json_vec2(const Json &v, Vec2 fallback)
{
	if (!v.is_array() || v.size() < 2)
		return fallback;
	return { v[(size_t)0].f(), v[1].f() };
}

Material load_material(const Json &m, const LoadMap &map)
{
	Material mat;
	if (!m.is_object())
		return mat;
	if (m["name"].is_string())
		mat.name = m["name"].str();
	if (m["shader"].is_string())
		mat.shader = m["shader"].str();
	mat.additive = m["additive"].b();
	mat.color = json_color(m["color"]);
	mat.texture = map.texture(m["tex"].i(-1));
	return mat;
}

static void renderer_common(Renderer *r, const Json &c, const LoadMap &map)
{
	r->enabled = c["enabled"].b(true);
	r->order = c["order"].i();
	r->sorting_layer = c["slayer"].i();
	r->material = load_material(c["mat"], map);
}

static void collider_common(Collider *col, const Json &c)
{
	col->enabled = c["enabled"].b(true);
	col->is_trigger = c["trigger"].b();
	col->offset = json_vec2(c["offset"]);
	col->used_by_effector = c["effector"].b();
	if (c["mat"].is_string())
		col->material = c["mat"].str();
}

// ------------------------------------------------------------------------------------------------- make_component

std::unique_ptr<Component> make_component(const Json &c, Scene &scene, GameObject *go, const LoadMap &map)
{
	const std::string &type = c["type"].str();
	std::unique_ptr<Component> out;
	if (type == "SpriteRenderer") {
		auto r = std::make_unique<SpriteRenderer>();
		renderer_common(r.get(), c, map);
		r->sprite = map.sprite(c["sprite"].i(-1));
		r->color = json_color(c["color"]);
		r->flip_x = c["flipX"].b();
		r->flip_y = c["flipY"].b();
		r->draw_mode = c["draw"].i();
		r->tile_mode = c["tile"].i();
		r->adaptive_threshold = c["thr"].f(0.5f);
		r->size = json_vec2(c["size"], { 1, 1 });
		r->mask_interaction = c["mask"].i();
		out = std::move(r);
	} else if (type == "SpriteMask") {
		auto r = std::make_unique<SpriteMask>();
		renderer_common(r.get(), c, map);
		r->sprite = map.sprite(c["sprite"].i(-1));
		out = std::move(r);
	} else if (type == "BoxCollider2D" || type == "CapsuleCollider2D") {
		auto col = std::make_unique<Collider>();
		collider_common(col.get(), c);
		col->kind = ShapeKind::Box;
		col->size = json_vec2(c["size"], { 1, 1 });
		col->radius = type == "BoxCollider2D" ? c["radius"].f() : 0;
		out = std::move(col);
	} else if (type == "CircleCollider2D") {
		auto col = std::make_unique<Collider>();
		collider_common(col.get(), c);
		col->kind = ShapeKind::Circle;
		col->radius = c["radius"].f(0.5f);
		out = std::move(col);
	} else if (type == "PolygonCollider2D" || type == "EdgeCollider2D") {
		auto col = std::make_unique<Collider>();
		collider_common(col.get(), c);
		if (type == "PolygonCollider2D") {
			col->kind = ShapeKind::Polygon;
			for (const Json &path : c["paths"].elements()) {
				std::vector<Vec2> pts;
				for (const Json &p : path.elements())
					pts.push_back(json_vec2(p));
				col->paths.push_back(std::move(pts));
			}
		} else {
			col->kind = ShapeKind::Edge;
			col->radius = c["radius"].f();
			std::vector<Vec2> pts;
			for (const Json &p : c["points"].elements())
				pts.push_back(json_vec2(p));
			col->paths.push_back(std::move(pts));
		}
		out = std::move(col);
	} else if (type == "Rigidbody2D") {
		auto rb = std::make_unique<Rigidbody2D>();
		rb->body_type = c["body"].i();
		rb->simulated = c["sim"].b(true);
		rb->mass = c["mass"].f(1);
		rb->drag = c["drag"].f();
		rb->gravity_scale = c["gravity"].f(1);
		rb->constraints = c["constraints"].i();
		out = std::move(rb);
	} else if (type == "Camera") {
		auto cam = std::make_unique<Camera>();
		cam->enabled = c["enabled"].b(true);
		cam->ortho_size = c["size"].f(5);
		cam->background = json_color(c["bg"], { 0, 0, 0, 1 });
		cam->clear_flags = c["clear"].i(1);
		cam->depth = c["depth"].f();
		out = std::move(cam);
	} else if (type == "Animator") {
		auto a = std::make_unique<Animator>();
		a->enabled = c["enabled"].b(true);
		a->controller = map.controller(c["ctrl"].i(-1));
		a->update_mode = c["update"].i();
		out = std::move(a);
	} else if (type == "TrailRenderer") {
		auto t = std::make_unique<TrailRenderer>();
		renderer_common(t.get(), c, map);
		t->time = c["time"].f(0.2f);
		t->width = c["width"].f(0.1f);
		t->c0 = json_color(c["c0"]);
		t->c1 = json_color(c["c1"]);
		out = std::move(t);
	} else if (type == "ParticleSystem") {
		auto p = std::make_unique<ParticleSystem>();
		const Json &r = c["raw"];
		auto &s = p->settings;
		auto mm = [](const Json &v, float out[2], float d) {
			out[0] = v.is_array() ? v[(size_t)0].f(d) : d;
			out[1] = v.is_array() ? v[1].f(d) : d;
		};
		s.duration = r["duration"].f(5);
		s.loop = r["loop"].b(true);
		s.prewarm = r["prewarm"].b();
		s.play_on_awake = r["play"].b(true);
		s.world_space = !r["local"].b();
		mm(r["life"], s.life, 5);
		mm(r["speed"], s.speed, 5);
		mm(r["size"], s.size, 1);
		mm(r["rot"], s.rot, 0);
		mm(r["gravity"], s.gravity, 0);
		mm(r["rate"], s.rate, 0);
		s.color = json_color(r["color"]);
		s.max = r["max"].i(1000);
		for (const Json &b : r["bursts"].elements())
			s.bursts.push_back({ b[(size_t)0].f(), b[1].f() });
		s.shape = r["shape"].i(-1);
		s.radius = r["radius"].f(1);
		s.angle = r["angle"].f(25);
		if (r["box"].is_array())
			s.box = { r["box"][(size_t)0].f(1), r["box"][1].f(1), r["box"][2].f(1) };
		for (const Json &f : r["fade"].elements())
			s.fade.push_back(json_color(f));
		s.size_over_life = r["sizeOverLife"].b();
		for (const Json &sp : r["sprites"].elements())
			s.sprites.push_back(map.sprite(sp.i(-1)));
		if (r["vel"].is_array()) {
			s.has_vel = true;
			mm(r["vel"][(size_t)0], s.vel_x, 0);
			mm(r["vel"][1], s.vel_y, 0);
		}
		out = std::move(p);
	} else if (type == "ParticleSystemRenderer") {
		if (auto *p = go->get<ParticleSystem>()) {
			renderer_common(p, c, map);
			p->enabled = true;
			p->render_mode = c["mode"].i();
		}
		return nullptr;
	} else if (type == "Canvas") {
		auto cv = std::make_unique<Canvas>();
		cv->enabled = c["enabled"].b(true);
		cv->render_mode = c["mode"].i();
		cv->sort_order = c["order"].i();
		cv->override_sorting = c["override"].b();
		out = std::move(cv);
	} else if (type == "CanvasScaler") {
		if (auto *cv = go->get<Canvas>()) {
			const Json &f = c["f"];
			cv->scale_mode = f["m_UiScaleMode"].i();
			cv->scale_factor = f["m_ScaleFactor"].f(1);
			const Json &ref = f["m_ReferenceResolution"];
			if (ref.is_object())
				cv->reference = { ref["x"].f(800), ref["y"].f(600) };
			cv->match = f["m_MatchWidthOrHeight"].f();
			cv->ref_ppu = f["m_ReferencePixelsPerUnit"].f(100);
		}
		auto sc = std::make_unique<Script>();
		out = std::move(sc);
	} else if (type == "CanvasGroup") {
		auto g = std::make_unique<CanvasGroup>();
		g->alpha = c["f"]["m_Alpha"].f(1);
		g->interactable = c["f"]["m_Interactable"].b(true);
		out = std::move(g);
	} else if (type == "PlatformEffector2D") {
		auto e = std::make_unique<PlatformEffector2D>();
		e->one_way = c["oneWay"].b(true);
		e->surface_arc = c["arc"].f(180);
		e->rotational_offset = c["rot"].f();
		out = std::move(e);
	} else if (type == "AreaEffector2D") {
		auto e = std::make_unique<AreaEffector2D>();
		e->angle = c["angle"].f();
		e->magnitude = c["mag"].f();
		out = std::move(e);
	} else if (type == "STETilemap") {
		auto t = std::make_unique<Tilemap>();
		t->enabled = c["enabled"].b(true);
		t->order = c["order"].i();
		t->sorting_layer = c["slayer"].i();
		t->material = load_material(c["mat"], map);
		t->texture = map.texture(c["tex"].i(-1));
		t->cell = json_vec2(c["cell"], { 1, 1 });
		t->tint = json_color(c["tint"]);
		t->is_trigger = c["trigger"].b();
		t->parallax = json_vec2(c["parallax"], { 1, 1 });
		t->visible = c["visible"].b(true);
		if (c["pmat"].is_string())
			t->physics_material = c["pmat"].str();
		Rect b { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
		for (const Json &q : c["quads"].elements()) {
			Tilemap::Quad quad;
			quad.p0 = { q[(size_t)0].f(), q[1].f() };
			quad.p1 = { q[2].f(), q[3].f() };
			for (int k = 0; k < 8; k++)
				quad.uv[k] = q[(size_t)(4 + k)].f();
			if (q.size() > 12) {
				quad.anim = q[12].i(-1);
				quad.flags = (uint32_t)(int64_t)q[13].num();
				quad.sub = q[14].i(-1);
			}
			b.x0 = std::min(b.x0, quad.p0.x);
			b.y0 = std::min(b.y0, quad.p0.y);
			b.x1 = std::max(b.x1, quad.p1.x);
			b.y1 = std::max(b.y1, quad.p1.y);
			t->quads.push_back(quad);
		}
		t->local_bounds = b.x0 <= b.x1 ? b : Rect {};
		for (const Json &a : c["anims"].elements()) {
			Tilemap::Anim an;
			an.fps = a["fps"].f(4);
			an.delay = a["delay"].f();
			an.loop_delay = a["loopDelay"].i();
			for (const Json &fr : a["frames"].elements())
				an.frames.push_back({ fr[(size_t)0].f(), fr[1].f(), fr[(size_t)0].f() + fr[2].f(), fr[1].f() + fr[3].f() });
			t->anims.push_back(std::move(an));
		}
		for (const Json &r : c["solids"].elements())
			t->solids.push_back({ r[(size_t)0].f(), r[1].f(), r[2].f(), r[3].f() });
		for (const Json &p : c["polys"].elements()) {
			std::vector<Vec2> pts;
			for (const Json &v : p.elements())
				pts.push_back(json_vec2(v));
			t->polygons.push_back(std::move(pts));
		}
		if (c["colliderType"].i() == 1 && (!t->solids.empty() || !t->polygons.empty())) {
			auto col = std::make_unique<Collider>();
			col->kind = ShapeKind::TileSolids;
			col->is_trigger = t->is_trigger;
			col->tile_rects = t->solids;
			col->tile_polys = t->polygons;
			col->material = t->physics_material;
			col->type = "TilemapCollider";
			col->go = go;
			go->components.push_back(std::move(col));
		}
		out = std::move(t);
	} else if (type == "Image" || type == "RawImage") {
		auto img = std::make_unique<Image>();
		img->sprite = map.sprite(c["sprite"].i(-1));
		img->color = json_color(c["color"]);
		img->image_type = c["imgType"].i();
		img->ppu_multiplier = c["ppum"].f(1);
		const Json &fill = c["fill"];
		if (fill.is_array()) {
			img->fill_method = fill[(size_t)0].i();
			img->fill_amount = fill[1].f(1);
			img->fill_origin = fill[2].i();
			img->fill_clockwise = fill[3].b(true);
		}
		img->preserve_aspect = c["aspect"].b();
		img->raycast = c["raycast"].b(true);
		img->material = load_material(c["mat"], map);
		if (type == "RawImage")
			img->raw_texture = map.texture(c["tex"].i(-1));
		out = std::move(img);
	} else if (type == "TextMeshProUGUI" || type == "TextMeshPro" || type == "Text") {
		auto t = std::make_unique<Text>();
		t->text = c["text"].is_string() ? c["text"].str() : "";
		t->color = json_color(c["color"]);
		t->size = c["size"].f(36);
		int align = c["align"].i(2);
		if (align >= 256) {
			t->align = align & 0xFF;
			t->valign = align & 0xFF00;
		} else {
			t->align = align;
			t->valign = c["valign"].i(512);
		}
		t->font = map.font(c["font"].i(-1));
		t->auto_size = c["auto"].b();
		t->min_size = c["minSize"].f(18);
		t->max_size = c["maxSize"].f(72);
		t->wrap = c["wrap"].b(true);
		if (c["spacing"].is_array()) {
			t->char_spacing = c["spacing"][(size_t)0].f();
			t->line_spacing = c["spacing"][1].f();
		}
		t->order = c["order"].i();
		t->style = c["style"].i();
		t->world = type == "TextMeshPro";
		out = std::move(t);
	} else if (type == "Button") {
		auto b = std::make_unique<Button>();
		b->on_click = &c["f"]["m_OnClick"];
		b->interactable = c["f"]["m_Interactable"].b(true);
		out = std::move(b);
	} else {
		out = create_behaviour(type);
		if (!out)
			out = std::make_unique<Script>();
	}
	if (!out)
		return nullptr;
	out->type = type;
	if (c.has("enabled") && !dynamic_cast<Renderer *>(out.get()) && !dynamic_cast<Collider *>(out.get()))
		out->enabled = c["enabled"].b(true);
	out->file_id = (uint32_t)(int64_t)c["fid"].num();
	out->data = &c;
	out->sprite_base = map.sprites;
	out->font_base = map.fonts;
	out->exec_order = execution_order(type);
	out->go = go;
	(void)scene;
	return out;
}

// ------------------------------------------------------------------------------------------------- bounds

Rect SpriteRenderer::bounds() const
{
	const Scene &sc = *go->scene;
	if (sprite < 0 || sprite >= (int)sc.sprites.size())
		return {};
	const Sprite &s = sc.sprites[sprite];
	Vec2 lo = (s.draw_offset - s.pivot) / s.ppu, hi = (s.draw_offset + s.draw_size - s.pivot) / s.ppu;
	if (draw_mode != 0) {
		lo = { -size.x * s.pivot.x / s.rect_size.x, -size.y * s.pivot.y / s.rect_size.y };
		hi = lo + size;
	}
	const Affine &w = go->world();
	Vec2 pts[4] = { w.apply(lo), w.apply({ hi.x, lo.y }), w.apply(hi), w.apply({ lo.x, hi.y }) };
	Rect r { FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX };
	for (Vec2 p : pts) {
		r.x0 = std::min(r.x0, p.x);
		r.y0 = std::min(r.y0, p.y);
		r.x1 = std::max(r.x1, p.x);
		r.y1 = std::max(r.y1, p.y);
	}
	return r;
}

Rect Tilemap::bounds() const
{
	const Affine &w = go->world();
	Vec2 a = w.apply({ local_bounds.x0, local_bounds.y0 }), b = w.apply({ local_bounds.x1, local_bounds.y1 });
	return { std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y) };
}

// ------------------------------------------------------------------------------------------------- camera

Affine Camera::world_to_screen() const
{
	float W = (float)platform::screen_width(), H = (float)platform::screen_height();
	float ppu = H / (2 * std::max(ortho_size, 0.001f));
	Vec2 c = go->position();
	return { ppu, 0, 0, -ppu, W * 0.5f - c.x * ppu, H * 0.5f + c.y * ppu };
}

Rect Camera::view_rect() const
{
	float W = (float)platform::screen_width(), H = (float)platform::screen_height();
	float hh = ortho_size, hw = ortho_size * W / H;
	Vec2 c = go->position();
	return { c.x - hw, c.y - hh, c.x + hw, c.y + hh };
}

Camera *Camera::main()
{
	Scene *s = current_scene();
	if (!s)
		return nullptr;
	Camera *first = nullptr;
	for (auto &o : s->objects) {
		if (o->destroyed || !o->active_in_hierarchy())
			continue;
		if (auto *c = o->get<Camera>()) {
			if (!c->enabled)
				continue;
			if (o->tag == "MainCamera")
				return c;
			if (!first)
				first = c;
		}
	}
	return first;
}

// ------------------------------------------------------------------------------------------------- UI

float Canvas::screen_scale() const
{
	float W = (float)platform::screen_width(), H = (float)platform::screen_height();
	if (scale_mode == 1 && reference.x > 0 && reference.y > 0) {
		float lw = std::log2(W / reference.x), lh = std::log2(H / reference.y);
		return std::pow(2.0f, lerpf(lw, lh, match));
	}
	return scale_factor > 0 ? scale_factor : 1;
}

Canvas *canvas_of(const GameObject *g)
{
	Canvas *found = nullptr;
	for (const GameObject *p = g; p; p = p->parent)
		if (auto *c = p->get<Canvas>())
			found = c; // the root canvas decides the space
	return found;
}

static Rect parent_rect(const GameObject *g)
{
	if (!g->parent || !g->parent->is_rect)
		return {};
	return rect_of(g->parent);
}

Rect rect_of(const GameObject *g)
{
	if (!g->is_rect)
		return {};
	const RectData &r = g->rect;
	Vec2 size = r.size;
	bool root_canvas = g->get<Canvas>() && (!g->parent || !canvas_of(g->parent));
	if (root_canvas) {
		Canvas *cv = g->get<Canvas>();
		if (cv->render_mode != 2) {
			float s = cv->screen_scale();
			size = { platform::screen_width() / s, platform::screen_height() / s };
		}
	} else if (g->parent && g->parent->is_rect) {
		Rect pr = parent_rect(g);
		Vec2 ps = pr.size();
		size = { (r.anchor_max.x - r.anchor_min.x) * ps.x + r.size.x, (r.anchor_max.y - r.anchor_min.y) * ps.y + r.size.y };
	}
	return { -size.x * r.pivot.x, -size.y * r.pivot.y, size.x * (1 - r.pivot.x), size.y * (1 - r.pivot.y) };
}

Affine ui_transform(const GameObject *g)
{
	bool root_canvas = g->get<Canvas>() && (!g->parent || !canvas_of(g->parent));
	if (root_canvas || !g->parent || !g->parent->is_rect) {
		Canvas *cv = g->get<Canvas>();
		if (cv && cv->render_mode != 2) {
			// The screen, bottom-left at 0: the canvas's pivot sits at its rect's pivot point.
			Rect r = rect_of(g);
			float s = cv->screen_scale();
			return { s, 0, 0, s, -r.x0 * s, -r.y0 * s };
		}
		// A rect under a plain transform was placed at its anchored position when the scene loaded.
		return g->world();
	}
	const RectData &r = g->rect;
	Rect pr = rect_of(g->parent);
	Vec2 ps = pr.size();
	// Anchors, in the parent's pivot-relative units.
	Vec2 amin { pr.x0 + r.anchor_min.x * ps.x, pr.y0 + r.anchor_min.y * ps.y };
	Vec2 amax { pr.x0 + r.anchor_max.x * ps.x, pr.y0 + r.anchor_max.y * ps.y };
	Vec2 anchor_ref { lerpf(amin.x, amax.x, r.pivot.x), lerpf(amin.y, amax.y, r.pivot.y) };
	Vec2 pos = anchor_ref + r.anchored;
	float cs = std::cos(g->local_rot * DEG2RAD), sn = std::sin(g->local_rot * DEG2RAD);
	float mx = g->mirror_y ? -1.0f : 1.0f, my = g->mirror_x ? -1.0f : 1.0f;
	Affine local { mx * cs * g->local_scale.x, my * sn * g->local_scale.x, mx * -sn * g->local_scale.y,
		my * cs * g->local_scale.y, pos.x, pos.y };
	return ui_transform(g->parent) * local;
}

// ------------------------------------------------------------------------------------------------- trails

void TrailRenderer::late_update(float dt)
{
	(void)dt;
	float now = g_time.time;
	while (!points.empty() && now - points.front().t > time)
		points.erase(points.begin());
	if (!emitting)
		return;
	Vec2 p = go->position();
	if (points.empty() || (points.back().p - p).sqr() > 0.0004f)
		points.push_back({ p, now });
	else
		points.back().t = now;
	if (points.size() > 128)
		points.erase(points.begin());
}

// ------------------------------------------------------------------------------------------------- particles

void ParticleSystem::awake()
{
	if (settings.play_on_awake)
		play();
}

void ParticleSystem::play()
{
	playing = true;
	time = 0;
	emit_accum = 0;
	next_burst = 0;
	if (settings.prewarm && settings.loop) {
		for (float t = 0; t < settings.duration; t += 0.05f)
			update(0.05f);
	}
}

void ParticleSystem::stop(bool clear)
{
	playing = false;
	if (clear)
		particles.clear();
}

void ParticleSystem::emit(int count)
{
	auto &s = settings;
	Vec2 origin = s.world_space ? go->position() : Vec2();
	for (int i = 0; i < count && (int)particles.size() < s.max; i++) {
		Particle p;
		Vec2 dir { 0, 1 };
		Vec2 off;
		switch (s.shape) {
		case 0: case 1: // sphere, hemisphere
		case 10: { // circle
			float a = random_range(0, 2 * PI);
			dir = { std::cos(a), std::sin(a) };
			off = dir * (s.radius * std::sqrt(random01()));
			break;
		}
		case 4: { // cone: spreads around +y... in Unity's cone the axis is +z, which faces the camera in 2D
			float a = random_range(-s.angle, s.angle) * DEG2RAD;
			dir = { std::sin(a), std::cos(a) };
			off = { random_range(-s.radius, s.radius), 0 };
			break;
		}
		case 5: { // box
			off = { random_range(-0.5f, 0.5f) * s.box.x, random_range(-0.5f, 0.5f) * s.box.y };
			float a = random_range(0, 2 * PI);
			dir = { std::cos(a), std::sin(a) };
			break;
		}
		default: {
			float a = random_range(0, 2 * PI);
			dir = { std::cos(a), std::sin(a) };
			break;
		}
		}
		if (s.world_space)
			off = go->world().apply_dir(off);
		p.pos = origin + off;
		p.vel = dir * random_range(s.speed[0], s.speed[1]);
		if (s.has_vel)
			p.vel += Vec2(random_range(s.vel_x[0], s.vel_x[1]), random_range(s.vel_y[0], s.vel_y[1]));
		p.max_life = p.life = std::max(0.01f, random_range(s.life[0], s.life[1]));
		p.size = random_range(s.size[0], s.size[1]);
		p.rot = random_range(s.rot[0], s.rot[1]);
		p.color = s.color;
		p.sprite = s.sprites.empty() ? default_sprite : s.sprites[random_range_int(0, (int)s.sprites.size())];
		particles.push_back(p);
	}
}

void ParticleSystem::update(float dt)
{
	auto &s = settings;
	for (auto &p : particles) {
		p.life -= dt;
		p.vel.y += physics::GRAVITY * random_range(s.gravity[0], s.gravity[1]) * dt;
		p.pos += p.vel * dt;
	}
	particles.erase(std::remove_if(particles.begin(), particles.end(), [](const Particle &p) { return p.life <= 0; }),
		particles.end());
	if (!playing)
		return;
	float prev = time;
	time += dt;
	float rate = random_range(s.rate[0], s.rate[1]);
	emit_accum += rate * dt;
	int n = (int)emit_accum;
	emit_accum -= n;
	if (n > 0)
		emit(n);
	while (next_burst < s.bursts.size() && s.bursts[next_burst].first <= time) {
		if (s.bursts[next_burst].first >= prev || prev == 0)
			emit((int)s.bursts[next_burst].second);
		next_burst++;
	}
	if (time >= s.duration) {
		if (s.loop) {
			time = std::fmod(time, std::max(s.duration, 0.001f));
			next_burst = 0;
		} else {
			playing = false;
		}
	}
}

} // namespace mq
