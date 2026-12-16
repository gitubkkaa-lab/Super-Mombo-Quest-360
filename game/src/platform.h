// What the game needs from the machine it runs on. platform_xbox.cpp implements it with xsdk on the Xbox 360;
// platform_pc.cpp with a software renderer and scripted input, to test the game on a PC and take screenshots.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core.h"

namespace mq::platform {

// Screen-space vertex: pixels from the top-left of the 1280x720 frame.
struct Vertex {
	float x, y;
	float u, v;
	uint32_t color; // 0xAARRGGBB
};

enum class Blend : uint8_t { Alpha, Additive, Multiply, Opaque };
enum class Shade : uint8_t { Textured, DistanceField };

enum Button : uint32_t {
	PAD_UP = 1 << 0,
	PAD_DOWN = 1 << 1,
	PAD_LEFT = 1 << 2,
	PAD_RIGHT = 1 << 3,
	PAD_START = 1 << 4,
	PAD_BACK = 1 << 5,
	PAD_LS = 1 << 6,
	PAD_RS = 1 << 7,
	PAD_LB = 1 << 8,
	PAD_RB = 1 << 9,
	PAD_A = 1 << 12,
	PAD_B = 1 << 13,
	PAD_X = 1 << 14,
	PAD_Y = 1 << 15,
	PAD_LT = 1 << 16, // triggers past half way, as buttons
	PAD_RT = 1 << 17,
};

struct Pad {
	bool connected = false;
	uint32_t buttons = 0;
	float lx = 0, ly = 0, rx = 0, ry = 0; // -1..1, dead zone applied, y up
	float lt = 0, rt = 0;                 // 0..1
};

bool init();
void shutdown();

int screen_width();
int screen_height();

// Textures: pixels are 0xAARRGGBB, top row first.
int create_texture(const uint32_t *pixels, int width, int height, bool linear, bool wrap);
void destroy_texture(int texture);

bool begin_frame(Color clear); // false when the title should end
// Triangles, three vertices each, clipped to the scissor rectangle when one is set.
void draw(int texture, Blend blend, Shade shade, const Vertex *vertices, int count);
void set_scissor(bool enabled, int x, int y, int w, int h);
void end_frame();

Pad read_pad(int index);
void rumble(int index, float low, float high);

// Files beside the title: data/... relative to its folder.
bool read_file(const std::string &path, std::vector<uint8_t> &out);
bool write_file(const std::string &path, const void *data, size_t size);
std::string data_root();
// The user's language as an ISO 639-1 code ("pt", "en"...), or "" when unknown.
std::string language_code();

// Worker threads for parallel_for (jobs.h): how many besides the main one, and where each runs (the console's
// hardware threads 1, 2, 3 and 5: the main thread has 0 and the audio feeder 4).
// Profiles. accounts() is false where there are none (the PC, unless MQ_GAMERTAG is set to try the flow): the saves
// are then shared. gamertag() is the signed-in profile's, "" with nobody signed in; show_signin() opens the
// system's sign-in panel; system_ui_open() is true while the Guide or one of the system's dialogs is up.
bool accounts();
std::string gamertag();
void show_signin();
bool system_ui_open();

int worker_count();
void worker_started(int worker);

double seconds(); // monotonic

// Audio: 48 kHz stereo floats pulled by the platform's mixer thread.
using AudioCallback = void (*)(float *interleaved_stereo, int frames, void *user);
void set_audio_callback(AudioCallback callback, void *user);

} // namespace mq::platform
