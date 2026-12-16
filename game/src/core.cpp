#include "core.h"

#include <cstdarg>

namespace mq {

void log(const char *format, ...)
{
	va_list ap;
	va_start(ap, format);
	vfprintf(stderr, format, ap);
	va_end(ap);
	fputc('\n', stderr);
	fflush(stderr);
}

uint32_t Color::argb() const
{
	auto ch = [](float v) { return (uint32_t)(clamp01(v) * 255.0f + 0.5f); };
	return ch(a) << 24 | ch(r) << 16 | ch(g) << 8 | ch(b);
}

namespace {
uint32_t rng_state[4] = { 0x12345678u, 0x9abcdef0u, 0x0fedcba9u, 0x87654321u };
uint32_t rotl(uint32_t x, int k) { return (x << k) | (x >> (32 - k)); }
uint32_t next_u32()
{
	// xoshiro128**
	uint32_t *s = rng_state;
	uint32_t result = rotl(s[1] * 5, 7) * 9;
	uint32_t t = s[1] << 9;
	s[2] ^= s[0];
	s[3] ^= s[1];
	s[1] ^= s[2];
	s[0] ^= s[3];
	s[2] ^= t;
	s[3] = rotl(s[3], 11);
	return result;
}
} // namespace

float random01() { return (next_u32() >> 8) * (1.0f / 16777216.0f); }

// Unity's Random.Range(float, float) includes both ends.
float random_range(float lo, float hi) { return lo + (hi - lo) * ((next_u32() >> 8) * (1.0f / 16777215.0f)); }

int random_range_int(int lo, int hi_exclusive)
{
	if (hi_exclusive <= lo)
		return lo;
	return lo + (int)(next_u32() % (uint32_t)(hi_exclusive - lo));
}

uint32_t hash_string(const char *s)
{
	uint32_t h = 2166136261u;
	for (; *s; s++)
		h = (h ^ (uint8_t)*s) * 16777619u;
	return h;
}

} // namespace mq
