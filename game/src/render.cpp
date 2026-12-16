#include "render.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <vector>

#include "anim.h"
#include "physics.h"
#include "platform.h"

namespace mq {

using platform::Blend;
using platform::Shade;
using platform::Vertex;

namespace {

// ------------------------------------------------------------------------------------------------- batching

struct Batcher {
	int texture = -1;
	Blend blend = Blend::Alpha;
	Shade shade = Shade::Textured;
	std::vector<Vertex> verts;

	void flush()
	{
		if (!verts.empty())
			platform::draw(texture, blend, shade, verts.data(), (int)verts.size());
		verts.clear();
	}
	void use(int tex, Blend b, Shade s)
	{
		if (tex != texture || b != blend || s != shade || verts.size() > 60000) {
			flush();
			texture = tex;
			blend = b;
			shade = s;
		}
	}
	// Corners in pixels: p0 top-left, p1 top-right, p2 bottom-left, p3 bottom-right, with their uvs.
	void quad(const Vec2 p[4], const Vec2 uv[4], uint32_t color)
	{
		Vertex v[4];
		for (int i = 0; i < 4; i++)
			v[i] = { p[i].x, p[i].y, uv[i].x, uv[i].y, color };
		verts.push_back(v[0]);
		verts.push_back(v[1]);
		verts.push_back(v[2]);
		verts.push_back(v[2]);
		verts.push_back(v[1]);
		verts.push_back(v[3]);
	}
};

Batcher batch;
int white_texture = 0;

int white()
{
	if (!white_texture) {
		uint32_t px[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu };
		white_texture = platform::create_texture(px, 2, 2, false, false);
	}
	return white_texture;
}

Blend blend_of(const Material &m) { return m.additive ? Blend::Additive : Blend::Alpha; }

// Draws a rectangle of local space [lo, hi] through a transform to pixels, with uvs uv0 (at lo) to uv1 (at hi).
void draw_rect(const Affine &to_px, Vec2 lo, Vec2 hi, Vec2 uv_lo, Vec2 uv_hi, uint32_t color)
{
	Vec2 p[4] = { to_px.apply({ lo.x, hi.y }), to_px.apply({ hi.x, hi.y }), to_px.apply({ lo.x, lo.y }),
		to_px.apply({ hi.x, lo.y }) };
	Vec2 uv[4] = { { uv_lo.x, uv_hi.y }, { uv_hi.x, uv_hi.y }, { uv_lo.x, uv_lo.y }, { uv_hi.x, uv_lo.y } };
	batch.quad(p, uv, color);
}

// A sprite's uvs: Sprite::uv is v-down, so its bottom is uv.y1.
void sprite_uv(const Sprite &s, Vec2 &uv_lo, Vec2 &uv_hi)
{
	uv_lo = { s.uv.x0, s.uv.y1 };
	uv_hi = { s.uv.x1, s.uv.y0 };
}

// Nine-slice: local rect [lo, hi] drawn with the sprite's borders kept at their size (in local units of bscale).
void draw_sliced(const Affine &to_px, const Sprite &s, Vec2 lo, Vec2 hi, float border_scale, uint32_t color, bool fill_center = true)
{
	float tw = s.uv.x1 - s.uv.x0, th = s.uv.y1 - s.uv.y0;
	float L = s.border[0], B = s.border[1], R = s.border[2], T = s.border[3];
	float bw = s.draw_size.x, bh = s.draw_size.y;
	// Borders wider than the rect shrink in proportion, as Image.GetAdjustedBorders does.
	float w = hi.x - lo.x, h = hi.y - lo.y;
	float sx = border_scale, sy = border_scale;
	if ((L + R) * sx > w && L + R > 0)
		sx = w / (L + R);
	if ((B + T) * sy > h && B + T > 0)
		sy = h / (B + T);
	float xs[4] = { lo.x, lo.x + L * sx, hi.x - R * sx, hi.x };
	float ys[4] = { lo.y, lo.y + B * sy, hi.y - T * sy, hi.y };
	float us[4] = { s.uv.x0, s.uv.x0 + tw * L / bw, s.uv.x1 - tw * R / bw, s.uv.x1 };
	// v down: the bottom of the sprite is uv.y1.
	float vs[4] = { s.uv.y1, s.uv.y1 - th * B / bh, s.uv.y0 + th * T / bh, s.uv.y0 };
	for (int j = 0; j < 3; j++)
		for (int i = 0; i < 3; i++) {
			if (i == 1 && j == 1 && !fill_center)
				continue;
			if (xs[i + 1] - xs[i] <= 0 || ys[j + 1] - ys[j] <= 0)
				continue;
			draw_rect(to_px, { xs[i], ys[j] }, { xs[i + 1], ys[j + 1] }, { us[i], vs[j] }, { us[i + 1], vs[j + 1] }, color);
		}
}

// ------------------------------------------------------------------------------------------------- world renderers

struct Item {
	Renderer *r;
	Text *text;
	float z;
	int order;
	size_t seq;
	Canvas *canvas = nullptr; // a screen-space camera canvas, sorted in with the world's renderers
	bool tile = false;        // a tilemap: drawn over the sprites it ties with
};

void draw_sprite_renderer(Scene &sc, SpriteRenderer *sr, const Affine &view)
{
	if (sr->sprite < 0 || sr->sprite >= (int)sc.sprites.size())
		return;
	const Sprite &s = sc.sprites[sr->sprite];
	int tex = sc.texture_handle(s.texture);
	if (!tex)
		return;
	Color c = sr->color * sr->material.color;
	if (c.a <= 0)
		return;
	batch.use(tex, blend_of(sr->material), Shade::Textured);
	Affine m = view * sr->go->world();
	if (sr->flip_x || sr->flip_y)
		m = m * Affine { sr->flip_x ? -1.0f : 1.0f, 0, 0, sr->flip_y ? -1.0f : 1.0f, 0, 0 };
	Vec2 uv_lo, uv_hi;
	sprite_uv(s, uv_lo, uv_hi);
	if (sr->draw_mode == 0) {
		Vec2 lo = (s.draw_offset - s.pivot) / s.ppu;
		Vec2 hi = lo + s.draw_size / s.ppu;
		draw_rect(m, lo, hi, uv_lo, uv_hi, c.argb());
		if (sr->flash > 0) {
			// The sprite added over itself, twice, washes it out to white where it's opaque.
			batch.use(tex, Blend::Additive, Shade::Textured);
			Color w(1, 1, 1, clamp01(sr->flash) * c.a);
			draw_rect(m, lo, hi, uv_lo, uv_hi, w.argb());
			draw_rect(m, lo, hi, uv_lo, uv_hi, w.argb());
		}
		return;
	}
	// A negative size mirrors the sliced or tiled sprite, as in Unity (the coin door's quest panel is -5.2 wide).
	Vec2 size = sr->size;
	if (size.x < 0 || size.y < 0) {
		m = m * Affine { size.x < 0 ? -1.0f : 1.0f, 0, 0, size.y < 0 ? -1.0f : 1.0f, 0, 0 };
		size = { std::fabs(size.x), std::fabs(size.y) };
	}
	Vec2 pv { s.pivot.x / s.rect_size.x, s.pivot.y / s.rect_size.y };
	Vec2 lo { -size.x * pv.x, -size.y * pv.y };
	Vec2 hi = lo + size;
	if (sr->draw_mode == 1) {
		draw_sliced(m, s, lo, hi, 1.0f / s.ppu, c.argb());
		return;
	}
	// Tiled, as Unity's SpriteRenderer: the tiles are the sprite's full rect (a trimmed frame keeps its place in it)
	// with one tile centred, so the cut tiles sit at both edges; with borders (9-slice) the borders keep their
	// size and the middle tiles.
	struct Seg {
		float a, b, f0, f1; // local range and the drawn texels' fraction it shows
	};
	auto axis = [](float lo, float hi, float cell, float off, float len, float B0, float B1, std::vector<Seg> &out) {
		out.clear();
		if (cell <= 1e-6f || len <= 1e-6f || hi - lo <= 1e-6f)
			return;
		auto tile = [&](float l, float h, float c, float o, float n, float fbase, float fscale) {
			if (h - l <= 1e-6f || c <= 1e-6f || n <= 1e-6f)
				return;
			// One tile centred on the rect, the others out from it.
			float start = (l + h - c) * 0.5f;
			float k = std::ceil((start - l) / c - 1e-4f);
			for (float x = start - k * c; x < h - 1e-5f; x += c) {
				float d0 = x + o, d1 = x + o + n;
				float s0 = std::max(d0, l), s1 = std::min(d1, h);
				if (s1 - s0 > 1e-5f)
					out.push_back({ s0, s1, fbase + fscale * (s0 - d0) / n, fbase + fscale * (s1 - d0) / n });
			}
		};
		if (B0 + B1 <= 0) {
			tile(lo, hi, cell, off, len, 0, 1);
			return;
		}
		float w = hi - lo, k = B0 + B1 > w ? w / (B0 + B1) : 1;
		float l = B0 * k, r = B1 * k;
		if (l > 0)
			out.push_back({ lo, lo + l, 0, B0 / len });
		float mid = len - B0 - B1;
		tile(lo + l, hi - r, mid, 0, mid, B0 / len, mid / len);
		if (r > 0)
			out.push_back({ hi - r, hi, 1 - B1 / len, 1 });
	};
	float k = 1.0f / s.ppu;
	// Adaptive: the tiles stretch to fill the size exactly; one more tile once the leftover passes the threshold.
	auto adapt = [&](float size, float cell, float B) {
		if (sr->tile_mode != 1 || B > 0 || cell <= 1e-6f)
			return 1.0f;
		float r = size / cell, n = std::floor(r);
		if (r - n >= sr->adaptive_threshold || n < 1)
			n += 1;
		return size / (n * cell);
	};
	float ax = adapt(hi.x - lo.x, s.rect_size.x * k, s.border[0] + s.border[2]);
	float ay = adapt(hi.y - lo.y, s.rect_size.y * k, s.border[1] + s.border[3]);
	static std::vector<Seg> xs, ys;
	axis(lo.x, hi.x, s.rect_size.x * k * ax, s.draw_offset.x * k * ax, s.draw_size.x * k * ax, s.border[0] * k, s.border[2] * k, xs);
	axis(lo.y, hi.y, s.rect_size.y * k * ay, s.draw_offset.y * k * ay, s.draw_size.y * k * ay, s.border[1] * k, s.border[3] * k, ys);
	Vec2 d = uv_hi - uv_lo;
	for (const Seg &y : ys)
		for (const Seg &x : xs)
			draw_rect(m, { x.a, y.a }, { x.b, y.b }, { uv_lo.x + d.x * x.f0, uv_lo.y + d.y * y.f0 },
				{ uv_lo.x + d.x * x.f1, uv_lo.y + d.y * y.f1 }, c.argb());
}

void corner_uvs(const Rect &frame, uint32_t flags, int sub, float out[8])
{
	// Unity uv rect (v up) to the four corners BL, BR, TL, TR, flipped and rotated as the tile is, v down.
	float x0 = frame.x0, y0 = frame.y0, x1 = frame.x1, y1 = frame.y1;
	if (flags & 0x80000000u)
		std::swap(y0, y1);
	if (flags & 0x40000000u)
		std::swap(x0, x1);
	Vec2 uv[4];
	if (flags & 0x20000000u) {
		uv[0] = { x1, y0 };
		uv[1] = { x1, y1 };
		uv[2] = { x0, y0 };
		uv[3] = { x0, y1 };
	} else {
		uv[0] = { x0, y0 };
		uv[1] = { x1, y0 };
		uv[2] = { x0, y1 };
		uv[3] = { x1, y1 };
	}
	if (sub >= 0 && sub < 4) {
		Vec2 c = uv[sub];
		for (int i = 0; i < 4; i++)
			if (i != sub)
				uv[i] = (uv[i] + c) * 0.5f;
	}
	for (int i = 0; i < 4; i++) {
		out[i * 2] = uv[i].x;
		out[i * 2 + 1] = 1 - uv[i].y;
	}
}

void draw_tilemap(Scene &sc, Tilemap *tm, const Affine &view, const Rect &cam_rect, Vec2 cam_pos)
{
	if (!tm->visible)
		return;
	int tex = sc.texture_handle(tm->texture);
	if (!tex)
		return;
	Color c = tm->tint * tm->material.color;
	uint32_t argb = c.argb();
	batch.use(tex, blend_of(tm->material), Shade::Textured);
	Affine w = tm->go->world();
	if (tm->parallax.x != 1 || tm->parallax.y != 1) {
		w.tx += cam_pos.x * (1 - tm->parallax.x);
		w.ty += cam_pos.y * (1 - tm->parallax.y);
	}
	Affine inv = w.inverse();
	// The camera's view in the tilemap's space, for culling.
	Vec2 a = inv.apply({ cam_rect.x0, cam_rect.y0 }), b = inv.apply({ cam_rect.x1, cam_rect.y1 });
	Vec2 c2 = inv.apply({ cam_rect.x0, cam_rect.y1 }), d = inv.apply({ cam_rect.x1, cam_rect.y0 });
	Rect view_local { std::min({ a.x, b.x, c2.x, d.x }) - 1, std::min({ a.y, b.y, c2.y, d.y }) - 1,
		std::max({ a.x, b.x, c2.x, d.x }) + 1, std::max({ a.y, b.y, c2.y, d.y }) + 1 };
	Affine m = view * w;
	float t = g_time.time;
	for (const auto &q : tm->quads) {
		if (q.p1.x < view_local.x0 || q.p0.x > view_local.x1 || q.p1.y < view_local.y0 || q.p0.y > view_local.y1)
			continue;
		float uvs[8];
		const float *uv = q.uv;
		if (q.anim >= 0 && q.anim < (int)tm->anims.size()) {
			const auto &an = tm->anims[q.anim];
			if (!an.frames.empty()) {
				int f = (int)(t * an.fps) % (int)an.frames.size();
				corner_uvs(an.frames[f], q.flags, q.sub, uvs);
				uv = uvs;
			}
		}
		Vec2 p[4] = { m.apply({ q.p0.x, q.p1.y }), m.apply({ q.p1.x, q.p1.y }), m.apply({ q.p0.x, q.p0.y }),
			m.apply({ q.p1.x, q.p0.y }) };
		// uv order: BL, BR, TL, TR
		Vec2 u[4] = { { uv[4], uv[5] }, { uv[6], uv[7] }, { uv[0], uv[1] }, { uv[2], uv[3] } };
		batch.quad(p, u, argb);
	}
}

void draw_particles(Scene &sc, ParticleSystem *ps, const Affine &view)
{
	if (ps->particles.empty())
		return;
	Affine m = ps->settings.world_space ? view : view * ps->go->world();
	for (const auto &p : ps->particles) {
		float life = 1 - p.life / p.max_life;
		Color c = p.color * ps->material.color;
		if (!ps->settings.fade.empty()) {
			const auto &f = ps->settings.fade;
			float x = life * (f.size() - 1);
			size_t i = std::min((size_t)x, f.size() - 1);
			size_t j = std::min(i + 1, f.size() - 1);
			c = c * Color::lerp(f[i], f[j], x - (float)i);
		}
		float size = p.size * (ps->settings.size_over_life ? 1 - life : 1);
		int sprite = p.sprite;
		int tex;
		Vec2 uv_lo { 0, 1 }, uv_hi { 1, 0 };
		if (sprite >= 0 && sprite < (int)sc.sprites.size()) {
			tex = sc.texture_handle(sc.sprites[sprite].texture);
			sprite_uv(sc.sprites[sprite], uv_lo, uv_hi);
		} else if (ps->material.texture >= 0) {
			tex = sc.texture_handle(ps->material.texture);
		} else {
			tex = white();
		}
		if (!tex)
			continue;
		batch.use(tex, blend_of(ps->material), Shade::Textured);
		float h = size * 0.5f;
		Affine pm = m * Affine::trs(p.pos, p.rot * RAD2DEG, { 1, 1 });
		draw_rect(pm, { -h, -h }, { h, h }, uv_lo, uv_hi, c.argb());
	}
}

void draw_trail(TrailRenderer *tr, const Affine &view)
{
	if (tr->points.size() < 2)
		return;
	batch.use(white(), blend_of(tr->material), Shade::Textured);
	float now = g_time.time;
	for (size_t i = 0; i + 1 < tr->points.size(); i++) {
		auto &a = tr->points[i], &b = tr->points[i + 1];
		Vec2 d = (b.p - a.p).normalized().perp();
		float ta = clamp01((now - a.t) / tr->time), tb = clamp01((now - b.t) / tr->time);
		float wa = tr->width * (1 - ta) * 0.5f, wb = tr->width * (1 - tb) * 0.5f;
		Color ca = Color::lerp(tr->c1, tr->c0, 1 - ta), cb = Color::lerp(tr->c1, tr->c0, 1 - tb);
		Vec2 p[4] = { view.apply(a.p + d * wa), view.apply(b.p + d * wb), view.apply(a.p - d * wa), view.apply(b.p - d * wb) };
		Vec2 uv[4] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 1 } };
		Vertex v[4];
		uint32_t col[4] = { ca.argb(), cb.argb(), ca.argb(), cb.argb() };
		for (int k = 0; k < 4; k++)
			v[k] = { p[k].x, p[k].y, uv[k].x, uv[k].y, col[k] };
		batch.verts.insert(batch.verts.end(), { v[0], v[1], v[2], v[2], v[1], v[3] });
	}
}

} // namespace

