#include "audio.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "json.h"
#include "platform.h"

namespace mq::audio {

namespace {

const int step_table[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60,
	66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598,
	658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
	4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
	22385, 24623, 27086, 29794, 32767 };
const int index_table[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };
const uint32_t NO_LOOP = 0xffffffffu;
const int MAX_VOICES = 32;

uint32_t le32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

// A .mqa file (see tools/audio_pack.cpp): IMA ADPCM in blocks.
struct Clip {
	std::vector<uint8_t> data;
	int channels = 0;
	uint32_t frames = 0, loop_start = NO_LOOP, block = 1024;
	size_t block_bytes = 0;
	static std::shared_ptr<Clip> load(const std::string &file)
	{
		auto c = std::make_shared<Clip>();
		if (!platform::read_file("audio/" + file, c->data) || c->data.size() < 24 ||
			std::string((const char *)c->data.data(), 4) != "MQA1")
			return nullptr;
		const uint8_t *h = c->data.data();
		c->channels = std::clamp((int)le16(h + 4), 1, 2);
		c->frames = le32(h + 12);
		c->loop_start = le32(h + 16);
		c->block = std::max(2u, le32(h + 20));
		c->block_bytes = c->channels * (4 + c->block / 2);
		if (c->loop_start != NO_LOOP && c->loop_start >= c->frames)
			c->loop_start = NO_LOOP;
		return c;
	}
};

struct Event {
	std::vector<std::string> files;
	bool music = false;
	float volume = 1;
};

struct Voice {
	std::shared_ptr<Clip> clip;
	std::string event;
	uint32_t pos = 0; // the next frame
	int pred[2] = {}, index[2] = {};
	float volume = 1, gain = 1, fade = 0; // fade: gain lost per frame
	bool music = false, done = false;

