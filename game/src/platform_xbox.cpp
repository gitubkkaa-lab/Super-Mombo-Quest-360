// The Xbox 360 build, on xsdk: Xenos draws the game's triangles from a vertex ring in GPU memory, the controller comes
// through XAM, and audio goes to the kernel's render driver from a feeder thread.

#include <cstring>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <mutex>

#include "mombo_shaders.h"
#include "platform.h"
#include "xsdk/audio.h"
#include "xsdk/gpu.h"
#include "xsdk/kernel.h"
#include "xsdk/log.h"
#include "xsdk/present.h"
#include "xsdk/shader.h"
#include "xsdk/splash.h"
#include "xsdk/texture.h"
#include "xsdk/thread.h"
#include "xsdk/xam.h"

namespace mq::platform {

namespace {

constexpr uint32_t BUFFERS = 2;
constexpr uint32_t SWAP_INTERVAL = 1;
constexpr uint32_t BEGIN_TIMEOUT_MS = 5000;
constexpr uint32_t FENCE_TIMEOUT_MS = 1000;
// Two halves of vertex memory, one per frame in flight; each holds 64k quads' worth of triangles.
constexpr uint32_t VERTEX_FLOATS = 8;
constexpr uint32_t VERTEX_BYTES = VERTEX_FLOATS * 4;
constexpr uint32_t HALF_VERTICES = 6 * 65536;
constexpr uint32_t HALF_BYTES = HALF_VERTICES * VERTEX_BYTES;
// A draw takes at most this many vertices, under the 65535 a draw allows.
constexpr uint32_t DRAW_MAX_VERTICES = 65532;

struct Texture {
	bool used = false;
	XsdkTexture tex;
	XsdkSamplerState sampler;
};

uint32_t width = 1280, height = 720;
uint32_t frame_address = 0;
XsdkShader vertex_shader, pixel_shader, sdf_shader;
XsdkBlendState blend_states[4];
volatile uint32_t *vertex_memory = nullptr;
uint32_t half_fence[2] = { 0, 0 };
uint32_t half = 0, cursor = 0;
uint32_t clear_argb = 0xFF000000;
std::vector<Texture> textures(2);
int white_texture = 0;
Shade bound_shade = Shade::Textured;
bool frame_open = false;

const XsdkVertexElement layout[] = {
	{ .usage = XSDK_USAGE_POSITION, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 0 },
	{ .usage = XSDK_USAGE_COLOR, .format = XSDK_VERTEX_FLOAT4, .offset_bytes = 8 },
	{ .usage = XSDK_USAGE_TEXCOORD, .format = XSDK_VERTEX_FLOAT2, .offset_bytes = 24 },
};

void set_draw_state()
{
	xsdk_gpu_set_target(width, height);
	if (bound_shade == Shade::DistanceField) {
		xsdk_gpu_set_shaders(&vertex_shader, &sdf_shader);
		xsdk_built_shader_set_literals(&sprite_vert);
		xsdk_built_shader_set_literals(&sdf_frag);
	} else {
		xsdk_gpu_set_shaders(&vertex_shader, &pixel_shader);
		xsdk_built_shader_set_literals(&sprite_vert);
		xsdk_built_shader_set_literals(&sprite_frag);
	}
}

void make_blends()
{
	XsdkBlend alpha = { XSDK_BLEND_SRC_ALPHA, XSDK_BLEND_ONE_MINUS_SRC_ALPHA, XSDK_BLEND_OP_ADD, XSDK_BLEND_ONE,
		XSDK_BLEND_ONE_MINUS_SRC_ALPHA, XSDK_BLEND_OP_ADD, XSDK_WRITE_ALL, false };
	XsdkBlend additive = { XSDK_BLEND_SRC_ALPHA, XSDK_BLEND_ONE, XSDK_BLEND_OP_ADD, XSDK_BLEND_ZERO, XSDK_BLEND_ONE,
		XSDK_BLEND_OP_ADD, XSDK_WRITE_ALL, false };
	XsdkBlend multiply = { XSDK_BLEND_DST_COLOR, XSDK_BLEND_ZERO, XSDK_BLEND_OP_ADD, XSDK_BLEND_ZERO, XSDK_BLEND_ONE,
		XSDK_BLEND_OP_ADD, XSDK_WRITE_ALL, false };
	XsdkBlend opaque = { XSDK_BLEND_ONE, XSDK_BLEND_ZERO, XSDK_BLEND_OP_ADD, XSDK_BLEND_ONE, XSDK_BLEND_ZERO,
		XSDK_BLEND_OP_ADD, XSDK_WRITE_ALL, false };
	xsdk_gpu_blend_state(&blend_states[(int)Blend::Alpha], &alpha);
	xsdk_gpu_blend_state(&blend_states[(int)Blend::Additive], &additive);
	xsdk_gpu_blend_state(&blend_states[(int)Blend::Multiply], &multiply);
	xsdk_gpu_blend_state(&blend_states[(int)Blend::Opaque], &opaque);
}

// Audio: the feeder pulls stereo from the game's mixer and spreads it over the six channels the driver takes.
AudioCallback audio_callback = nullptr;
void *audio_user = nullptr;
std::mutex audio_lock;
bool audio_running = false;

uint32_t audio_feed(void *)
{
	static float stereo[XSDK_AUDIO_FRAME_SAMPLES * 2];
	while (audio_running) {
		float *frame = nullptr;
		NTSTATUS status = xsdk_audio_next_frame(100, &frame);
		if (status == (NTSTATUS)0xC0000008)
			break; // STATUS_INVALID_HANDLE: closed
		if (!NT_SUCCESS(status))
			continue;
		{
			std::lock_guard<std::mutex> hold(audio_lock);
			if (audio_callback)
				audio_callback(stereo, XSDK_AUDIO_FRAME_SAMPLES, audio_user);
			else
				memset(stereo, 0, sizeof stereo);
		}
		for (int i = 0; i < XSDK_AUDIO_FRAME_SAMPLES; i++) {
			frame[XSDK_AUDIO_FRONT_LEFT * XSDK_AUDIO_FRAME_SAMPLES + i] = stereo[i * 2];
			frame[XSDK_AUDIO_FRONT_RIGHT * XSDK_AUDIO_FRAME_SAMPLES + i] = stereo[i * 2 + 1];
			frame[XSDK_AUDIO_CENTER * XSDK_AUDIO_FRAME_SAMPLES + i] = 0;
			frame[XSDK_AUDIO_LOW_FREQUENCY * XSDK_AUDIO_FRAME_SAMPLES + i] = 0;
			frame[XSDK_AUDIO_BACK_LEFT * XSDK_AUDIO_FRAME_SAMPLES + i] = 0;
			frame[XSDK_AUDIO_BACK_RIGHT * XSDK_AUDIO_FRAME_SAMPLES + i] = 0;
		}
		xsdk_audio_queue_frame();
	}
	return 0;
}

float stick(int16_t v)
{
	const float dead = 7849.0f;
	float f = (float)v;
	if (f > -dead && f < dead)
		return 0;
	f = f > 0 ? (f - dead) / (32767.0f - dead) : (f + dead) / (32768.0f - dead);
	return clampf(f, -1, 1);
}

} // namespace

bool init()
{
	xsdk_log_write("mombo: starting");
	NTSTATUS status = xsdk_splash_show(1500);
	if (!NT_SUCCESS(status))
		xsdk_log_write("mombo: xsdk_splash_show failed: 0x%08X", (unsigned)status);
	status = xsdk_gpu_open();
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("mombo: xsdk_gpu_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	status = xsdk_shader_load(&vertex_shader, sprite_vert.container, sprite_vert.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_load(&pixel_shader, sprite_frag.container, sprite_frag.container_bytes);
	if (NT_SUCCESS(status))
		status = xsdk_shader_load(&sdf_shader, sdf_frag.container, sdf_frag.container_bytes);
	if (NT_SUCCESS(status)) {
		const uint32_t strides[] = { VERTEX_BYTES };
		status = xsdk_shader_set_vertex_layout(&vertex_shader, layout, 3, strides);
	}
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("mombo: loading the shaders failed: 0x%08X", (unsigned)status);
		return false;
	}
	vertex_memory = xsdk_gpu_alloc(HALF_BYTES * 2);
	if (!vertex_memory) {
		xsdk_log_write("mombo: xsdk_gpu_alloc failed for vertices");
		return false;
	}
	make_blends();
	uint32_t white = 0xFFFFFFFF;
	white_texture = create_texture(&white, 1, 1, false, true);
	status = xsdk_present_open(XSDK_DISPLAY_720P, BUFFERS, SWAP_INTERVAL, &width, &height);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("mombo: xsdk_present_open failed: 0x%08X", (unsigned)status);
		return false;
	}
	xsdk_log_write("mombo: the display is %ux%u", (unsigned)width, (unsigned)height);
	if (NT_SUCCESS(xsdk_audio_open(0))) {
		audio_running = true;
		HANDLE feeder;
		if (!NT_SUCCESS(xsdk_thread_create_on(&feeder, 0, audio_feed, nullptr, 4)))
			xsdk_log_write("mombo: the audio thread didn't start");
	}
	return true;
}

