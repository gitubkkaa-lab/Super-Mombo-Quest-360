// The PC build: a software rasterizer into a 1280x720 frame, input from a script, screenshots as PNG.
// It exists so the game can be run and looked at without a console:
//   mombo_pc --data <port/data> --frames 600 --shot 120,300 --input "0:right;60:a+right;90:"
// Input script: "<frame>:<buttons>" entries, buttons joined by '+': a b x y lb rb lt rt start back up down left right
// (d-pad and left stick).

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <thread>

#include "platform.h"
#include "png.h"

namespace mq::platform {

namespace {

constexpr int W = 1280, H = 720;

struct Texture {
	int w = 0, h = 0;
	bool linear = false, wrap = false;
	std::vector<uint32_t> px;
};

std::vector<uint32_t> frame(W *H);
std::vector<Texture> textures(1);
std::vector<int> free_ids;
bool scissor_on = false;
int sx0 = 0, sy0 = 0, sx1 = W, sy1 = H;

int frame_number = 0;
int frame_limit = 600;
std::set<int> shots;
std::map<int, uint32_t> input_script;
std::string shot_prefix = "shot";
std::string root = "data";
bool every_frame_shot = false;
int shot_every = 0;

uint32_t parse_buttons(const std::string &spec, float &lx, float &ly)
{
	uint32_t b = 0;
	size_t start = 0;
	lx = ly = 0;
	while (start <= spec.size()) {
		size_t end = spec.find('+', start);
		if (end == std::string::npos)
			end = spec.size();
		std::string t = spec.substr(start, end - start);
		if (t == "a") b |= PAD_A;
		else if (t == "b") b |= PAD_B;
		else if (t == "x") b |= PAD_X;
		else if (t == "y") b |= PAD_Y;
		else if (t == "lb") b |= PAD_LB;
		else if (t == "rb") b |= PAD_RB;
		else if (t == "lt") b |= PAD_LT;
		else if (t == "rt") b |= PAD_RT;
		else if (t == "start") b |= PAD_START;
		else if (t == "back") b |= PAD_BACK;
		else if (t == "up") { b |= PAD_UP; ly = 1; }
		else if (t == "down") { b |= PAD_DOWN; ly = -1; }
		else if (t == "left") { b |= PAD_LEFT; lx = -1; }
		else if (t == "right") { b |= PAD_RIGHT; lx = 1; }
		start = end + 1;
	}
	return b;
}

std::map<int, std::string> input_spec;

inline uint32_t sample(const Texture &t, float u, float v)
{
	if (t.px.empty())
		return 0xFFFFFFFF;
	if (t.wrap) {
		u -= std::floor(u);
		v -= std::floor(v);
	}
	int x = (int)(u * t.w);
	int y = (int)(v * t.h);
	x = x < 0 ? 0 : (x >= t.w ? t.w - 1 : x);
	y = y < 0 ? 0 : (y >= t.h ? t.h - 1 : y);
	return t.px[(size_t)y * t.w + x];
}

inline uint32_t modulate(uint32_t a, uint32_t b)
{
	uint32_t r = 0;
	for (int s = 0; s < 32; s += 8) {
		uint32_t x = (a >> s) & 0xFF, y = (b >> s) & 0xFF;
		r |= ((x * y + 127) / 255) << s;
	}
	return r;
}

inline void blend_pixel(uint32_t &dst, uint32_t src, Blend mode)
{
	uint32_t sa = src >> 24;
	if (mode == Blend::Opaque) {
		dst = src | 0xFF000000u;
		return;
	}
	if (sa == 0 && mode != Blend::Multiply)
		return;
	uint32_t out = 0xFF000000u;
	for (int s = 0; s < 24; s += 8) {
		uint32_t sc = (src >> s) & 0xFF, dc = (dst >> s) & 0xFF, c;
		if (mode == Blend::Alpha)
			c = (sc * sa + dc * (255 - sa) + 127) / 255;
		else if (mode == Blend::Additive)
			c = dc + (sc * sa + 127) / 255;
		else
			c = (dc * sc + 127) / 255;
		out |= (c > 255 ? 255 : c) << s;
	}
	dst = out;
}

void raster(const Texture &tex, Blend blend, Shade shade, const Vertex &a, const Vertex &b, const Vertex &c)
{
	float minx = std::min({ a.x, b.x, c.x }), maxx = std::max({ a.x, b.x, c.x });
	float miny = std::min({ a.y, b.y, c.y }), maxy = std::max({ a.y, b.y, c.y });
	int x0 = std::max((int)std::floor(minx), sx0), x1 = std::min((int)std::ceil(maxx), sx1 - 1);
	int y0 = std::max((int)std::floor(miny), sy0), y1 = std::min((int)std::ceil(maxy), sy1 - 1);
	if (x0 > x1 || y0 > y1)
		return;
	float area = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
	if (std::fabs(area) < 1e-8f)
		return;
	float inv = 1.0f / area;
	auto channel = [](uint32_t col, int s) { return (float)((col >> s) & 0xFF); };
	bool flat_color = a.color == b.color && b.color == c.color;
	for (int y = y0; y <= y1; y++) {
		float py = y + 0.5f;
		for (int x = x0; x <= x1; x++) {
			float px = x + 0.5f;
			float w0 = ((b.x - px) * (c.y - py) - (b.y - py) * (c.x - px)) * inv;
			float w1 = ((c.x - px) * (a.y - py) - (c.y - py) * (a.x - px)) * inv;
			float w2 = 1.0f - w0 - w1;
			if (w0 < 0 || w1 < 0 || w2 < 0) {
				// Shared edges: include pixels exactly on an edge once enough for 2D sprites.
				if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f)
					continue;
			}
			float u = a.u * w0 + b.u * w1 + c.u * w2;
			float v = a.v * w0 + b.v * w1 + c.v * w2;
			uint32_t col;
			if (flat_color) {
				col = a.color;
			} else {
				col = 0;
				for (int s = 0; s < 32; s += 8) {
					float ch = channel(a.color, s) * w0 + channel(b.color, s) * w1 + channel(c.color, s) * w2;
					col |= (uint32_t)clampf(ch + 0.5f, 0, 255) << s;
				}
			}
			uint32_t texel = sample(tex, u, v);
			if (shade == Shade::DistanceField) {
				float d = (texel >> 24) / 255.0f;
				float alpha = clamp01((d - 0.42f) / 0.16f);
				texel = (uint32_t)(alpha * 255) << 24 | 0xFFFFFF;
			}
			blend_pixel(frame[(size_t)y * W + x], modulate(texel, col), blend);
		}
	}
}

} // namespace

