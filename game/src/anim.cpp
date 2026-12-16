#include "anim.h"

#include <algorithm>
#include <cfloat>
#include <cstring>

#include "components.h"
#include "physics.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- curves

float Curve::eval(float t) const
{
	if (keys.empty())
		return 0;
	if (t <= keys.front().t)
		return keys.front().v;
	if (t >= keys.back().t)
		return keys.back().v;
	size_t lo = 0, hi = keys.size() - 1;
	while (hi - lo > 1) {
		size_t mid = (lo + hi) / 2;
		if (keys[mid].t <= t)
			lo = mid;
		else
			hi = mid;
	}
	const Key &a = keys[lo], &b = keys[hi];
	float dt = b.t - a.t;
	if (dt <= 0)
		return b.v;
	if (!std::isfinite(a.out) || !std::isfinite(b.in))
		return a.v; // stepped
	float s = (t - a.t) / dt;
	float s2 = s * s, s3 = s2 * s;
	float h00 = 2 * s3 - 3 * s2 + 1, h10 = s3 - 2 * s2 + s, h01 = -2 * s3 + 3 * s2, h11 = s3 - s2;
	return h00 * a.v + h10 * dt * a.out + h01 * b.v + h11 * dt * b.in;
}

std::unique_ptr<AnimClip> AnimClip::load(const Json &j)
{
	auto c = std::make_unique<AnimClip>();
	if (j.is_null())
		return c;
	c->name = j["name"].is_string() ? j["name"].str() : "";
	c->rate = j["rate"].f(60);
	c->start = j["start"].f();
	c->stop = j["stop"].f();
	c->loop = j["loop"].b();
	for (const Json &cv : j["curves"].elements()) {
		Binding b;
		b.path = cv["path"].is_string() ? cv["path"].str() : "";
		const std::string &type = cv["type"].str();
		if (cv["attr"].is_string())
			b.attr = cv["attr"].str();
		b.cls = cv["class"].i();
		if (cv["script"].is_string())
			b.script = cv["script"].str();
		if (type == "pptr") {
			b.kind = Kind::Sprite;
			for (const Json &k : cv["keys"].elements())
				b.sprite_keys.push_back({ k[(size_t)0].f(), k[1].i(-1) });
		} else if (type == "float") {
			b.kind = Kind::Float;
			for (const Json &k : cv["keys"].elements())
				b.x.keys.push_back({ k[(size_t)0].f(), k[1].f(), k[2].f(), k[3].f() });
		} else {
			b.kind = type == "pos" ? Kind::Position : type == "scale" ? Kind::Scale : Kind::Euler;
			// [t, v.xyz, in.xyz, out.xyz]
			for (const Json &k : cv["keys"].elements()) {
				float t = k[(size_t)0].f();
				b.x.keys.push_back({ t, k[1].f(), k[4].f(), k[7].f() });
				b.y.keys.push_back({ t, k[2].f(), k[5].f(), k[8].f() });
				b.z.keys.push_back({ t, k[3].f(), k[6].f(), k[9].f() });
			}
		}
		c->bindings.push_back(std::move(b));
	}
	for (const Json &e : j["events"].elements())
		c->events.push_back({ e["time"].f(), e["fn"].is_string() ? e["fn"].str() : "", e });
	return c;
}

static AnimController::Transition load_transition(const Json &t)
{
	AnimController::Transition r;
	r.to = t["to"].i(-1);
	r.exit = t["exit"].b();
	r.has_exit = t["hasExit"].b();
	r.exit_time = t["exitTime"].f();
	r.duration = t["dur"].f();
	r.fixed = t["fixed"].b(true);
	r.offset = t["offset"].f();
	r.can_self = t["self"].b(true);
	for (const Json &c : t["conds"].elements())
		r.conds.push_back({ c[(size_t)0].i(), c[1].is_string() ? c[1].str() : "", c[2].f() });
	return r;
}