// ------------------------------------------------------------------------------------------------- text

std::u32string utf8_decode(const std::string &s)
{
	std::u32string out;
	for (size_t i = 0; i < s.size();) {
		uint8_t c = (uint8_t)s[i];
		uint32_t cp;
		int n;
		if (c < 0x80) {
			cp = c;
			n = 1;
		} else if ((c >> 5) == 6) {
			cp = c & 0x1F;
			n = 2;
		} else if ((c >> 4) == 14) {
			cp = c & 0x0F;
			n = 3;
		} else {
			cp = c & 0x07;
			n = 4;
		}
		for (int k = 1; k < n && i + k < s.size(); k++)
			cp = (cp << 6) | ((uint8_t)s[i + k] & 0x3F);
		out.push_back(cp);
		i += n;
	}
	return out;
}

std::string strip_tags(const std::string &s)
{
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); i++) {
		if (s[i] == '<') {
			size_t e = s.find('>', i);
			if (e != std::string::npos && e - i < 40) {
				std::string tag = s.substr(i + 1, e - i - 1);
				if (tag == "br")
					out += '\n';
				i = e;
				continue;
			}
		}
		out += s[i];
	}
	// "\n" written out in the text as two characters is a line break in TMP.
	std::string r;
	for (size_t i = 0; i < out.size(); i++) {
		if (out[i] == '\\' && i + 1 < out.size() && out[i + 1] == 'n') {
			r += '\n';
			i++;
		} else {
			r += out[i];
		}
	}
	return r;
}

