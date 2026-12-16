// PNG decoding (8-bit and 16-bit greyscale, RGB, palette, with alpha; no interlacing needed but supported) and
// writing, with a self-contained inflate, so the title needs no zlib.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mq {

// Decodes to rows of 0xAARRGGBB words, top row first. Returns false with error set on failure.
bool png_decode(const uint8_t *data, size_t size, std::vector<uint32_t> &pixels, int &width, int &height,
	std::string *error = nullptr);

// Writes an RGBA PNG (stored deflate blocks), for the PC build's screenshots.
bool png_write(const char *path, const uint32_t *argb, int width, int height);

// Raw deflate (RFC 1951) into out; returns false on corrupt data.
bool inflate_raw(const uint8_t *in, size_t in_size, std::vector<uint8_t> &out);

} // namespace mq
