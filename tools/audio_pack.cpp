// Packs 16-bit PCM WAV files (as vgmstream writes them) into the port's .mqa clips: IMA ADPCM in blocks, so the
// console's mixer decodes them with a few adds per sample and can jump back to a loop point.
//
//     audio_pack <out.mqa> <loop: 0|1|mix> <in.wav> [more.wav ...]
//
// Several inputs play one after another; with loop 1 the clip loops back to the start of the last input (an
// intro followed by its loop), or to the start when there is only one. With "mix" they play together (the layers
// of one FMOD event) and don't loop.
//
// .mqa, little-endian: "MQA1", u16 channels, u16 0, u32 rate, u32 frames, u32 loop start frame (0xffffffff: none),
// u32 frames per block; then blocks of, for each channel, i16 predictor, u8 step index, u8 0, then for each
// channel frames/2 bytes of 4-bit codes (low nibble first).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

const int kRate = 48000;
const int kBlock = 1024;

const int step_table[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60,
	66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598,
	658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026,
	4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350,
	22385, 24623, 27086, 29794, 32767 };
const int index_table[16] = { -1, -1, -1, -1, 2, 4, 6, 8, -1, -1, -1, -1, 2, 4, 6, 8 };

struct Pcm {
	int channels = 0, rate = 0;
	std::vector<int16_t> s; // interleaved
	size_t frames() const { return channels ? s.size() / channels : 0; }
};

uint32_t u32(const uint8_t *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

bool read_wav(const char *path, Pcm &out)
{
	FILE *f = std::fopen(path, "rb");
	if (!f)
		return false;
	std::vector<uint8_t> b;
	uint8_t tmp[65536];
	size_t n;
	while ((n = std::fread(tmp, 1, sizeof tmp, f)) > 0)
		b.insert(b.end(), tmp, tmp + n);
	std::fclose(f);
	if (b.size() < 12 || std::memcmp(b.data(), "RIFF", 4) || std::memcmp(b.data() + 8, "WAVE", 4))
		return false;
	int bits = 0;
	for (size_t p = 12; p + 8 <= b.size();) {
		uint32_t len = u32(&b[p + 4]);
		if (!std::memcmp(&b[p], "fmt ", 4)) {
			out.channels = u16(&b[p + 10]);
			out.rate = (int)u32(&b[p + 12]);
			bits = u16(&b[p + 22]);
		} else if (!std::memcmp(&b[p], "data", 4)) {
			if (bits != 16)
				return false;
			size_t count = std::min<size_t>(len, b.size() - p - 8) / 2;
			out.s.resize(count);
			for (size_t i = 0; i < count; i++)
				out.s[i] = (int16_t)u16(&b[p + 8 + i * 2]);
		}
		p += 8 + len + (len & 1);
	}
	return out.channels > 0 && out.rate > 0;
}

// Linear resampling to 48 kHz and to the clip's channel count.
Pcm convert(const Pcm &in, int channels)
{
	Pcm out;
	out.channels = channels;
	out.rate = kRate;
	size_t inf = in.frames();
	size_t frames = in.rate == kRate ? inf : (size_t)((double)inf * kRate / in.rate);
	out.s.resize(frames * channels);
	for (size_t i = 0; i < frames; i++) {
		double src = in.rate == kRate ? (double)i : (double)i * in.rate / kRate;
		size_t a = (size_t)src;
		double t = src - a;
		size_t b = std::min(a + 1, inf ? inf - 1 : 0);
		for (int c = 0; c < channels; c++) {
			int ic = std::min(c, in.channels - 1);
			double v = in.s[a * in.channels + ic] * (1 - t) + in.s[b * in.channels + ic] * t;
			out.s[i * channels + c] = (int16_t)std::lround(v);
		}
	}
	return out;
}

struct State {
	int pred = 0, index = 0;
};

uint8_t encode(State &st, int sample)
{
	int step = step_table[st.index];
	int diff = sample - st.pred;
	uint8_t code = 0;
	if (diff < 0) {
		code = 8;
		diff = -diff;
	}
	int delta = step >> 3;
	if (diff >= step) {
		code |= 4;
		diff -= step;
		delta += step;
	}
	step >>= 1;
	if (diff >= step) {
		code |= 2;
		diff -= step;
		delta += step;
	}
	step >>= 1;
	if (diff >= step) {
		code |= 1;
		delta += step;
	}
	st.pred += (code & 8) ? -delta : delta;
	st.pred = std::max(-32768, std::min(32767, st.pred));
	st.index = std::max(0, std::min(88, st.index + index_table[code]));
	return code;
}

void put32(std::vector<uint8_t> &o, uint32_t v)
{
	for (int i = 0; i < 4; i++)
		o.push_back((uint8_t)(v >> (8 * i)));
}
void put16(std::vector<uint8_t> &o, uint16_t v)
{
	o.push_back((uint8_t)v);
	o.push_back((uint8_t)(v >> 8));
}

} // namespace

