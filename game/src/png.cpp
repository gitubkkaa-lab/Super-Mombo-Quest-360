#include "png.h"

#include <cstdio>
#include <cstring>

namespace mq {

// ------------------------------------------------------------------------------------------------- inflate

namespace {

// Bits LSB first. peek() may look past the end (zeros); consuming those sets overrun.
struct BitReader {
	const uint8_t *p;
	const uint8_t *end;
	uint32_t bits = 0;
	int count = 0;  // bits in the buffer
	int padded = 0; // of them, zeros added past the end
	bool overrun = false;

	void refill(int n)
	{
		while (count < n) {
			uint32_t byte = 0;
			if (p < end)
				byte = *p++;
			else
				padded += 8;
			bits |= byte << count;
			count += 8;
		}
	}
	uint32_t peek(int n)
	{
		refill(n);
		return bits & ((1u << n) - 1);
	}
	void consume(int n)
	{
		bits >>= n;
		count -= n;
		if (count < padded)
			overrun = true;
	}
	uint32_t need(int n)
	{
		if (n == 0)
			return 0;
		uint32_t v = peek(n);
		consume(n);
		return v;
	}
	void align()
	{
		// Drops the partial byte; whole bytes still buffered go back to the stream.
		int drop = count & 7;
		bits >>= drop;
		count -= drop;
		int whole = (count - padded) / 8;
		p -= whole;
		bits = 0;
		count = 0;
		padded = 0;
	}
};

// Canonical Huffman codes, decoded through a 9-bit table first (most codes), bit by bit past it.
struct Huffman {
	enum { FAST = 9 };
	uint16_t counts[16];
	uint16_t symbols[288];
	uint16_t fast[1 << FAST]; // symbol << 4 | length, 0 for longer codes

	bool build(const uint8_t *lengths, int n)
	{
		memset(counts, 0, sizeof counts);
		memset(fast, 0, sizeof fast);
		for (int i = 0; i < n; i++)
			counts[lengths[i]]++;
		counts[0] = 0;
		uint16_t offs[16];
		offs[1] = 0;
		for (int i = 1; i < 15; i++)
			offs[i + 1] = offs[i] + counts[i];
		for (int i = 0; i < n; i++)
			if (lengths[i])
				symbols[offs[lengths[i]]++] = (uint16_t)i;
		// next[len]: the first code of that length.
		int next[16];
		next[1] = 0;
		for (int len = 2; len < 16; len++)
			next[len] = (next[len - 1] + counts[len - 1]) << 1;
		for (int i = 0; i < n; i++) {
			int len = lengths[i];
			if (!len)
				continue;
			int c = next[len]++;
			if (len > FAST)
				continue;
			int rev = 0;
			for (int b = 0; b < len; b++)
				rev |= ((c >> b) & 1) << (len - 1 - b);
			for (int k = rev; k < (1 << FAST); k += 1 << len)
				fast[k] = (uint16_t)(i << 4 | len);
		}
		return true;
	}