void shutdown()
{
	audio_running = false;
	xsdk_audio_close();
	xsdk_present_close();
	xsdk_gpu_close();
	xsdk_log_write("mombo: done");
}

int screen_width() { return (int)width; }
int screen_height() { return (int)height; }

int create_texture(const uint32_t *pixels, int w, int h, bool linear, bool wrap)
{
	int id = -1;
	for (size_t i = 1; i < textures.size(); i++)
		if (!textures[i].used) {
			id = (int)i;
			break;
		}
	if (id < 0) {
		id = (int)textures.size();
		textures.emplace_back();
	}
	Texture &t = textures[id];
	NTSTATUS status = xsdk_texture_create(&t.tex, XSDK_FORMAT_A8R8G8B8, (uint32_t)w, (uint32_t)h, 1, true);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("mombo: xsdk_texture_create %dx%d failed: 0x%08X", w, h, (unsigned)status);
		return 0;
	}
	xsdk_texture_upload(&t.tex, 0, pixels, (uint32_t)w * 4);
	xsdk_gpu_invalidate(t.tex.address, t.tex.size_bytes);
	XsdkSampler sampler = {};
	sampler.mag_filter = linear ? XSDK_FILTER_LINEAR : XSDK_FILTER_POINT;
	sampler.min_filter = linear ? XSDK_FILTER_LINEAR : XSDK_FILTER_POINT;
	sampler.mip_filter = XSDK_FILTER_POINT;
	sampler.address_u = wrap ? XSDK_ADDRESS_WRAP : XSDK_ADDRESS_CLAMP;
	sampler.address_v = wrap ? XSDK_ADDRESS_WRAP : XSDK_ADDRESS_CLAMP;
	xsdk_texture_sampler_state(&t.sampler, &sampler);
	t.used = true;
	return id;
}

