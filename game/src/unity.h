// The UnityEngine calls the game's scripts make, for porting them close to line for line.
#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "anim.h"
#include "behaviour.h"
#include "coroutine.h"
#include "input.h"
#include "physics.h"

namespace mq {

// ------------------------------------------------------------------------------------------------- Mathf

namespace Mathf {
inline float Clamp(float v, float lo, float hi) { return clampf(v, lo, hi); }
inline int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float Clamp01(float v) { return clamp01(v); }
inline float Lerp(float a, float b, float t) { return lerp_clamped(a, b, t); }
inline float LerpUnclamped(float a, float b, float t) { return lerpf(a, b, t); }
inline float InverseLerp(float a, float b, float v) { return a != b ? clamp01((v - a) / (b - a)) : 0.0f; }
inline float Abs(float v) { return std::fabs(v); }
inline int Abs(int v) { return v < 0 ? -v : v; }
inline float Sign(float v) { return signf(v); }
inline float Min(float a, float b) { return a < b ? a : b; }
inline float Max(float a, float b) { return a > b ? a : b; }
inline float Sqrt(float v) { return std::sqrt(v); }
inline float Pow(float a, float b) { return std::pow(a, b); }
inline float Sin(float v) { return std::sin(v); }
inline float Cos(float v) { return std::cos(v); }
inline float Atan2(float y, float x) { return std::atan2(y, x); }
inline float Floor(float v) { return std::floor(v); }
inline float Ceil(float v) { return std::ceil(v); }
inline int FloorToInt(float v) { return (int)std::floor(v); }
inline int CeilToInt(float v) { return (int)std::ceil(v); }
inline int RoundToInt(float v) { return (int)std::nearbyint(v); } // banker's rounding, as .NET's
inline float Round(float v) { return std::nearbyint(v); }
inline float MoveTowards(float c, float t, float d) { return move_towards(c, t, d); }
inline bool Approximately(float a, float b)
{
	return std::fabs(b - a) < std::max(1e-6f * std::max(std::fabs(a), std::fabs(b)), 1.1920929e-7f * 8);
}
inline float PingPong(float t, float len)
{
	float l2 = len * 2;
	float m = std::fmod(t, l2);
	if (m < 0)
		m += l2;
	return len - std::fabs(m - len);
}
inline float Repeat(float t, float len) { return clampf(t - std::floor(t / len) * len, 0, len); }
inline float SmoothDamp(float c, float t, float &v, float st, float dt) { return smooth_damp(c, t, v, st, dt); }
inline float DeltaAngle(float a, float b)
{
	float d = Repeat(b - a, 360);
	return d > 180 ? d - 360 : d;
}
constexpr float Infinity = 1e30f;
constexpr float Deg2Rad = DEG2RAD;
constexpr float Rad2Deg = RAD2DEG;
} // namespace Mathf

namespace Random {
inline float Range(float lo, float hi) { return random_range(lo, hi); }
inline int Range(int lo, int hi) { return random_range_int(lo, hi); }
inline float value() { return random01(); }
} // namespace Random

inline Vec2 lerp(Vec2 a, Vec2 b, float t) { return lerp_clamped(a, b, t); }
inline float distance(Vec2 a, Vec2 b) { return (a - b).length(); }

// ------------------------------------------------------------------------------------------------- objects

inline Scene &the_scene() { return *current_scene(); }
inline GameObject *find_object(const std::string &name) { return the_scene().find(name); }
template <class T> T *find_object_of_type() { return the_scene().find_object<T>(); }
template <class T> std::vector<T *> find_objects_of_type()
{
	std::vector<T *> v;
	the_scene().find_objects(v);
	return v;
}
inline GameObject *find_with_tag(const std::string &tag) { return the_scene().find_with_tag(tag); }
inline std::vector<GameObject *> find_all_with_tag(const std::string &tag)
{
	std::vector<GameObject *> v;
	for (auto &o : the_scene().objects)
		if (!o->destroyed && o->tag == tag && o->active_in_hierarchy())
			v.push_back(o.get());
	return v;
}

// Instantiate: at the original's place, or at a position (rotation in degrees about z).
inline GameObject *instantiate(const GameObject *original, GameObject *parent = nullptr)
{
	return original ? the_scene().instantiate(original, parent) : nullptr;
}
inline GameObject *instantiate(const GameObject *original, Vec3 pos, float rot = 0, GameObject *parent = nullptr)
{
	if (!original)
		return nullptr;
	return the_scene().instantiate(original, parent, &pos, rot);
}
inline GameObject *instantiate(const GameObject *original, Vec2 pos, float rot = 0, GameObject *parent = nullptr)
{
	return original ? instantiate(original, Vec3(pos.x, pos.y, original->local_pos.z), rot, parent) : nullptr;
}
template <class T> T *instantiate(const T *component, GameObject *parent = nullptr)
{
	if (!component)
		return nullptr;
	GameObject *g = instantiate(component->go, parent);
	return g ? g->get<T>() : nullptr;
}
inline void destroy(GameObject *go, float delay = 0)
{
	if (go)
		the_scene().destroy(go, delay);
}
inline void destroy_component(Component *c)
{
	if (!c || !c->go)
		return;
	if (c->awoken && c->enabled && c->go->active_in_hierarchy())
		c->on_disable();
	c->enabled = false;
}

// GameObject.SetActive and Behaviour.enabled with Unity's callbacks.
inline void set_enabled(Component *c, bool on)
{
	if (!c || c->enabled == on)
		return;
	c->enabled = on;
	if (!c->go->active_in_hierarchy())
		return;
	if (!c->awoken) {
		c->scene().activate(c);
		return;
	}
	if (on)
		c->on_enable();
	else
		c->on_disable();
}

// Transform helpers.
inline Vec3 position3(const GameObject *g) { return { g->position().x, g->position().y, g->world_z() }; }
inline void translate(GameObject *g, Vec2 d) { g->set_position(g->position() + d); }

// ------------------------------------------------------------------------------------------------- Time

namespace Time {
inline float deltaTime() { return g_time.in_fixed ? g_time.fixed_delta : g_time.delta; }
inline float fixedDeltaTime() { return g_time.fixed_delta; }
inline float unscaledDeltaTime() { return g_time.unscaled_delta; }
inline float time() { return g_time.time; }
inline float unscaledTime() { return g_time.unscaled_time; }
inline float timeScale() { return g_time.scale; }
inline void setTimeScale(float s) { g_time.scale = s < 0 ? 0 : s; }
inline float timeSinceLevelLoad() { return g_time.since_level_load; }
} // namespace Time

// ------------------------------------------------------------------------------------------------- scenes

namespace SceneManager {
inline void LoadScene(const std::string &name) { request_scene(name); }
inline void LoadScene(int index)
{
	const auto &l = scene_list();
	if (index >= 0 && index < (int)l.size())
		request_scene(l[index]);
}
inline std::string ActiveSceneName() { return current_scene() ? current_scene()->name : ""; }
int ActiveSceneIndex();
} // namespace SceneManager

// ------------------------------------------------------------------------------------------------- PlayerPrefs

// The game's PlayerSettingsData (PlayerPrefs underneath), kept in a file beside the saves.
namespace PlayerPrefs {
bool HasKey(const std::string &key);
int GetInt(const std::string &key, int fallback = 0);
float GetFloat(const std::string &key, float fallback = 0);
std::string GetString(const std::string &key, const std::string &fallback = "");
void SetInt(const std::string &key, int v);
void SetFloat(const std::string &key, float v);
void SetString(const std::string &key, const std::string &v);
void DeleteKey(const std::string &key);
void Save();
} // namespace PlayerPrefs

// ------------------------------------------------------------------------------------------------- fields

// A script field read as Unity serialized it.
inline float ffloat(const Component *c, const char *name, float fallback = 0) { return c->field(name).f(fallback); }
inline int fint(const Component *c, const char *name, int fallback = 0) { return c->field(name).i(fallback); }
inline bool fbool(const Component *c, const char *name, bool fallback = false) { return c->field(name).b(fallback); }
inline std::string fstring(const Component *c, const char *name)
{
	const Json &j = c->field(name);
	return j.is_string() ? j.str() : (j.is_number() ? std::to_string(j.i()) : std::string());
}
inline Vec2 fvec2(const Component *c, const char *name, Vec2 fallback = Vec2())
{
	const Json &j = c->field(name);
	return j.is_object() ? Vec2(j["x"].f(fallback.x), j["y"].f(fallback.y)) : fallback;
}
inline Vec3 fvec3(const Component *c, const char *name)
{
	const Json &j = c->field(name);
	return { j["x"].f(), j["y"].f(), j["z"].f() };
}
inline Color fcolor(const Json &j, Color fallback = Color())
{
	return j.is_object() ? Color(j["r"].f(fallback.r), j["g"].f(fallback.g), j["b"].f(fallback.b), j["a"].f(fallback.a))
						 : fallback;
}
inline Color fcolor(const Component *c, const char *name, Color fallback = Color()) { return fcolor(c->field(name), fallback); }
// A LayerMask field: Unity serializes it as {m_Bits}.
inline uint32_t fmask(const Component *c, const char *name)
{
	const Json &j = c->field(name);
	return j.is_object() ? (uint32_t)(int64_t)j["m_Bits"].num() : (uint32_t)(int64_t)j.num();
}
// A ScriptableObject field's serialized values ({} when missing).
inline const Json &fscriptable(const Component *c, const char *name)
{
	const Json &r = c->field(name);
	return r["guid"].is_string() ? scriptable(r["guid"].str())["f"] : Json::null_value();
}
// An AnimationCurve field.
inline Curve fcurve(const Component *c, const char *name)
{
	Curve cv;
	for (const Json &k : c->field(name)["m_Curve"].elements())
		cv.keys.push_back({ k["time"].f(), k["value"].f(), k["inSlope"].f(), k["outSlope"].f() });
	return cv;
}
inline Vec2 jvec2(const Json &j) { return { j["x"].f(), j["y"].f() }; }
inline Vec3 jvec3(const Json &j) { return { j["x"].f(), j["y"].f(), j["z"].f() }; }
inline Vec2 random_inside_circle()
{
	for (;;) {
		Vec2 v(random01() * 2 - 1, random01() * 2 - 1);
		if (v.sqr() <= 1)
			return v;
	}
}
// A sprite reference in a field: the converter adds its index.
inline int fsprite(const Json &j) { return j.is_object() ? j["sprite"].i(-1) : -1; }
inline int fsprite(const Component *c, const Json &j)
{
	int i = fsprite(j);
	return i >= 0 ? i + c->sprite_base : -1;
}
inline int fsprite(const Component *c, const char *name) { return fsprite(c, c->field(name)); }
// UnityEngine.Gradient.Evaluate on a serialized gradient (keyN, ctimeN/atimeN in 1/65535, m_Mode 1 = fixed).
inline Color fgradient(const Json &g, float t)
{
	int nc = g["m_NumColorKeys"].i(2), na = g["m_NumAlphaKeys"].i(2);
	bool fixed = g["m_Mode"].i() == 1;
	auto key = [&](int i) -> const Json & { return g[("key" + std::to_string(i)).c_str()]; };
	auto pick = [&](int n, const char *time, auto value) {
		float prev_t = 0, prev_v = value(0);
		for (int i = 0; i < n; i++) {
			float kt = g[(time + std::to_string(i)).c_str()].f() / 65535.0f;
			float v = value(i);
			if (t <= kt) {
				if (fixed || i == 0 || kt <= prev_t)
					return v;
				return prev_v + (v - prev_v) * (t - prev_t) / (kt - prev_t);
			}
			prev_t = kt;
			prev_v = v;
		}
		return prev_v;
	};
	Color c;
	c.r = pick(nc, "ctime", [&](int i) { return key(i)["r"].f(); });
	c.g = pick(nc, "ctime", [&](int i) { return key(i)["g"].f(); });
	c.b = pick(nc, "ctime", [&](int i) { return key(i)["b"].f(); });
	c.a = pick(na, "atime", [&](int i) { return key(i)["a"].f(1); });
	return c;
}
// A font reference in a field (TextMeshPro or a custom Font): its index in the shared font table, or -1.
inline int ffont(const Component *c, const Json &j)
{
	int i = j.is_object() ? j["font"].i(-1) : -1;
	return i >= 0 ? i + c->font_base : -1;
}
// A reference to a list of objects or components.
template <class T> std::vector<T *> fref_list(const Component *c, const char *name)
{
	std::vector<T *> out;
	for (const Json &r : c->field(name).elements())
		out.push_back(c->ref<T>(r));
	return out;
}
inline std::vector<GameObject *> fobj_list(const Component *c, const char *name)
{
	std::vector<GameObject *> out;
	for (const Json &r : c->field(name).elements())
		out.push_back(c->ref_object(r));
	return out;
}

// transform.position of a UI object: its pivot in screen pixels (y up), as Unity reports for overlay canvases.
inline Vec2 ui_position(const GameObject *g) { return ui_transform(g).apply({ 0, 0 }); }
inline void set_ui_position(GameObject *g, Vec2 p)
{
	if (!g->parent || !g->parent->is_rect) {
		g->set_position(p);
		return;
	}
	Vec2 d = p - ui_position(g);
	Affine pt = ui_transform(g->parent).inverse();
	Vec2 l = pt.apply_dir(d);
	g->rect.anchored += l;
	g->invalidate();
}

// UnityEvent / Button onClick: calls each persistent call as a SendMessage to its target.
void invoke_event(const Component *owner, const Json &event);

} // namespace mq