std::unique_ptr<AnimController> AnimController::load(const Json &j)
{
	auto c = std::make_unique<AnimController>();
	if (j.is_null())
		return c;
	if (j["name"].is_string())
		c->name = j["name"].str();
	if (j.has("base")) {
		c->base = j["base"].i(-1);
		for (const Json &o : j["overrides"].elements())
			if (o[(size_t)0].i(-1) >= 0 && o[1].i(-1) >= 0)
				c->overrides[o[(size_t)0].i()] = o[1].i();
		return c;
	}
	for (const Json &p : j["params"].elements()) {
		Param pr;
		pr.name = p["name"].str();
		pr.type = p["type"].i();
		pr.value = pr.type == 1 ? p["f"].f() : pr.type == 3 ? (float)p["i"].i() : (float)p["b"].i();
		if (pr.type == 9)
			pr.value = 0;
		c->params.push_back(pr);
	}
	for (const Json &l : j["layers"].elements()) {
		Layer layer;
		layer.name = l["name"].is_string() ? l["name"].str() : "";
		layer.default_state = l["default"].i();
		layer.weight = l["weight"].f(1);
		for (const Json &s : l["states"].elements()) {
			State st;
			st.name = s["name"].is_string() ? s["name"].str() : "";
			st.tag = s["tag"].is_string() ? s["tag"].str() : "";
			st.clip = s["clip"].i(-1);
			st.speed = s["speed"].f(1);
			if (s["speedParam"].is_string())
				st.speed_param = s["speedParam"].str();
			const Json &bl = s["blend"];
			if (bl.is_object()) {
				st.blend_param = bl["param"].is_string() ? bl["param"].str() : "";
				for (const Json &ch : bl["children"].elements())
					st.blend.push_back({ ch[(size_t)0].f(), ch[1].i(-1) });
			}
			for (const Json &t : s["trans"].elements())
				st.trans.push_back(load_transition(t));
			layer.states.push_back(std::move(st));
		}
		for (const Json &t : l["any"].elements())
			layer.any.push_back(load_transition(t));
		c->layers.push_back(std::move(layer));
	}
	return c;
}

std::unique_ptr<Font> Font::load(const Json &j)
{
	auto f = std::make_unique<Font>();
	if (j.is_null())
		return f;
	f->name = j["name"].is_string() ? j["name"].str() : "";
	f->texture = j["t"].i(-1);
	f->size = j["size"].f(1);
	f->scale = j["scale"].f(1);
	f->line = j["line"].f();
	f->ascent = j["ascent"].f();
	f->descent = j["descent"].f();
	f->base = j["base"].f();
	f->pad = j["pad"].f(5);
	f->sdf = j["sdf"].b(true);
	for (const auto &kv : j["chars"].items()) {
		const Json &g = kv.second;
		f->chars[(uint32_t)std::stoul(kv.first)] = { g[(size_t)0].f(), g[1].f(), g[2].f(), g[3].f(), g[4].f(), g[5].f(),
			g[6].f() };
	}
	return f;
}

// ------------------------------------------------------------------------------------------------- applying

static Component *script_component(GameObject *g, const std::string &type)
{
	for (auto &c : g->components)
		if (c->type == type)
			return c.get();
	return nullptr;
}

static void set_channel(Color &c, char ch, float v)
{
	switch (ch) {
	case 'r': c.r = v; break;
	case 'g': c.g = v; break;
	case 'b': c.b = v; break;
	case 'a': c.a = v; break;
	}
}

static void set_axis(Vec3 &p, char ax, float v)
{
	switch (ax) {
	case 'x': p.x = v; break;
	case 'y': p.y = v; break;
	case 'z': p.z = v; break;
	}
}