	int decode(BitReader &br) const
	{
		uint16_t e = fast[br.peek(FAST)];
		if (e) {
			br.consume(e & 15);
			return e >> 4;
		}
		int code = 0, first = 0, index = 0;
		for (int len = 1; len < 16; len++) {
			code |= (int)br.need(1);
			int count = counts[len];
			if (code - count < first)
				return symbols[index + (code - first)];
			index += count;
			first += count;
			first <<= 1;
			code <<= 1;
		}
		return -1;
	}
};

const uint16_t LEN_BASE[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99,
	115, 131, 163, 195, 227, 258 };
const uint8_t LEN_EXTRA[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5,
	0 };
const uint16_t DIST_BASE[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025,
	1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
const uint8_t DIST_EXTRA[30] = { 0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11,
	12, 12, 13, 13 };

bool inflate_block(BitReader &br, std::vector<uint8_t> &out, const Huffman &lit, const Huffman &dist)
{
	for (;;) {
		int sym = lit.decode(br);
		if (sym < 0 || br.overrun)
			return false;
		if (sym < 256) {
			out.push_back((uint8_t)sym);
		} else if (sym == 256) {
			return true;
		} else {
			sym -= 257;
			if (sym >= 29)
				return false;
			int len = LEN_BASE[sym] + (int)br.need(LEN_EXTRA[sym]);
			int ds = dist.decode(br);
			if (ds < 0 || ds >= 30)
				return false;
			size_t d = DIST_BASE[ds] + br.need(DIST_EXTRA[ds]);
			if (d > out.size())
				return false;
			size_t o = out.size();
			out.resize(o + (size_t)len);
			uint8_t *q = out.data() + o;
			for (int i = 0; i < len; i++)
				q[i] = q[(ptrdiff_t)i - (ptrdiff_t)d];
		}
	}
}

} // namespace

namespace {
struct FixedCodes {
	Huffman lit, dist;
	FixedCodes()
	{
		uint8_t l[288];
		for (int i = 0; i < 144; i++) l[i] = 8;
		for (int i = 144; i < 256; i++) l[i] = 9;
		for (int i = 256; i < 280; i++) l[i] = 7;
		for (int i = 280; i < 288; i++) l[i] = 8;
		lit.build(l, 288);
		uint8_t d[30];
		for (int i = 0; i < 30; i++) d[i] = 5;
		dist.build(d, 30);
	}
} fixed_codes;
} // namespace

bool inflate_raw(const uint8_t *in, size_t in_size, std::vector<uint8_t> &out)
{
	BitReader br { in, in + in_size };
	// The fixed codes, built once before main: decoding runs on several threads at once (texture loading).
	const Huffman &fixed_lit = fixed_codes.lit, &fixed_dist = fixed_codes.dist;
	int last = 0;
	do {
		last = (int)br.need(1);
		int type = (int)br.need(2);
		if (type == 0) {
			br.align();
			if (br.end - br.p < 4)
				return false;
			uint16_t len = (uint16_t)(br.p[0] | (br.p[1] << 8));
			br.p += 4;
			if (br.end - br.p < len)
				return false;
			out.insert(out.end(), br.p, br.p + len);
			br.p += len;
		} else if (type == 1) {
			if (!inflate_block(br, out, fixed_lit, fixed_dist))
				return false;
		} else if (type == 2) {
			int hlit = (int)br.need(5) + 257;
			int hdist = (int)br.need(5) + 1;
			int hclen = (int)br.need(4) + 4;
			static const uint8_t order[19] = { 16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
			uint8_t cl[19] = { 0 };
			for (int i = 0; i < hclen; i++)
				cl[order[i]] = (uint8_t)br.need(3);
			Huffman clh;
			clh.build(cl, 19);
			uint8_t lengths[320] = { 0 };
			int n = 0;
			while (n < hlit + hdist) {
				int sym = clh.decode(br);
				if (sym < 0 || br.overrun)
					return false;
				if (sym < 16) {
					lengths[n++] = (uint8_t)sym;
				} else if (sym == 16) {
					if (n == 0)
						return false;
					uint8_t prev = lengths[n - 1];
					int rep = 3 + (int)br.need(2);
					while (rep-- && n < 320)
						lengths[n++] = prev;
				} else if (sym == 17) {
					int rep = 3 + (int)br.need(3);
					while (rep-- && n < 320)
						lengths[n++] = 0;
				} else {
					int rep = 11 + (int)br.need(7);
					while (rep-- && n < 320)
						lengths[n++] = 0;
				}
			}
			Huffman lit, dist;
			lit.build(lengths, hlit);
			dist.build(lengths + hlit, hdist);
			if (!inflate_block(br, out, lit, dist))
				return false;
		} else {
			return false;
		}
	} while (!last);
	return true;
}

// ------------------------------------------------------------------------------------------------- PNG

namespace {

uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

int paeth(int a, int b, int c)
{
	int p = a + b - c;
	int pa = p > a ? p - a : a - p;
	int pb = p > b ? p - b : b - p;
	int pc = p > c ? p - c : c - p;
	if (pa <= pb && pa <= pc)
		return a;
	if (pb <= pc)
		return b;
	return c;
}

bool unfilter(uint8_t *data, size_t avail, int w, int h, int bpp_bits, std::vector<uint8_t> &out, size_t &used)
{
	size_t stride = ((size_t)w * bpp_bits + 7) / 8;
	int bpp = bpp_bits < 8 ? 1 : bpp_bits / 8;
	out.assign(stride * h, 0);
	used = 0;
	for (int y = 0; y < h; y++) {
		if (used + 1 + stride > avail)
			return false;
		uint8_t filter = data[used++];
		uint8_t *row = &out[stride * y];
		const uint8_t *prev = y ? &out[stride * (y - 1)] : nullptr;
		const uint8_t *src = data + used;
		used += stride;
		size_t B = (size_t)bpp < stride ? (size_t)bpp : stride;
		switch (filter) {
		case 0:
			memcpy(row, src, stride);
			break;
		case 1:
			memcpy(row, src, B);
			for (size_t x = B; x < stride; x++)
				row[x] = (uint8_t)(src[x] + row[x - bpp]);
			break;
		case 2:
			if (prev)
				for (size_t x = 0; x < stride; x++)
					row[x] = (uint8_t)(src[x] + prev[x]);
			else
				memcpy(row, src, stride);
			break;
		case 3:
			for (size_t x = 0; x < B; x++)
				row[x] = (uint8_t)(src[x] + ((prev ? prev[x] : 0) >> 1));
			for (size_t x = B; x < stride; x++)
				row[x] = (uint8_t)(src[x] + ((row[x - bpp] + (prev ? prev[x] : 0)) >> 1));
			break;
		case 4:
			if (!prev) { // Paeth with no row above is Sub
				memcpy(row, src, B);
				for (size_t x = B; x < stride; x++)
					row[x] = (uint8_t)(src[x] + row[x - bpp]);
				break;
			}
			for (size_t x = 0; x < B; x++)
				row[x] = (uint8_t)(src[x] + prev[x]);
			for (size_t x = B; x < stride; x++)
				row[x] = (uint8_t)(src[x] + paeth(row[x - bpp], prev[x], prev[x - bpp]));
			break;
		default:
			return false;
		}
	}
	return true;
}

void expand(const std::vector<uint8_t> &rows, int w, int h, int ctype, int depth, const uint8_t *palette,
	int palette_n, const uint8_t *trns, int trns_n, uint32_t *dst, int dst_stride, int dx, int dy, int sx, int sy)
{
	int channels = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : 4;
	size_t stride = ((size_t)w * channels * depth + 7) / 8;
	// The common cases straight: 8-bit RGBA, RGB without a colour key, and palettes.
	if (depth == 8 && (ctype == 6 || (ctype == 2 && trns_n < 6) || ctype == 3)) {
		uint32_t lut[256];
		if (ctype == 3)
			for (int i = 0; i < 256; i++)
				lut[i] = i < palette_n ? (uint32_t)(i < trns_n ? trns[i] : 255) << 24 | (uint32_t)palette[i * 3] << 16 |
						(uint32_t)palette[i * 3 + 1] << 8 | palette[i * 3 + 2]
										: (uint32_t)(i < trns_n ? trns[i] : 255) << 24;
		for (int y = 0; y < h; y++) {
			const uint8_t *row = &rows[stride * y];
			uint32_t *out = dst + (size_t)(dy + y * sy) * dst_stride + dx;
			if (ctype == 6)
				for (int x = 0; x < w; x++, row += 4)
					out[x * sx] = (uint32_t)row[3] << 24 | (uint32_t)row[0] << 16 | (uint32_t)row[1] << 8 | row[2];
			else if (ctype == 2)
				for (int x = 0; x < w; x++, row += 3)
					out[x * sx] = 0xFF000000u | (uint32_t)row[0] << 16 | (uint32_t)row[1] << 8 | row[2];
			else
				for (int x = 0; x < w; x++)
					out[x * sx] = lut[row[x]];
		}
		return;
	}
	for (int y = 0; y < h; y++) {
		const uint8_t *row = &rows[stride * y];
		uint32_t *out = dst + (size_t)(dy + y * sy) * dst_stride + dx;
		for (int x = 0; x < w; x++) {
			uint32_t r = 0, g = 0, b = 0, a = 255;
			auto sample = [&](int c) -> uint32_t {
				if (depth == 8)
					return row[x * channels + c];
				if (depth == 16)
					return row[(x * channels + c) * 2];
				int per = 8 / depth;
				int idx = x * channels + c;
				int byte = row[idx / per];
				int shift = 8 - depth * (idx % per + 1);
				uint32_t v = (uint32_t)(byte >> shift) & ((1u << depth) - 1);
				return ctype == 3 ? v : v * 255 / ((1u << depth) - 1);
			};
			if (ctype == 0) {
				r = g = b = sample(0);
				if (trns_n >= 2) {
					uint32_t key = (uint32_t)(trns[0] << 8 | trns[1]);
					if (depth == 16)
						key >>= 8;
					else if (depth < 8)
						key = key * 255 / ((1u << depth) - 1);
					if (r == key)
						a = 0;
				}
			} else if (ctype == 2) {
				r = sample(0); g = sample(1); b = sample(2);
				if (trns_n >= 6) {
					uint32_t kr = trns[1], kg = trns[3], kb = trns[5];
					if (depth == 16) { kr = trns[0]; kg = trns[2]; kb = trns[4]; }
					if (r == kr && g == kg && b == kb)
						a = 0;
				}
			} else if (ctype == 3) {
				uint32_t i = sample(0);
				if ((int)i < palette_n) {
					r = palette[i * 3]; g = palette[i * 3 + 1]; b = palette[i * 3 + 2];
				}
				a = (int)i < trns_n ? trns[i] : 255;
			} else if (ctype == 4) {
				r = g = b = sample(0);
				a = sample(1);
			} else {
				r = sample(0); g = sample(1); b = sample(2); a = sample(3);
			}
			out[x * sx] = a << 24 | r << 16 | g << 8 | b;
		}
	}
}

} // namespace

bool png_decode(const uint8_t *data, size_t size, std::vector<uint32_t> &pixels, int &width, int &height,
	std::string *error)
{
	auto fail = [&](const char *why) {
		if (error)
			*error = why;
		return false;
	};
	static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	if (size < 8 || memcmp(data, sig, 8))
		return fail("not a PNG");
	size_t pos = 8;
	int w = 0, h = 0, depth = 0, ctype = 0, interlace = 0;
	uint8_t palette[768];
	int palette_n = 0;
	uint8_t trns[256];
	int trns_n = 0;
	std::vector<uint8_t> idat;
	while (pos + 8 <= size) {
		uint32_t len = be32(data + pos);
		const uint8_t *type = data + pos + 4;
		const uint8_t *body = data + pos + 8;
		if (pos + 12 + len > size)
			return fail("truncated chunk");
		if (!memcmp(type, "IHDR", 4)) {
			w = (int)be32(body);
			h = (int)be32(body + 4);
			depth = body[8];
			ctype = body[9];
			interlace = body[12];
		} else if (!memcmp(type, "PLTE", 4)) {
			palette_n = (int)(len / 3);
			memcpy(palette, body, len > 768 ? 768 : len);
		} else if (!memcmp(type, "tRNS", 4)) {
			trns_n = (int)(len > 256 ? 256 : len);
			memcpy(trns, body, trns_n);
		} else if (!memcmp(type, "IDAT", 4)) {
			idat.insert(idat.end(), body, body + len);
		} else if (!memcmp(type, "IEND", 4)) {
			break;
		}
		pos += 12 + len;
	}
	if (w <= 0 || h <= 0 || idat.size() < 2)
		return fail("bad header");
	std::vector<uint8_t> raw;
	raw.reserve((size_t)w * h * 4 + h);
	if (!inflate_raw(idat.data() + 2, idat.size() - 2, raw))
		return fail("corrupt deflate stream");
	int channels = ctype == 0 ? 1 : ctype == 2 ? 3 : ctype == 3 ? 1 : ctype == 4 ? 2 : 4;
	int bpp_bits = channels * depth;
	pixels.assign((size_t)w * h, 0);
	std::vector<uint8_t> rows;
	size_t used = 0;
	if (!interlace) {
		if (!unfilter(raw.data(), raw.size(), w, h, bpp_bits, rows, used))
			return fail("bad filter");
		expand(rows, w, h, ctype, depth, palette, palette_n, trns, trns_n, pixels.data(), w, 0, 0, 1, 1);
	} else {
		static const int xs[7] = { 0, 4, 0, 2, 0, 1, 0 }, ys[7] = { 0, 0, 4, 0, 2, 0, 1 };
		static const int dxs[7] = { 8, 8, 4, 4, 2, 2, 1 }, dys[7] = { 8, 8, 8, 4, 4, 2, 2 };
		size_t offset = 0;
		for (int pass = 0; pass < 7; pass++) {
			int pw = (w - xs[pass] + dxs[pass] - 1) / dxs[pass];
			int ph = (h - ys[pass] + dys[pass] - 1) / dys[pass];
			if (pw <= 0 || ph <= 0)
				continue;
			if (!unfilter(raw.data() + offset, raw.size() - offset, pw, ph, bpp_bits, rows, used))
				return fail("bad filter");
			offset += used;
			expand(rows, pw, ph, ctype, depth, palette, palette_n, trns, trns_n, pixels.data(), w, xs[pass],
				ys[pass], dxs[pass], dys[pass]);
		}
	}
	width = w;
	height = h;
	return true;
}

// ------------------------------------------------------------------------------------------------- writing

namespace {

uint32_t crc_table[256];
bool crc_ready = false;

uint32_t crc(const uint8_t *p, size_t n, uint32_t c = 0xFFFFFFFFu)
{
	if (!crc_ready) {
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t v = i;
			for (int k = 0; k < 8; k++)
				v = v & 1 ? 0xEDB88320u ^ (v >> 1) : v >> 1;
			crc_table[i] = v;
		}
		crc_ready = true;
	}
	for (size_t i = 0; i < n; i++)
		c = crc_table[(c ^ p[i]) & 0xFF] ^ (c >> 8);
	return c;
}

void put32(std::vector<uint8_t> &v, uint32_t x)
{
	v.push_back((uint8_t)(x >> 24));
	v.push_back((uint8_t)(x >> 16));
	v.push_back((uint8_t)(x >> 8));
	v.push_back((uint8_t)x);
}

void chunk(std::vector<uint8_t> &file, const char *type, const std::vector<uint8_t> &body)
{
	put32(file, (uint32_t)body.size());
	size_t start = file.size();
	file.insert(file.end(), type, type + 4);
	file.insert(file.end(), body.begin(), body.end());
	put32(file, crc(&file[start], file.size() - start) ^ 0xFFFFFFFFu);
}

} // namespace

bool png_write(const char *path, const uint32_t *argb, int width, int height)
{
	std::vector<uint8_t> raw;
	raw.reserve((size_t)(width * 4 + 1) * height);
	for (int y = 0; y < height; y++) {
		raw.push_back(0);
		for (int x = 0; x < width; x++) {
			uint32_t p = argb[(size_t)y * width + x];
			raw.push_back((uint8_t)(p >> 16));
			raw.push_back((uint8_t)(p >> 8));
			raw.push_back((uint8_t)p);
			raw.push_back((uint8_t)(p >> 24));
		}
	}
	std::vector<uint8_t> z = { 0x78, 0x01 };
	size_t pos = 0;
	while (pos < raw.size() || raw.empty()) {
		size_t n = raw.size() - pos > 65535 ? 65535 : raw.size() - pos;
		z.push_back(pos + n >= raw.size() ? 1 : 0);
		z.push_back((uint8_t)n);
		z.push_back((uint8_t)(n >> 8));
		z.push_back((uint8_t)~n);
		z.push_back((uint8_t)(~n >> 8));
		z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
		pos += n;
		if (raw.empty())
			break;
	}
	uint32_t a = 1, b = 0;
	for (uint8_t c : raw) {
		a = (a + c) % 65521;
		b = (b + a) % 65521;
	}
	put32(z, b << 16 | a);
	std::vector<uint8_t> file = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
	std::vector<uint8_t> ihdr;
	put32(ihdr, (uint32_t)width);
	put32(ihdr, (uint32_t)height);
	ihdr.insert(ihdr.end(), { 8, 6, 0, 0, 0 });
	chunk(file, "IHDR", ihdr);
	chunk(file, "IDAT", z);
	chunk(file, "IEND", {});
	FILE *f = fopen(path, "wb");
	if (!f)
		return false;
	bool ok = fwrite(file.data(), 1, file.size(), f) == file.size();
	fclose(f);
	return ok;
}

} // namespace mq