void destroy_texture(int texture)
{
	if (texture <= 0 || texture >= (int)textures.size() || !textures[texture].used || texture == white_texture)
		return;
	// The GPU may still read it from a queued frame.
	xsdk_gpu_wait(xsdk_gpu_fence(), FENCE_TIMEOUT_MS);
	xsdk_texture_free(&textures[texture].tex);
	textures[texture].used = false;
}

bool begin_frame(Color clear)
{
	INPUT_STATE input = {};
	clear_argb = clear.argb() | 0xFF000000u;
	NTSTATUS status = xsdk_present_begin(&frame_address, BEGIN_TIMEOUT_MS);
	if (!NT_SUCCESS(status)) {
		xsdk_log_write("mombo: xsdk_present_begin failed: 0x%08X", (unsigned)status);
		return false;
	}
	// This frame's half of the vertex memory was last drawn from two frames ago.
	half ^= 1;
	if (half_fence[half])
		xsdk_gpu_wait(half_fence[half], FENCE_TIMEOUT_MS);
	cursor = 0;
	bound_shade = Shade::Textured;
	set_draw_state();
	frame_open = true;
	(void)input;
	return true;
}

void draw(int texture, Blend blend, Shade shade, const Vertex *vertices, int count)
{
	if (!frame_open || count < 3)
		return;
	if (texture <= 0 || texture >= (int)textures.size() || !textures[texture].used)
		texture = white_texture;
	if (shade != bound_shade) {
		bound_shade = shade;
		if (shade == Shade::DistanceField) {
			xsdk_gpu_set_shaders(&vertex_shader, &sdf_shader);
			xsdk_built_shader_set_literals(&sprite_vert);
			xsdk_built_shader_set_literals(&sdf_frag);
		} else {
			xsdk_gpu_set_shaders(&vertex_shader, &pixel_shader);
			xsdk_built_shader_set_literals(&sprite_vert);
			xsdk_built_shader_set_literals(&sprite_frag);
		}
	}
	xsdk_gpu_set_blend(&blend_states[(int)blend]);
	xsdk_gpu_set_texture(SPRITE_FRAG_SAMPLER_0_0, &textures[texture].tex, &textures[texture].sampler);
	const float sx = 2.0f / (float)width, sy = -2.0f / (float)height;
	while (count >= 3) {
		uint32_t n = (uint32_t)count > DRAW_MAX_VERTICES ? DRAW_MAX_VERTICES : (uint32_t)count;
		n -= n % 3;
		if (cursor + n > HALF_VERTICES)
			return; // out of vertex memory this frame: drop the rest
		volatile uint32_t *dst = vertex_memory + (half * HALF_VERTICES + cursor) * VERTEX_FLOATS;
		for (uint32_t i = 0; i < n; i++) {
			const Vertex &v = vertices[i];
			// xsdk sets the GPU's pixel centres on whole coordinates (D3D9's PIX_CENTER_D3D): half a pixel back puts
			// the texels where the PC draws them, so no row of the next sprite in an atlas shows at a sprite's edge
			// (the line over the fungus forest's mushrooms).
			float f[VERTEX_FLOATS] = { (v.x - 0.5f) * sx - 1.0f, (v.y - 0.5f) * sy + 1.0f, ((v.color >> 16) & 0xFF) / 255.0f,
				((v.color >> 8) & 0xFF) / 255.0f, (v.color & 0xFF) / 255.0f, (v.color >> 24) / 255.0f, v.u, v.v };
			for (uint32_t k = 0; k < VERTEX_FLOATS; k++) {
				uint32_t word;
				memcpy(&word, &f[k], 4);
				dst[i * VERTEX_FLOATS + k] = word;
			}
		}
		uint32_t address = xsdk_gpu_address(dst);
		xsdk_gpu_invalidate(address, n * VERTEX_BYTES);
		xsdk_gpu_set_vertices(0, address, n * VERTEX_BYTES);
		xsdk_gpu_draw(XSDK_PRIMITIVE_TRIANGLE_LIST, n);
		cursor += n;
		vertices += n;
		count -= (int)n;
	}
}