static void apply_float(GameObject *g, const AnimClip::Binding &b, float v)
{
	const std::string &a = b.attr;
	char last = a.empty() ? 0 : a.back();
	auto starts = [&](const char *p) { return a.compare(0, strlen(p), p) == 0; };
	if (b.cls == 1) {
		if (a == "m_IsActive")
			g->set_active(v > 0.5f);
		return;
	}
	if (b.cls == 4 || b.cls == 224) {
		if (starts("m_LocalPosition.")) {
			Vec3 p = g->local_pos;
			set_axis(p, last, v);
			g->set_local_position(p);
		} else if (starts("m_LocalScale.")) {
			Vec3 s = g->local_scale;
			set_axis(s, last, v);
			g->set_local_scale(s);
		} else if (starts("localEulerAngles")) {
			if (last == 'z')
				g->set_local_rotation(v);
			else if (last == 'y') {
				g->mirror_y = std::fabs(std::fmod(std::fabs(v), 360.0f) - 180.0f) < 90.0f;
				g->invalidate();
			}
		} else if (starts("m_AnchoredPosition.")) {
			if (last == 'x')
				g->rect.anchored.x = v;
			else
				g->rect.anchored.y = v;
			if (g->is_rect && g->parent && !g->parent->is_rect) // placed by its anchored position (scene_load)
				(last == 'x' ? g->local_pos.x : g->local_pos.y) = v;
			g->invalidate();
		} else if (starts("m_SizeDelta.")) {
			if (last == 'x')
				g->rect.size.x = v;
			else
				g->rect.size.y = v;
			g->invalidate();
		} else if (starts("m_AnchorMin.")) {
			(last == 'x' ? g->rect.anchor_min.x : g->rect.anchor_min.y) = v;
			g->invalidate();
		} else if (starts("m_AnchorMax.")) {
			(last == 'x' ? g->rect.anchor_max.x : g->rect.anchor_max.y) = v;
			g->invalidate();
		} else if (starts("m_Pivot.")) {
			(last == 'x' ? g->rect.pivot.x : g->rect.pivot.y) = v;
			g->invalidate();
		}
		return;
	}
	Component *comp = nullptr;
	switch (b.cls) {
	case 212: comp = g->get<SpriteRenderer>(); break;
	case 95: comp = g->get<Animator>(); break;
	case 58: case 60: case 61: case 68: case 70: comp = g->get<Collider>(); break;
	case 225: comp = g->get<CanvasGroup>(); break;
	case 198: comp = g->get<ParticleSystem>(); break;
	case 96: comp = g->get<TrailRenderer>(); break;
	case 114: comp = b.script.empty() ? nullptr : script_component(g, b.script); break;
	default: break;
	}
	if (!comp)
		return;
	if (a == "m_Enabled") {
		bool en = v > 0.5f;
		if (comp->enabled != en) {
			comp->enabled = en;
			if (g->active_in_hierarchy()) {
				if (en)
					comp->on_enable();
				else
					comp->on_disable();
			}
		}
		return;
	}
	if (auto *sr = dynamic_cast<SpriteRenderer *>(comp)) {
		if (starts("m_Color."))
			set_channel(sr->color, last, v);
		else if (a == "m_FlipX")
			sr->flip_x = v > 0.5f;
		else if (a == "m_FlipY")
			sr->flip_y = v > 0.5f;
		else if (starts("m_Size."))
			(last == 'x' ? sr->size.x : sr->size.y) = v;
		return;
	}
	if (auto *cg = dynamic_cast<CanvasGroup *>(comp)) {
		if (a == "m_Alpha")
			cg->alpha = v;
		return;
	}
	if (auto *gr = dynamic_cast<Graphic *>(comp)) {
		if (starts("m_Color.") || starts("m_fontColor."))
			set_channel(gr->color, last, v);
		else if (auto *img = dynamic_cast<Image *>(comp); img && a == "m_FillAmount")
			img->fill_amount = v;
		else if (auto *txt = dynamic_cast<Text *>(comp); txt && a == "m_fontSize")
			txt->size = v;
		return;
	}
	if (auto *col = dynamic_cast<Collider *>(comp)) {
		if (starts("m_Offset."))
			(last == 'x' ? col->offset.x : col->offset.y) = v;
		else if (starts("m_Size."))
			(last == 'x' ? col->size.x : col->size.y) = v;
		else if (a == "m_Radius")
			col->radius = v;
		return;
	}
	comp->set_animated(a, v);
}