float text_scale(const Text &t, const Font &f, float size)
{
	return size / std::max(f.size, 0.001f) * f.scale * (t.world ? 0.1f : 1.0f);
}

static float advance(const Font &f, char32_t c, float scale, float spacing)
{
	if (const Font::Glyph *g = f.glyph(c))
		return g->adv * scale + spacing;
	if (c == ' ')
		return f.size * 0.25f * scale + spacing;
	return 0;
}

static void layout(const std::u32string &text, const Font &f, float scale, float spacing, float max_width, bool wrap,
	std::vector<TextLine> &lines)
{
	lines.clear();
	size_t line_start = 0;
	float width = 0;
	size_t last_space = std::string::npos;
	float width_at_space = 0;
	for (size_t i = 0; i < text.size(); i++) {
		char32_t c = text[i];
		if (c == '\n') {
			lines.push_back({ line_start, i, width });
			line_start = i + 1;
			width = 0;
			last_space = std::string::npos;
			continue;
		}
		float a = advance(f, c, scale, spacing);
		if (wrap && max_width > 0 && width + a > max_width && i > line_start && c != ' ') {
			if (last_space != std::string::npos && last_space > line_start) {
				lines.push_back({ line_start, last_space, width_at_space });
				line_start = last_space + 1;
				width = 0;
				for (size_t k = line_start; k < i; k++)
					width += advance(f, text[k], scale, spacing);
			} else {
				lines.push_back({ line_start, i, width });
				line_start = i;
				width = 0;
			}
			last_space = std::string::npos;
		}
		if (c == ' ') {
			last_space = i;
			width_at_space = width;
		}
		width += a;
	}
	lines.push_back({ line_start, text.size(), width });
}