void configure_pc(int argc, char **argv)
{
	for (int i = 1; i < argc; i++) {
		std::string a = argv[i];
		auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
		if (a == "--frames")
			frame_limit = atoi(next().c_str());
		else if (a == "--data")
			root = next();
		else if (a == "--out")
			shot_prefix = next();
		else if (a == "--every")
			shot_every = atoi(next().c_str());
		else if (a == "--shot") {
			std::string list = next();
			size_t s = 0;
			while (s < list.size()) {
				size_t e = list.find(',', s);
				if (e == std::string::npos)
					e = list.size();
				shots.insert(atoi(list.substr(s, e - s).c_str()));
				s = e + 1;
			}
		} else if (a == "--input") {
			std::string list = next();
			size_t s = 0;
			while (s < list.size()) {
				size_t e = list.find(';', s);
				if (e == std::string::npos)
					e = list.size();
				std::string entry = list.substr(s, e - s);
				size_t colon = entry.find(':');
				if (colon != std::string::npos)
					input_spec[atoi(entry.substr(0, colon).c_str())] = entry.substr(colon + 1);
				s = e + 1;
			}
		}
	}
}

int current_frame() { return frame_number; }
// Whether this frame is saved as a screenshot (the bots skip drawing the others).
bool frame_is_shot() { return shots.count(frame_number) || (shot_every > 0 && frame_number % shot_every == 0); }

bool init() { return true; }
void record_audio();
void write_recording();

void shutdown() { write_recording(); }
int screen_width() { return W; }
int screen_height() { return H; }

int create_texture(const uint32_t *pixels, int width, int height, bool linear, bool wrap)
{
	int id;
	if (!free_ids.empty()) {
		id = free_ids.back();
		free_ids.pop_back();
	} else {
		id = (int)textures.size();
		textures.emplace_back();
	}
	Texture &t = textures[id];
	t.w = width;
	t.h = height;
	t.linear = linear;
	t.wrap = wrap;
	t.px.assign(pixels, pixels + (size_t)width * height);
	return id;
}

void destroy_texture(int texture)
{
	if (texture <= 0 || texture >= (int)textures.size())
		return;
	textures[texture] = Texture();
	free_ids.push_back(texture);
}

bool begin_frame(Color clear)
{
	if (frame_number >= frame_limit)
		return false;
	uint32_t c = clear.argb() | 0xFF000000u;
	std::fill(frame.begin(), frame.end(), c);
	scissor_on = false;
	sx0 = sy0 = 0;
	sx1 = W;
	sy1 = H;
	return true;
}

void draw(int texture, Blend blend, Shade shade, const Vertex *vertices, int count)
{
	static Texture white;
	if (white.px.empty()) {
		white.w = white.h = 1;
		white.px.assign(1, 0xFFFFFFFF);
	}
	const Texture &t = texture > 0 && texture < (int)textures.size() ? textures[texture] : white;
	for (int i = 0; i + 2 < count; i += 3)
		raster(t, blend, shade, vertices[i], vertices[i + 1], vertices[i + 2]);
}

void set_scissor(bool enabled, int x, int y, int w, int h)
{
	scissor_on = enabled;
	if (enabled) {
		sx0 = std::max(0, x);
		sy0 = std::max(0, y);
		sx1 = std::min(W, x + w);
		sy1 = std::min(H, y + h);
	} else {
		sx0 = sy0 = 0;
		sx1 = W;
		sy1 = H;
	}
}