static void apply_binding(GameObject *g, const AnimClip::Binding &b, float t)
{
	switch (b.kind) {
	case AnimClip::Kind::Sprite: {
		if (b.sprite_keys.empty())
			return;
		int sprite = b.sprite_keys.front().second;
		for (auto &k : b.sprite_keys) {
			if (k.first <= t + 1e-5f)
				sprite = k.second;
			else
				break;
		}
		if (b.cls == 212 || b.cls == 0) {
			if (auto *sr = g->get<SpriteRenderer>())
				sr->sprite = sprite;
		} else if (b.cls == 114) {
			if (auto *img = g->get<Image>())
				img->sprite = sprite;
		} else if (auto *sr = g->get<SpriteRenderer>()) {
			sr->sprite = sprite;
		}
		return;
	}
	case AnimClip::Kind::Position:
		g->set_local_position({ b.x.eval(t), b.y.eval(t), b.z.eval(t) });
		if (g->is_rect) {
			g->rect.anchored = { g->local_pos.x, g->local_pos.y };
		}
		return;
	case AnimClip::Kind::Scale:
		g->set_local_scale({ b.x.eval(t), b.y.eval(t), b.z.eval(t) });
		return;
	case AnimClip::Kind::Euler: {
		float y = b.y.eval(t);
		g->mirror_y = std::fabs(std::fmod(std::fabs(y), 360.0f) - 180.0f) < 90.0f;
		float x = b.x.eval(t);
		g->mirror_x = std::fabs(std::fmod(std::fabs(x), 360.0f) - 180.0f) < 90.0f;
		g->set_local_rotation(b.z.eval(t));
		return;
	}
	case AnimClip::Kind::Float:
		apply_float(g, b, b.x.eval(t));
		return;
	}
}

void sample_clip(GameObject *root, const AnimClip &clip, float t)
{
	for (const auto &b : clip.bindings) {
		GameObject *g = b.path.empty() ? root : root->find_child(b.path);
		if (g)
			apply_binding(g, b, clip.start + t);
	}
}

// ------------------------------------------------------------------------------------------------- Animator

std::unique_ptr<Component> Animator::clone() const
{
	auto a = std::make_unique<Animator>();
	a->type = type;
	a->enabled = enabled;
	a->file_id = file_id;
	a->data = data;
	a->controller = controller;
	a->update_mode = update_mode;
	a->speed = speed;
	return a;
}

void Animator::resolve()
{
	Scene &sc = scene();
	ctrl_ = override_ = nullptr;
	if (controller >= 0 && controller < (int)sc.controllers.size()) {
		const AnimController *c = sc.controllers[controller].get();
		if (c->base >= 0 && c->base < (int)sc.controllers.size()) {
			override_ = c;
			ctrl_ = sc.controllers[c->base].get();
		} else {
			ctrl_ = c;
		}
	}
	paths_.clear();
	bound_ = true;
}

void Animator::reset_state()
{
	if (!bound_)
		resolve();
	values_.clear();
	layers_.clear();
	if (!ctrl_)
		return;
	for (auto &p : ctrl_->params)
		values_.push_back(p.value);
	layers_.resize(ctrl_->layers.size());
	for (size_t i = 0; i < layers_.size(); i++) {
		layers_[i].state = ctrl_->layers[i].default_state;
		layers_[i].time = 0;
		layers_[i].prev_norm = 0;
		layers_[i].entered = false;
	}
}

void Animator::awake()
{
	resolve();
	if (!fresh_play_)
		reset_state();
	started_once_ = true;
}

void Animator::on_enable()
{
	// A play() of an earlier frame, made while inactive, is dropped as Unity drops it; one this frame (play, then
	// SetActive) still counts.
	if (started_once_ && (!fresh_play_ || play_frame_ != g_time.frame))
		reset_state();
}

int Animator::param_index(const std::string &name) const
{
	if (!ctrl_)
		return -1;
	for (size_t i = 0; i < ctrl_->params.size(); i++)
		if (ctrl_->params[i].name == name)
			return (int)i;
	return -1;
}

bool Animator::has_param(const std::string &name) const { return param_index(name) >= 0; }

void Animator::set_param(const std::string &name, float v)
{
	if (!bound_ || values_.empty())
		const_cast<Animator *>(this)->reset_state();
	int i = param_index(name);
	if (i >= 0 && i < (int)values_.size())
		values_[i] = v;
}

float Animator::get_param(const std::string &name) const
{
	int i = param_index(name);
	return i >= 0 && i < (int)values_.size() ? values_[i] : 0;
}

int Animator::map_clip(int clip) const
{
	if (override_ && clip >= 0) {
		auto it = override_->overrides.find(clip);
		if (it != override_->overrides.end())
			return it->second;
	}
	return clip;
}