	void seek(uint32_t frame)
	{
		uint32_t b = frame / clip->block;
		load_block(b);
		pos = b * clip->block;
		while (pos < frame)
			next(nullptr);
	}
	void load_block(uint32_t b)
	{
		const uint8_t *p = clip->data.data() + 24 + (size_t)b * clip->block_bytes;
		for (int c = 0; c < clip->channels; c++) {
			pred[c] = (int16_t)le16(p + c * 4);
			index[c] = std::min<int>(p[c * 4 + 2], 88);
		}
	}
	// Decodes the frame at pos into lr and moves on.
	void next(float *lr)
	{
		uint32_t k = pos % clip->block;
		if (k == 0)
			load_block(pos / clip->block);
		const uint8_t *codes = clip->data.data() + 24 + (size_t)(pos / clip->block) * clip->block_bytes + clip->channels * 4;
		float s[2];
		for (int c = 0; c < clip->channels; c++) {
			uint8_t byte = codes[c * (clip->block / 2) + k / 2];
			int code = (k & 1) ? byte >> 4 : byte & 15;
			int step = step_table[index[c]];
			int delta = step >> 3;
			if (code & 4)
				delta += step;
			if (code & 2)
				delta += step >> 1;
			if (code & 1)
				delta += step >> 2;
			pred[c] = std::clamp(pred[c] + ((code & 8) ? -delta : delta), -32768, 32767);
			index[c] = std::clamp(index[c] + index_table[code], 0, 88);
			s[c] = pred[c] * (1.0f / 32768);
		}
		if (lr) {
			lr[0] = s[0];
			lr[1] = clip->channels > 1 ? s[1] : s[0];
		}
		pos++;
	}
};

std::mutex lock;
std::vector<Voice> voices;
std::unordered_map<std::string, Event> events;
std::unordered_map<std::string, std::shared_ptr<Clip>> sfx_cache;
std::mutex cache_lock; // sfx_cache: filled by the preloading thread while the game runs
std::string current_music;
float music_volume = 0.8f, sfx_volume = 0.8f;
uint32_t rng = 12345;
bool ready = false;

void callback(float *out, int frames, void *) { mix(out, frames); }

std::shared_ptr<Clip> clip_for(const Event &e)
{
	if (e.files.empty())
		return nullptr;
	rng = rng * 1103515245u + 12345u;
	const std::string &file = e.files[(rng >> 16) % e.files.size()];
	if (e.music) // a few MB each: not kept once it stops
		return Clip::load(file);
	{
		std::lock_guard<std::mutex> hold(cache_lock);
		auto it = sfx_cache.find(file);
		if (it != sfx_cache.end())
			return it->second;
	}
	auto c = Clip::load(file); // not preloaded yet
	std::lock_guard<std::mutex> hold(cache_lock);
	sfx_cache[file] = c;
	return c;
}

void start(const std::string &event, bool music)
{
	if (!ready)
		return;
	auto it = events.find(event);
	if (it == events.end())
		return;
	auto clip = clip_for(it->second);
	if (!clip || !clip->frames)
		return;
	Voice v;
	v.clip = clip;
	v.event = event;
	v.volume = it->second.volume;
	v.music = music;
	v.seek(0);
	std::lock_guard<std::mutex> hold(lock);
	if (voices.size() >= MAX_VOICES) {
		// The oldest sound effect makes room.
		auto old = std::find_if(voices.begin(), voices.end(), [](const Voice &x) { return !x.music; });
		if (old == voices.end())
			return;
		voices.erase(old);
	}
	voices.push_back(std::move(v));
}

} // namespace

void init()
{
	if (ready)
		return;
	std::vector<uint8_t> bytes;
	if (platform::read_file("audio/events.json", bytes)) {
		Json j = Json::parse((const char *)bytes.data(), bytes.size());
		for (const auto &kv : j.items()) {
			Event e;
			for (const Json &f : kv.second["files"].elements())
				e.files.push_back(f.str());
			e.music = kv.second["music"].b();
			e.volume = kv.second["volume"].f(1);
			events[kv.first] = std::move(e);
		}
	}
	// Every sound effect up front (11 MB in all): read from disk the first time one plays, it stalled the frame. They
	// load on a thread of their own, so the title screen doesn't wait for them; one played before is read then.
	std::vector<std::string> files;
	for (const auto &kv : events)
		if (!kv.second.music)
			for (const std::string &f : kv.second.files)
				files.push_back(f);
	std::thread([files] {
		platform::worker_started(3);
		for (const std::string &f : files) {
			{
				std::lock_guard<std::mutex> hold(cache_lock);
				if (sfx_cache.count(f))
					continue;
			}
			auto c = Clip::load(f);
			std::lock_guard<std::mutex> hold(cache_lock);
			if (!sfx_cache.count(f))
				sfx_cache[f] = c;
		}
	}).detach();
	ready = true;
	platform::set_audio_callback(callback, nullptr);
}

void play_event(const std::string &event) { start(event, false); }

void stop_event(const std::string &event)
{
	std::lock_guard<std::mutex> hold(lock);
	for (Voice &v : voices)
		if (!v.music && v.event == event && v.fade == 0)
			v.fade = 1.0f / (48000 * 0.2f);
}

void play_music(const std::string &event)
{
	stop_music();
	current_music = event;
	start(event, true);
}

void stop_music(float fade_seconds)
{
	current_music.clear();
	std::lock_guard<std::mutex> hold(lock);
	for (Voice &v : voices)
		if (v.music && v.fade == 0)
			v.fade = fade_seconds > 0 ? 1.0f / (48000 * fade_seconds) : 1.0f;
}

void set_volumes(float music, float sfx)
{
	std::lock_guard<std::mutex> hold(lock);
	music_volume = std::clamp(music, 0.0f, 1.0f);
	sfx_volume = std::clamp(sfx, 0.0f, 1.0f);
}

void mix(float *out, int frames)
{
	std::fill(out, out + frames * 2, 0.0f);
	std::vector<std::shared_ptr<Clip>> finished; // freed after the lock
	{
		std::lock_guard<std::mutex> hold(lock);
		for (Voice &v : voices) {
			float bus = v.music ? music_volume : sfx_volume;
			for (int i = 0; i < frames && !v.done; i++) {
				if (v.pos >= v.clip->frames) {
					if (v.clip->loop_start == NO_LOOP) {
						v.done = true;
						break;
					}
					v.seek(v.clip->loop_start);
				}
				float lr[2];
				v.next(lr);
				float g = v.volume * v.gain * bus;
				out[i * 2] += lr[0] * g;
				out[i * 2 + 1] += lr[1] * g;
				if (v.fade > 0) {
					v.gain -= v.fade;
					if (v.gain <= 0)
						v.done = true;
				}
			}
		}
		for (Voice &v : voices)
			if (v.done)
				finished.push_back(std::move(v.clip));
		voices.erase(std::remove_if(voices.begin(), voices.end(), [](const Voice &v) { return v.done; }), voices.end());
	}
	for (int i = 0; i < frames * 2; i++)
		out[i] = std::clamp(out[i], -1.0f, 1.0f);
}

} // namespace mq::audio
