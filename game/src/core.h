// Basic types shared by the whole port: vectors, colours, 2D transforms, logging.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace mq {

void log(const char *format, ...) __attribute__((format(printf, 1, 2)));

constexpr float PI = 3.14159265358979f;
constexpr float DEG2RAD = PI / 180.0f;
constexpr float RAD2DEG = 180.0f / PI;

struct Vec2 {
	float x = 0, y = 0;
	constexpr Vec2() = default;
	constexpr Vec2(float x_, float y_) : x(x_), y(y_) {}
	Vec2 operator+(Vec2 o) const { return { x + o.x, y + o.y }; }
	Vec2 operator-(Vec2 o) const { return { x - o.x, y - o.y }; }
	Vec2 operator-() const { return { -x, -y }; }
	Vec2 operator*(float s) const { return { x * s, y * s }; }
	Vec2 operator/(float s) const { return { x / s, y / s }; }
	Vec2 &operator+=(Vec2 o) { x += o.x; y += o.y; return *this; }
	Vec2 &operator-=(Vec2 o) { x -= o.x; y -= o.y; return *this; }
	Vec2 &operator*=(float s) { x *= s; y *= s; return *this; }
	bool operator==(Vec2 o) const { return x == o.x && y == o.y; }
	float dot(Vec2 o) const { return x * o.x + y * o.y; }
	float cross(Vec2 o) const { return x * o.y - y * o.x; }
	float length() const { return std::sqrt(x * x + y * y); }
	float sqr() const { return x * x + y * y; }
	Vec2 normalized() const { float l = length(); return l > 1e-6f ? Vec2(x / l, y / l) : Vec2(); }
	Vec2 perp() const { return { -y, x }; }
};

inline Vec2 operator*(float s, Vec2 v) { return v * s; }

struct Vec3 {
	float x = 0, y = 0, z = 0;
	constexpr Vec3() = default;
	constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
	Vec2 xy() const { return { x, y }; }
};

struct Color {
	float r = 1, g = 1, b = 1, a = 1;
	constexpr Color() = default;
	constexpr Color(float r_, float g_, float b_, float a_ = 1) : r(r_), g(g_), b(b_), a(a_) {}
	Color operator*(Color o) const { return { r * o.r, g * o.g, b * o.b, a * o.a }; }
	uint32_t argb() const;
	static Color lerp(Color a, Color b, float t)
	{
		return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t };
	}
};

// A 2D affine transform: x' = a*x + c*y + tx, y' = b*x + d*y + ty.
struct Affine {
	float a = 1, b = 0, c = 0, d = 1, tx = 0, ty = 0;
	Vec2 apply(Vec2 p) const { return { a * p.x + c * p.y + tx, b * p.x + d * p.y + ty }; }
	Vec2 apply_dir(Vec2 p) const { return { a * p.x + c * p.y, b * p.x + d * p.y }; }
	Affine operator*(const Affine &o) const
	{
		return { a * o.a + c * o.b, b * o.a + d * o.b, a * o.c + c * o.d, b * o.c + d * o.d,
			a * o.tx + c * o.ty + tx, b * o.tx + d * o.ty + ty };
	}
	Affine inverse() const
	{
		float det = a * d - b * c;
		if (std::fabs(det) < 1e-12f)
			return {};
		float id = 1.0f / det;
		Affine r { d * id, -b * id, -c * id, a * id, 0, 0 };
		r.tx = -(r.a * tx + r.c * ty);
		r.ty = -(r.b * tx + r.d * ty);
		return r;
	}
	static Affine trs(Vec2 t, float rot_deg, Vec2 s)
	{
		float cs = std::cos(rot_deg * DEG2RAD), sn = std::sin(rot_deg * DEG2RAD);
		return { cs * s.x, sn * s.x, -sn * s.y, cs * s.y, t.x, t.y };
	}
	Vec2 scale() const { return { std::sqrt(a * a + b * b), std::sqrt(c * c + d * d) }; }
};

struct Rect {
	float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
	bool overlaps(const Rect &o) const { return x0 < o.x1 && o.x0 < x1 && y0 < o.y1 && o.y0 < y1; }
	bool contains(Vec2 p) const { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1; }
	Vec2 center() const { return { (x0 + x1) * 0.5f, (y0 + y1) * 0.5f }; }
	Vec2 size() const { return { x1 - x0, y1 - y0 }; }
};

inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline float clamp01(float v) { return clampf(v, 0, 1); }
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float lerp_clamped(float a, float b, float t) { return a + (b - a) * clamp01(t); }
inline Vec2 lerp_clamped(Vec2 a, Vec2 b, float t) { t = clamp01(t); return a + (b - a) * t; }
inline float signf(float v) { return v >= 0 ? 1.0f : -1.0f; }
inline float move_towards(float cur, float target, float delta)
{
	if (std::fabs(target - cur) <= delta)
		return target;
	return cur + signf(target - cur) * delta;
}
inline Vec2 move_towards(Vec2 cur, Vec2 target, float delta)
{
	Vec2 d = target - cur;
	float l = d.length();
	if (l <= delta || l == 0)
		return target;
	return cur + d / l * delta;
}
inline float smooth_damp(float current, float target, float &velocity, float smooth_time, float dt,
	float max_speed = 1e30f)
{
	smooth_time = smooth_time < 0.0001f ? 0.0001f : smooth_time;
	float omega = 2.0f / smooth_time;
	float x = omega * dt;
	float e = 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
	float change = current - target;
	float original = target;
	float max_change = max_speed * smooth_time;
	change = clampf(change, -max_change, max_change);
	target = current - change;
	float temp = (velocity + omega * change) * dt;
	velocity = (velocity - omega * temp) * e;
	float out = target + (change + temp) * e;
	if ((original - current > 0.0f) == (out > original)) {
		out = original;
		velocity = (out - original) / dt;
	}
	return out;
}

// Deterministic pseudo-random numbers, as UnityEngine.Random is used.
float random01();
float random_range(float lo, float hi);
int random_range_int(int lo, int hi_exclusive);

uint32_t hash_string(const char *s);

} // namespace mq