int Animator::clip_of(const AnimController::State &s) const
{
	int clip = s.clip;
	if (!s.blend.empty()) {
		float v = get_param(s.blend_param);
		float best = FLT_MAX;
		for (auto &ch : s.blend) {
			float d = std::fabs(ch.first - v);
			if (d < best && ch.second >= 0) {
				best = d;
				clip = ch.second;
			}
		}
	}
	clip = map_clip(clip);
	return clip >= 0 && clip < (int)scene().clips.size() ? clip : -1;
}

void Animator::enter(int layer, int state, float offset_norm)
{
	LayerState &ls = layers_[layer];
	const auto &L = ctrl_->layers[layer];
	if (state < 0 || state >= (int)L.states.size())
		state = L.default_state;
	ls.state = state;
	int ci = clip_of(L.states[state]);
	float len = ci >= 0 ? scene().clips[ci]->length() : 1;
	ls.time = offset_norm * len;
	ls.prev_norm = offset_norm;
	ls.entered = false;
}

void Animator::play(const std::string &state, int layer, float normalized_time)
{
	fresh_play_ = true;
	play_frame_ = g_time.frame;
	if (!bound_ || layers_.empty())
		reset_state();
	if (!ctrl_)
		return;
	// "Layer.State" names are accepted too.
	std::string name = state;
	if (auto dot = name.rfind('.'); dot != std::string::npos)
		name = name.substr(dot + 1);
	for (size_t li = 0; li < ctrl_->layers.size(); li++) {
		if (layer >= 0 && (int)li != layer)
			continue;
		const auto &L = ctrl_->layers[li];
		for (size_t si = 0; si < L.states.size(); si++)
			if (L.states[si].name == name) {
				if (normalized_time < 0 && layers_[li].state == (int)si)
					return; // Play on the playing state without a time keeps going, as Unity does
				enter((int)li, (int)si, normalized_time < 0 ? 0 : normalized_time);
				return;
			}
	}
}

bool Animator::is_in_state(const std::string &state, int layer) const
{
	if (!ctrl_ || layer >= (int)layers_.size())
		return false;
	return ctrl_->layers[layer].states[layers_[layer].state].name == state;
}

bool Animator::state_has_tag(const std::string &tag, int layer) const
{
	if (!ctrl_ || layer >= (int)layers_.size())
		return false;
	return ctrl_->layers[layer].states[layers_[layer].state].tag == tag;
}

std::string Animator::current_state_name(int layer) const
{
	if (!ctrl_ || layer >= (int)layers_.size())
		return "";
	return ctrl_->layers[layer].states[layers_[layer].state].name;
}

const AnimClip *Animator::current_clip(int layer) const
{
	if (!ctrl_ || layer >= (int)layers_.size())
		return nullptr;
	int ci = clip_of(ctrl_->layers[layer].states[layers_[layer].state]);
	return ci >= 0 ? scene().clips[ci].get() : nullptr;
}

float Animator::current_length(int layer) const
{
	const AnimClip *c = current_clip(layer);
	return c ? c->length() : 1;
}

float Animator::normalized_time(int layer) const
{
	if (layer >= (int)layers_.size())
		return 0;
	return layers_[layer].time / current_length(layer);
}

bool Animator::conditions_met(const AnimController::Transition &t, float prev_norm, float norm, bool ignore_exit)
{
	if (t.has_exit && !ignore_exit) {
		if (t.exit_time < 1) {
			// Fires each loop as the fraction passes exitTime.
			float a = std::floor(prev_norm - t.exit_time), b = std::floor(norm - t.exit_time);
			if (!(b > a || (prev_norm == 0 && norm >= t.exit_time && t.exit_time == 0)))
				return false;
		} else if (!(norm >= t.exit_time)) {
			return false;
		}
	} else if (!t.has_exit && t.conds.empty()) {
		return false;
	}
	for (auto &c : t.conds) {
		int pi = param_index(c.param);
		if (pi < 0)
			return false;
		float v = values_[pi];
		switch (c.mode) {
		case 1: if (!(v > 0.5f)) return false; break;
		case 2: if (v > 0.5f) return false; break;
		case 3: if (!(v > c.threshold)) return false; break;
		case 4: if (!(v < c.threshold)) return false; break;
		case 6: if ((int)v != (int)c.threshold) return false; break;
		case 7: if ((int)v == (int)c.threshold) return false; break;
		default: break;
		}
	}
	return true;
}