void layout_text(const std::string &text, const Font &f, float scale, float spacing, float max_width, bool wrap,
	std::vector<TextLine> &lines)
{
	layout(utf8_decode(text), f, scale, spacing, max_width, wrap, lines);
}

// Draws text in a rect of local units through a transform to pixels.
static void draw_text(Scene &sc, const Text &t, const Rect &rect, const Affine &to_px, float alpha)
{
	if (t.font < 0 || t.font >= (int)sc.fonts.size())
		return;
	const Font &f = *sc.fonts[t.font];
	int tex = sc.texture_handle(f.texture);
	if (!tex)
		return;
	std::string s = strip_tags(t.text);
	if (t.style & 16)
		for (auto &ch : s)
			ch = (char)toupper((unsigned char)ch);
	else if (t.style & 8)
		for (auto &ch : s)
			ch = (char)tolower((unsigned char)ch);
	std::u32string text = utf8_decode(s);
	if (text.empty())
		return;
	float size = t.size;
	float width = rect.x1 - rect.x0, height = rect.y1 - rect.y0;
	std::vector<TextLine> lines;
	float scale = 0, line_h = 0, spacing = 0;
	for (int iter = 0; iter < 12; iter++) {
		scale = text_scale(t, f, size);
		spacing = t.char_spacing * 0.01f * size * (t.world ? 0.1f : 1.0f);
		line_h = (f.line > 0 ? f.line : f.size * 1.2f) * scale + t.line_spacing * 0.01f * size * (t.world ? 0.1f : 1.0f);
		layout(text, f, scale, spacing, width, t.wrap, lines);
		if (!t.auto_size)
			break;
		float widest = 0;
		for (auto &l : lines)
			widest = std::max(widest, l.width);
		if ((lines.size() * line_h <= height + 0.01f && widest <= width + 0.01f) || size <= t.min_size)
			break;
		size = std::max(t.min_size, size * 0.9f);
	}
	float ascent = (f.ascent > 0 ? f.ascent : f.size * 0.8f) * scale;
	float descent = std::fabs(f.descent) * scale;
	float block = (lines.size() - 1) * line_h + ascent + descent;
	float top;
	if (t.valign & 256)
		top = rect.y1;
	else if (t.valign & 1024)
		top = rect.y0 + block;
	else
		top = (rect.y0 + rect.y1) * 0.5f + block * 0.5f;
	Color c = t.color;
	c.a *= alpha;
	uint32_t argb = c.argb();
	batch.use(tex, Blend::Alpha, f.sdf ? Shade::DistanceField : Shade::Textured);
	const TextureInfo &ti = sc.textures[f.texture];
	float aw = (float)std::max(ti.w, 1), ah = (float)std::max(ti.h, 1);
	float pad = f.pad * 0.5f;
	float baseline = top - ascent;
	for (auto &line : lines) {
		float x;
		if (t.align & 1)
			x = rect.x0;
		else if (t.align & 4)
			x = rect.x1 - line.width;
		else
			x = (rect.x0 + rect.x1) * 0.5f - line.width * 0.5f;
		for (size_t i = line.begin; i < line.end; i++) {
			char32_t ch = text[i];
			const Font::Glyph *g = f.glyph(ch);
			if (!g) {
				x += advance(f, ch, scale, spacing);
				continue;
			}
			if (g->w > 0 && g->h > 0) {
				float gx0 = x + (g->bx - pad) * scale, gy1 = baseline + (g->by + pad) * scale;
				float gx1 = gx0 + (g->w + pad * 2) * scale, gy0 = gy1 - (g->h + pad * 2) * scale;
				Vec2 uv_lo { (g->x - pad) / aw, 1 - (g->y - pad) / ah };
				Vec2 uv_hi { (g->x + g->w + pad) / aw, 1 - (g->y + g->h + pad) / ah };
				draw_rect(to_px, { gx0, gy0 }, { gx1, gy1 }, uv_lo, uv_hi, argb);
			}
			x += g->adv * scale + spacing;
		}
		baseline -= line_h;
	}
}