void set_scissor(bool enabled, int x, int y, int w, int h)
{
	if (enabled)
		xsdk_gpu_set_scissor((uint32_t)std::max(0, x), (uint32_t)std::max(0, y), (uint32_t)std::max(0, w),
			(uint32_t)std::max(0, h));
	else
		xsdk_gpu_set_scissor(0, 0, width, height);
}

void end_frame()
{
	if (!frame_open)
		return;
	xsdk_gpu_resolve(frame_address, width, height, clear_argb);
	half_fence[half] = xsdk_gpu_fence();
	xsdk_present_end();
	frame_open = false;
}

Pad read_pad(int index)
{
	Pad p;
	INPUT_STATE input = {};
	if (XamInputGetState((uint32_t)index, 0, &input) != ERROR_SUCCESS)
		return p;
	p.connected = true;
	p.buttons = input.gamepad.buttons;
	p.lx = stick(input.gamepad.thumb_lx);
	p.ly = stick(input.gamepad.thumb_ly);
	p.rx = stick(input.gamepad.thumb_rx);
	p.ry = stick(input.gamepad.thumb_ry);
	p.lt = input.gamepad.left_trigger / 255.0f;
	p.rt = input.gamepad.right_trigger / 255.0f;
	p.buttons &= 0xFFFF & ~(uint32_t)0x0400; // the Guide button belongs to the console
	if (p.lt > 0.5f)
		p.buttons |= PAD_LT;
	if (p.rt > 0.5f)
		p.buttons |= PAD_RT;
	return p;
}