void end_frame()
{
	if (shots.count(frame_number) || (shot_every > 0 && frame_number % shot_every == 0)) {
		char name[512];
		snprintf(name, sizeof name, "%s_%05d.png", shot_prefix.c_str(), frame_number);
		png_write(name, frame.data(), W, H);
		log("pc: wrote %s", name);
	}
	record_audio();
	frame_number++;
}

Pad read_pad(int index)
{
	Pad p;
	if (index != 0)
		return p;
	p.connected = true;
	std::string spec;
	for (auto &kv : input_spec) {
		if (kv.first <= frame_number)
			spec = kv.second;
		else
			break;
	}
	p.buttons = parse_buttons(spec, p.lx, p.ly);
	if (p.buttons & PAD_LT)
		p.lt = 1;
	if (p.buttons & PAD_RT)
		p.rt = 1;
	return p;
}

void rumble(int, float, float) {}

// MQ_GAMERTAG=name: signed in as name; MQ_GAMERTAG=-: nobody, and the sign-in panel signs "Tester" in a second
// after it opens.
static double signin_at = 0;
static std::string pc_tag;
bool accounts() { return std::getenv("MQ_GAMERTAG") != nullptr; }
std::string gamertag()
{
	const char *t = std::getenv("MQ_GAMERTAG");
	if (!t)
		return "";
	if (pc_tag.empty() && std::strcmp(t, "-") != 0)
		pc_tag = t;
	if (pc_tag.empty() && signin_at > 0 && seconds() >= signin_at)
		pc_tag = "Tester";
	return pc_tag;
}
void show_signin()
{
	if (signin_at == 0 || seconds() > signin_at)
		signin_at = seconds() + 1;
}
bool system_ui_open() { return signin_at > 0 && pc_tag.empty() && seconds() < signin_at; }

int worker_count()
{
	unsigned n = std::thread::hardware_concurrency();
	return n > 1 ? (int)std::min(n - 1, 4u) : 0;
}
void worker_started(int) {}

bool read_file(const std::string &path, std::vector<uint8_t> &out)
{
	std::string full = root + "/" + path;
	FILE *f = fopen(full.c_str(), "rb");
	if (!f)
		return false;
	fseek(f, 0, SEEK_END);
	long n = ftell(f);
	fseek(f, 0, SEEK_SET);
	out.resize(n > 0 ? (size_t)n : 0);
	bool ok = n <= 0 || fread(out.data(), 1, (size_t)n, f) == (size_t)n;
	fclose(f);
	return ok;
}

bool write_file(const std::string &path, const void *data, size_t size)
{
	std::string full = root + "/" + path;
	std::error_code ec; // the save folder is made on the first save
	std::filesystem::create_directories(std::filesystem::path(full).parent_path(), ec);
	FILE *f = fopen(full.c_str(), "wb");
	if (!f)
		return false;
	bool ok = fwrite(data, 1, size, f) == size;
	fclose(f);
	return ok;
}

std::string data_root() { return root; }

std::string language_code()
{
	// MQ_LANG overrides the locale (LANG=pt_BR.UTF-8 gives "pt").
	const char *l = std::getenv("MQ_LANG");
	if (!l || !*l)
		l = std::getenv("LANG");
	return l && std::strlen(l) >= 2 ? std::string(l, 2) : std::string();
}

double seconds()
{
	// The PC build runs on a fixed clock so its runs repeat: 60 frames a second.
	return frame_number / 60.0;
}

AudioCallback audio_cb = nullptr;
void *audio_user = nullptr;
std::vector<int16_t> audio_rec; // MQ_AUDIO_WAV: the mix of the run, written at shutdown

void set_audio_callback(AudioCallback callback, void *user)
{
	audio_cb = callback;
	audio_user = user;
}

// Pulls a frame's worth of the mix (800 frames at 60 fps), as the console's feeder thread would.
void record_audio()
{
	if (!audio_cb || !std::getenv("MQ_AUDIO_WAV"))
		return;
	float buf[800 * 2];
	audio_cb(buf, 800, audio_user);
	for (float s : buf)
		audio_rec.push_back((int16_t)(s * 32767));
}

void write_recording()
{
	const char *path = std::getenv("MQ_AUDIO_WAV");
	if (!path || audio_rec.empty())
		return;
	FILE *f = std::fopen(path, "wb");
	if (!f)
		return;
	auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
	auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
	uint32_t bytes = (uint32_t)(audio_rec.size() * 2);
	std::fwrite("RIFF", 1, 4, f);
	u32(36 + bytes);
	std::fwrite("WAVEfmt ", 1, 8, f);
	u32(16);
	u16(1);
	u16(2);
	u32(48000);
	u32(48000 * 4);
	u16(4);
	u16(16);
	std::fwrite("data", 1, 4, f);
	u32(bytes);
	std::fwrite(audio_rec.data(), 2, audio_rec.size(), f);
	std::fclose(f);
}

} // namespace mq::platform