// ------------------------------------------------------------------------------------------------- UI

namespace {

struct UiContext {
	Scene *scene;
	float H;
	bool world;
	Affine view;
	float ref_ppu = 100; // world canvases: world to pixels
};

Affine ui_to_px(const UiContext &ctx, const GameObject *g)
{
	Affine u = ui_transform(g);
	if (ctx.world)
		return ctx.view * u;
	// Canvas pixels are y up from the bottom; the frame's are y down from the top.
	return Affine { 1, 0, 0, -1, 0, ctx.H } * u;
}

void draw_image(const UiContext &ctx, Image *img, float alpha)
{
	Scene &sc = *ctx.scene;
	Rect r = rect_of(img->go);
	Color c = img->color * img->material.color;
	c.a *= alpha;
	if (c.a <= 0.001f)
		return;
	Affine m = ui_to_px(ctx, img->go);
	int tex;
	Vec2 uv_lo { 0, 1 }, uv_hi { 1, 0 };
	const Sprite *s = nullptr;
	if (img->raw_texture >= 0) {
		tex = sc.texture_handle(img->raw_texture);
	} else if (img->sprite >= 0 && img->sprite < (int)sc.sprites.size()) {
		s = &sc.sprites[img->sprite];
		tex = sc.texture_handle(s->texture);
		sprite_uv(*s, uv_lo, uv_hi);
	} else {
		tex = white();
	}
	if (!tex)
		return;
	batch.use(tex, blend_of(img->material), Shade::Textured);
	Vec2 lo { r.x0, r.y0 }, hi { r.x1, r.y1 };
	if (s && img->preserve_aspect && (img->image_type == 0 || img->image_type == 3) && s->draw_size.x > 0 && s->draw_size.y > 0) {
		float aspect = s->draw_size.x / s->draw_size.y;
		float w = hi.x - lo.x, h = hi.y - lo.y;
		if (w / h > aspect) {
			float nw = h * aspect;
			lo.x += (w - nw) * img->go->rect.pivot.x;
			hi.x = lo.x + nw;
		} else {
			float nh = w / aspect;
			lo.y += (h - nh) * img->go->rect.pivot.y;
			hi.y = lo.y + nh;
		}
	}
	if (s && img->image_type == 1 && (s->border[0] + s->border[1] + s->border[2] + s->border[3]) > 0) {
		// Sliced: Image.pixelsPerUnit = sprite ppu * multiplier / the canvas's reference pixels per unit.
		float mult = img->ppu_multiplier > 0 ? img->ppu_multiplier : 1;
		// A band sliced only across (Alfredo's shop tongue: borders left and right, none top and bottom, aspect kept)
		// keeps the sprite's own thickness, centred in the rect, instead of stretching to the rect's height.
		if (img->preserve_aspect && s->border[1] == 0 && s->border[3] == 0 && s->rect_size.y > 0) {
			float th = s->rect_size.y * ctx.ref_ppu / (s->ppu * mult), h = hi.y - lo.y;
			if (th < h) {
				lo.y += (h - th) * 0.5f;
				hi.y = lo.y + th;
			}
		}
		if (img->material.name == "SpriteParticle" && img->go->name.find("elector") != std::string::npos) {
			// The menus' selector frames (SpriteParticle material): the button's shape lit white over it, blinking
			// with the animator's alpha, the name under it left as it is.
			batch.use(tex, Blend::Additive, Shade::Textured);
			Color w(1, 1, 1, c.a * 0.55f);
			draw_sliced(m, *s, lo, hi, ctx.ref_ppu / (s->ppu * mult), w.argb());
			return;
		}
		draw_sliced(m, *s, lo, hi, ctx.ref_ppu / (s->ppu * mult), c.argb());
		return;
	}
	if (s && img->image_type == 2 && s->draw_size.x > 0 && s->draw_size.y > 0) {
		// Tiled, as UnityEngine.UI.Image: whole tiles from the rect's bottom-left corner, cut at the top and right,
		// each the sprite's size in canvas units (Image.pixelsPerUnit as for sliced).
		float mult = img->ppu_multiplier > 0 ? img->ppu_multiplier : 1;
		float k = ctx.ref_ppu / (s->ppu * mult);
		Vec2 cell { s->draw_size.x * k, s->draw_size.y * k };
		if (cell.x < 0.5f || cell.y < 0.5f || (hi.x - lo.x) / cell.x * (hi.y - lo.y) / cell.y > 20000) {
			draw_rect(m, lo, hi, uv_lo, uv_hi, c.argb());
			return;
		}
		for (float y = lo.y; y < hi.y - 1e-4f; y += cell.y) {
			float y1 = std::min(y + cell.y, hi.y), fy = (y1 - y) / cell.y;
			for (float x = lo.x; x < hi.x - 1e-4f; x += cell.x) {
				float x1 = std::min(x + cell.x, hi.x), fx = (x1 - x) / cell.x;
				Vec2 u1 { uv_lo.x + (uv_hi.x - uv_lo.x) * fx, uv_lo.y + (uv_hi.y - uv_lo.y) * fy };
				draw_rect(m, { x, y }, { x1, y1 }, uv_lo, u1, c.argb());
			}
		}
		return;
	}
	if (img->image_type == 3 && img->fill_amount < 1) {
		float a = clamp01(img->fill_amount);
		if (a <= 0)
			return;
		if (img->fill_method == 0) { // horizontal
			if (img->fill_origin == 0) {
				float x = lo.x + (hi.x - lo.x) * a;
				draw_rect(m, lo, { x, hi.y }, uv_lo, { uv_lo.x + (uv_hi.x - uv_lo.x) * a, uv_hi.y }, c.argb());
			} else {
				float x = hi.x - (hi.x - lo.x) * a;
				draw_rect(m, { x, lo.y }, hi, { uv_hi.x - (uv_hi.x - uv_lo.x) * a, uv_lo.y }, uv_hi, c.argb());
			}
			return;
		}
		if (img->fill_method == 1) { // vertical
			if (img->fill_origin == 0) {
				float y = lo.y + (hi.y - lo.y) * a;
				draw_rect(m, lo, { hi.x, y }, uv_lo, { uv_hi.x, uv_lo.y + (uv_hi.y - uv_lo.y) * a }, c.argb());
			} else {
				float y = hi.y - (hi.y - lo.y) * a;
				draw_rect(m, { lo.x, y }, hi, { uv_lo.x, uv_hi.y - (uv_hi.y - uv_lo.y) * a }, uv_hi, c.argb());
			}
			return;
		}
		// Radial fills: a fan of triangles from the centre.
		Vec2 cen = (lo + hi) * 0.5f, ucen = (uv_lo + uv_hi) * 0.5f;
		int steps = std::max(2, (int)(48 * a));
		float start = img->fill_method == 4 ? PI * 0.5f : 0;
		float dir = img->fill_clockwise ? -1.0f : 1.0f;
		auto point = [&](float ang, Vec2 &p, Vec2 &uv) {
			Vec2 d { std::cos(ang), std::sin(ang) };
			float k = 1.0f / std::max(std::fabs(d.x), std::fabs(d.y));
			Vec2 q = d * k; // on the unit square
			p = { cen.x + q.x * (hi.x - lo.x) * 0.5f, cen.y + q.y * (hi.y - lo.y) * 0.5f };
			uv = { ucen.x + q.x * (uv_hi.x - uv_lo.x) * 0.5f, ucen.y + q.y * (uv_hi.y - uv_lo.y) * 0.5f };
		};
		Vec2 pc = m.apply(cen);
		for (int i = 0; i < steps; i++) {
			float a0 = start + dir * 2 * PI * a * i / steps, a1 = start + dir * 2 * PI * a * (i + 1) / steps;
			Vec2 p0, p1, u0, u1;
			point(a0, p0, u0);
			point(a1, p1, u1);
			p0 = m.apply(p0);
			p1 = m.apply(p1);
			uint32_t col = c.argb();
			batch.verts.push_back({ pc.x, pc.y, ucen.x, ucen.y, col });
			batch.verts.push_back({ p0.x, p0.y, u0.x, u0.y, col });
			batch.verts.push_back({ p1.x, p1.y, u1.x, u1.y, col });
		}
		return;
	}
	draw_rect(m, lo, hi, uv_lo, uv_hi, c.argb());
}

void draw_ui_tree(const UiContext &ctx, GameObject *g, float alpha)
{
	if (g->destroyed || !g->active_self)
		return;
	if (auto *cg = g->get<CanvasGroup>())
		alpha *= cg->alpha;
	if (alpha <= 0.001f)
		return;
	bool masked = false;
	if (Component *mask = g->get("Mask"); mask && mask->enabled) {
		masked = true;
	} else if (Component *rm = g->get("RectMask2D"); rm && rm->enabled) {
		masked = true;
	}
	if (masked) {
		batch.flush();
		Rect r = rect_of(g);
		Affine m = ui_to_px(ctx, g);
		Vec2 a = m.apply({ r.x0, r.y0 }), b = m.apply({ r.x1, r.y1 });
		platform::set_scissor(true, (int)std::min(a.x, b.x), (int)std::min(a.y, b.y), (int)std::fabs(b.x - a.x),
			(int)std::fabs(b.y - a.y));
	}
	for (auto &c : g->components) {
		if (!c->enabled)
			continue;
		if (auto *img = dynamic_cast<Image *>(c.get())) {
			if (masked && g->get("Mask") && !g->get("Mask")->data)
				continue;
			bool show_mask_graphic = true;
			if (masked) {
				if (Component *mk = g->get("Mask"))
					show_mask_graphic = mk->data ? (*mk->data)["f"]["m_ShowMaskGraphic"].b(true) : true;
			}
			if (show_mask_graphic)
				draw_image(ctx, img, alpha);
		} else if (auto *t = dynamic_cast<Text *>(c.get())) {
			draw_text(*ctx.scene, *t, rect_of(g), ui_to_px(ctx, g), alpha);
		}
	}
	for (size_t i = 0; i < g->children.size(); i++)
		draw_ui_tree(ctx, g->children[i], alpha);
	if (masked) {
		batch.flush();
		platform::set_scissor(false, 0, 0, 0, 0);
	}
}

} // namespace