void rumble(int index, float low, float high)
{
	INPUT_VIBRATION v = {};
	v.left_motor_speed = (uint16_t)(clamp01(low) * 65535);
	v.right_motor_speed = (uint16_t)(clamp01(high) * 65535);
	XamInputSetState((uint32_t)index, 0, &v);
}

bool accounts() { return true; }
std::string gamertag()
{
	uint32_t user = XSDK_XAM_USER_NONE;
	char tag[XSDK_XAM_GAMERTAG_BYTES] = {};
	if (xsdk_xam_signed_in_user(&user, tag) != 0 || user == XSDK_XAM_USER_NONE)
		return "";
	tag[XSDK_XAM_GAMERTAG_BYTES - 1] = 0;
	return tag;
}
void show_signin() { XamShowSigninUI(1, 0); } // one pane, any profile
bool system_ui_open() { return xsdk_system_ui_open(); }

int worker_count() { return 4; }
void worker_started(int worker)
{
	static const uint32_t hw[4] = { 1, 2, 3, 5 };
	xsdk_thread_move(hw[worker & 3]);
}

bool read_file(const std::string &path, std::vector<uint8_t> &out)
{
	// Straight reads of the whole file: newlib's stdio reads 1 KB at a time here (its buffer is BUFSIZ), which
	// made loading a scene's textures take seconds.
	std::string full = "game:/data/" + path;
	int fd = open(full.c_str(), O_RDONLY);
	if (fd < 0)
		return false;
	struct stat st;
	size_t n = fstat(fd, &st) == 0 && st.st_size > 0 ? (size_t)st.st_size : 0;
	out.resize(n);
	size_t got = 0;
	for (;;) {
		if (got == out.size())
			out.resize(got + (got < (1u << 20) ? (1u << 20) : got)); // no size from fstat, or the file grew
		ssize_t r = read(fd, out.data() + got, out.size() - got);
		if (r <= 0) {
			close(fd);
			out.resize(got);
			return r == 0;
		}
		got += (size_t)r;
		if (n && got == n) {
			// Reached the size fstat gave: one more read confirms the end without growing the buffer.
			uint8_t probe;
			if (read(fd, &probe, 1) == 1) {
				out.push_back(probe);
				got++;
				continue;
			}
			close(fd);
			return true;
		}
	}
}

bool write_file(const std::string &path, const void *data, size_t size)
{
	std::string full = "game:/data/" + path; // where read_file looks, as on the PC
	// The save folder is made on the first save (xsdk's stat and mkdir).
	// Every folder on the way is made (save/, then a profile's folder in it).
	for (size_t slash = full.find('/', 11); slash != std::string::npos; slash = full.find('/', slash + 1)) {
		std::string dir = full.substr(0, slash);
		struct stat st;
		if (stat(dir.c_str(), &st) != 0)
			mkdir(dir.c_str(), 0777);
	}
	FILE *f = fopen(full.c_str(), "wb");
	if (!f)
		return false;
	bool ok = fwrite(data, 1, size, f) == size;
	fflush(f);
	fclose(f);
	return ok;
}

std::string data_root() { return "game:/data"; }

// The PC build's test options (scene, frames, scripted input); the console takes none.
void configure_pc(int, char **) {}

// The dashboard's language: XGetLanguage (xam.xex ordinal 0x3cd), XC_LANGUAGE_* numbering.
extern "C" unsigned long XGetLanguage(void);
std::string language_code()
{
	switch (XGetLanguage()) {
	case 1: return "en";
	case 2: return "ja";
	case 3: return "de";
	case 4: return "fr";
	case 5: return "es";
	case 6: return "it";
	case 7: return "ko";
	case 8: return "zh";
	case 9: return "pt";
	case 10: return "zh";
	case 11: return "pl";
	case 12: return "ru";
	default: return "";
	}
}

double seconds()
{
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (double)now.tv_sec + now.tv_nsec / 1e9;
}

void set_audio_callback(AudioCallback callback, void *user)
{
	std::lock_guard<std::mutex> hold(audio_lock);
	audio_callback = callback;
	audio_user = user;
}

} // namespace mq::platform