int main(int argc, char **argv)
{
	if (argc < 4) {
		std::fprintf(stderr, "usage: audio_pack <out.mqa> <loop 0|1> <in.wav>...\n");
		return 2;
	}
	bool mix = std::strcmp(argv[2], "mix") == 0;
	bool loop = !mix && std::atoi(argv[2]) != 0;
	std::vector<Pcm> parts;
	int channels = 1;
	for (int i = 3; i < argc; i++) {
		Pcm p;
		if (!read_wav(argv[i], p)) {
			std::fprintf(stderr, "can't read %s\n", argv[i]);
			return 1;
		}
		channels = std::max(channels, std::min(p.channels, 2));
		parts.push_back(std::move(p));
	}
	Pcm all;
	all.channels = channels;
	size_t loop_start = 0;
	if (mix) {
		std::vector<int> sum;
		for (auto &part : parts) {
			Pcm c = convert(part, channels);
			if (sum.size() < c.s.size())
				sum.resize(c.s.size(), 0);
			for (size_t k = 0; k < c.s.size(); k++)
				sum[k] += c.s[k];
		}
		for (int v : sum)
			all.s.push_back((int16_t)std::max(-32768, std::min(32767, v)));
	} else {
		for (size_t i = 0; i < parts.size(); i++) {
			Pcm c = convert(parts[i], channels);
			if (i + 1 == parts.size())
				loop_start = all.s.size() / channels;
			all.s.insert(all.s.end(), c.s.begin(), c.s.end());
		}
	}
	size_t frames = all.s.size() / channels;
	size_t blocks = (frames + kBlock - 1) / kBlock;
	std::vector<uint8_t> o;
	o.insert(o.end(), { 'M', 'Q', 'A', '1' });
	put16(o, (uint16_t)channels);
	put16(o, 0);
	put32(o, kRate);
	put32(o, (uint32_t)frames);
	put32(o, loop ? (uint32_t)loop_start : 0xffffffffu);
	put32(o, kBlock);
	State st[2];
	for (size_t b = 0; b < blocks; b++) {
		size_t f0 = b * kBlock;
		for (int c = 0; c < channels; c++) {
			put16(o, (uint16_t)(int16_t)st[c].pred);
			o.push_back((uint8_t)st[c].index);
			o.push_back(0);
		}
		for (int c = 0; c < channels; c++) {
			for (int k = 0; k < kBlock; k += 2) {
				auto at = [&](int j) { return f0 + j < frames ? (int)all.s[(f0 + j) * channels + c] : 0; };
				uint8_t lo = encode(st[c], at(k));
				uint8_t hi = encode(st[c], at(k + 1));
				o.push_back((uint8_t)(lo | hi << 4));
			}
		}
	}
	FILE *f = std::fopen(argv[1], "wb");
	if (!f || std::fwrite(o.data(), 1, o.size(), f) != o.size()) {
		std::fprintf(stderr, "can't write %s\n", argv[1]);
		return 1;
	}
	std::fclose(f);
	std::printf("%s: %d ch, %.1f s, %zu KB%s\n", argv[1], channels, frames / (double)kRate, o.size() / 1024,
		loop ? " (loops)" : "");
	return 0;
}