void Animator::consume_triggers(const AnimController::Transition &t)
{
	for (auto &c : t.conds) {
		int pi = param_index(c.param);
		if (pi >= 0 && ctrl_->params[pi].type == 9)
			values_[pi] = 0;
	}
}

GameObject *Animator::target(const std::string &path)
{
	if (path.empty())
		return go;
	auto it = paths_.find(path);
	if (it != paths_.end() && it->second && !it->second->destroyed)
		return it->second;
	GameObject *g = go->find_child(path);
	paths_[path] = g;
	return g;
}

void Animator::sample(const AnimClip &clip, float t)
{
	for (const auto &b : clip.bindings)
		if (GameObject *g = target(b.path))
			apply_binding(g, b, clip.start + t);
}

void Animator::fire_events(const AnimClip &clip, float from, float to, bool first)
{
	if (clip.events.empty() || to < from)
		return;
	float len = clip.length();
	for (const auto &e : clip.events) {
		float et = e.time - clip.start;
		int count = 0;
		if (clip.loop) {
			// An event at the start fires on the first frame; one at the clip's end waits for the loop's end.
			float a = first && et < len - 1e-4f ? from - 1e-6f : from;
			count = (int)(std::floor((to - et) / len) - std::floor((a - et) / len));
			count = std::clamp(count, 0, 2);
		} else {
			if ((first ? et >= from : et > from) && et <= to)
				count = 1;
		}
		for (int i = 0; i < count; i++) {
			if (!go || go->destroyed || !go->active_in_hierarchy())
				return;
			go->send(e.fn, &e.arg);
		}
	}
}

void Animator::evaluate(float dt)
{
	if (!enabled || !go || !go->active_in_hierarchy())
		return;
	fresh_play_ = false;
	if (!bound_ || (layers_.empty() && ctrl_))
		reset_state();
	if (!ctrl_)
		return;
	dt *= speed;
	for (size_t li = 0; li < layers_.size(); li++) {
		const auto &L = ctrl_->layers[li];
		if (L.states.empty())
			continue;
		if (li > 0 && L.weight <= 0)
			continue;
		LayerState &ls = layers_[li];
		const auto *s = &L.states[ls.state];
		int ci = clip_of(*s);
		const AnimClip *clip = ci >= 0 ? scene().clips[ci].get() : nullptr;
		float len = clip ? clip->length() : 1;
		float spd = s->speed * (s->speed_param.empty() ? 1.0f : get_param(s->speed_param));
		bool first = !ls.entered;
		ls.entered = true;
		float prev_t = ls.time;
		ls.time += dt * spd;
		float prev_norm = prev_t / len, norm = ls.time / len;
		if (clip) {
			float lt = clip->loop ? std::fmod(std::max(ls.time, 0.0f), len) : clampf(ls.time, 0, len);
			if (clip->loop && ls.time >= len && lt < 1e-6f)
				lt = 0;
			sample(*clip, lt);
			fire_events(*clip, prev_t, ls.time, first);
			if (!go || go->destroyed)
				return;
		}
		// Transitions: any-state first, then the state's own, in order.
		const AnimController::Transition *taken = nullptr;
		for (auto &t : L.any) {
			if (t.to == ls.state && !t.can_self)
				continue;
			if (conditions_met(t, prev_norm, norm, true)) {
				taken = &t;
				break;
			}
		}
		if (!taken)
			for (auto &t : s->trans)
				if (conditions_met(t, prev_norm, norm, false)) {
					taken = &t;
					break;
				}
		if (taken) {
			consume_triggers(*taken);
			int to = taken->exit || taken->to < 0 ? L.default_state : taken->to;
			enter((int)li, to, taken->offset);
			const auto &ns = L.states[layers_[li].state];
			int nci = clip_of(ns);
			if (nci >= 0)
				sample(*scene().clips[nci], layers_[li].time);
		} else {
			ls.prev_norm = norm;
		}
	}
}

} // namespace mq