// ------------------------------------------------------------------------------------------------- the frame

void render_scene(Scene &sc)
{
	Camera *cam = Camera::main();
	Color clear = cam ? cam->background : Color(0, 0, 0, 1);
	clear.a = 1;
	(void)clear;
	if (cam) {
		Affine view = cam->world_to_screen();
		Rect vr = cam->view_rect();
		Vec2 cam_pos = cam->go->position();
		std::vector<Item> items;
		size_t seq = 0;
		for (auto &o : sc.objects) {
			if (o->destroyed || !o->active_in_hierarchy())
				continue;
			bool in_canvas = o->is_rect;
			for (auto &c : o->components) {
				if (!c->enabled)
					continue;
				if (auto *r = dynamic_cast<Renderer *>(c.get())) {
					if (dynamic_cast<SpriteMask *>(r))
						continue;
					if (auto *sr = dynamic_cast<SpriteRenderer *>(r)) {
						if (sr->sprite < 0)
							continue;
						Rect b = sr->bounds();
						if (!b.overlaps({ vr.x0 - 0.5f, vr.y0 - 0.5f, vr.x1 + 0.5f, vr.y1 + 0.5f }))
							continue;
					}
					items.push_back({ r, nullptr, o->world_z(), r->order, seq++ });
					items.back().tile = dynamic_cast<Tilemap *>(r) != nullptr;
				} else if (auto *t = dynamic_cast<Text *>(c.get())) {
					// A TextMeshProUGUI outside any canvas (the crystal "+N" over what gave them) is world text.
					if (!in_canvas || !canvas_of(o.get())) {
						t->world = true;
						items.push_back({ nullptr, t, o->world_z(), t->order, seq++ });
					}
				}
			}
		}
		// A Screen Space - Camera canvas sorts with the sprites by its sorting order, at its plane distance: the
		// combo tutorial's black screen (order 11) darkens the level but not Mombo, the monsters and Thoma.
		for (auto &o : sc.objects) {
			if (o->destroyed || !o->active_in_hierarchy())
				continue;
			if (auto *cv = o->get<Canvas>(); cv && cv->enabled && cv->render_mode == 1 && cv->camera &&
				!canvas_of(o->parent ? o->parent : nullptr))
				items.push_back({ nullptr, nullptr, cam->go->world_z() + cv->plane_distance, cv->sort_order, seq++, cv });
		}
		std::stable_sort(items.begin(), items.end(), [](const Item &a, const Item &b) {
			int la = a.r ? a.r->sorting_layer : 0, lb = b.r ? b.r->sorting_layer : 0;
			if (la != lb)
				return la < lb;
			if (a.order != b.order)
				return a.order < b.order;
			if (a.z != b.z)
				return a.z > b.z; // farther from the camera (larger z) first
			// Unity leaves a full tie to its batching, which draws a level's tilemap over the decoration sprites that share
			// its order: the grass tufts left inside a wall (tdm_p_CarefulFall) stay hidden behind it.
			if (a.tile != b.tile)
				return b.tile;
			return a.seq < b.seq;
		});
		for (auto &it : items) {
			if (it.canvas) {
				batch.flush();
				UiContext ui { &sc, (float)platform::screen_height(), false, {} };
				ui.ref_ppu = it.canvas->ref_ppu;
				draw_ui_tree(ui, it.canvas->go, 1);
				batch.flush();
				continue;
			}
			if (it.text) {
				// TextMeshPro in the world: its RectTransform-less rect is the text container size around the object.
				Text *t = it.text;
				Vec2 sz = t->go->is_rect ? t->go->rect.size : Vec2(20, 5);
				Vec2 pv = t->go->is_rect ? t->go->rect.pivot : Vec2(0.5f, 0.5f);
				Rect r { -sz.x * pv.x, -sz.y * pv.y, sz.x * (1 - pv.x), sz.y * (1 - pv.y) };
				draw_text(sc, *t, r, view * t->go->world(), 1);
				continue;
			}
			Renderer *r = it.r;
			if (auto *sr = dynamic_cast<SpriteRenderer *>(r))
				draw_sprite_renderer(sc, sr, view);
			else if (auto *tm = dynamic_cast<Tilemap *>(r))
				draw_tilemap(sc, tm, view, vr, cam_pos);
			else if (auto *ps = dynamic_cast<ParticleSystem *>(r))
				draw_particles(sc, ps, view);
			else if (auto *tr = dynamic_cast<TrailRenderer *>(r))
				draw_trail(tr, view);
		}
		batch.flush();
	}

	// Canvases: world-space ones through the camera, then the screen-space ones by sort order.
	std::vector<Canvas *> canvases;
	for (auto &o : sc.objects) {
		if (o->destroyed || !o->active_in_hierarchy())
			continue;
		if (auto *cv = o->get<Canvas>(); cv && cv->enabled && !canvas_of(o->parent ? o->parent : nullptr) &&
			!(cam && cv->render_mode == 1 && cv->camera))
			canvases.push_back(cv);
	}
	std::stable_sort(canvases.begin(), canvases.end(), [](Canvas *a, Canvas *b) {
		if ((a->render_mode == 2) != (b->render_mode == 2))
			return a->render_mode == 2;
		return a->sort_order < b->sort_order;
	});
	UiContext ctx { &sc, (float)platform::screen_height(), false, {} };
	for (Canvas *cv : canvases) {
		ctx.world = cv->render_mode == 2;
		ctx.ref_ppu = cv->ref_ppu;
		if (ctx.world) {
			if (!cam)
				continue;
			ctx.view = cam->world_to_screen();
		}
		draw_ui_tree(ctx, cv->go, 1);
		batch.flush();
	}
}

} // namespace mq
