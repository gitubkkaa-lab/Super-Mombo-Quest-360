// Draws a scene as Unity would: world renderers sorted by sorting layer, order and depth through the main camera,
// then the UI canvases.
#pragma once

#include "components.h"

namespace mq {

void render_scene(Scene &scene);

// Text layout, shared with the scripts that measure text.
struct TextLine {
	size_t begin, end;
	float width;
};
float text_scale(const Text &t, const Font &f, float size);
void layout_text(const std::string &text, const Font &f, float scale, float spacing, float max_width, bool wrap,
	std::vector<TextLine> &lines);
std::u32string utf8_decode(const std::string &s);
std::string strip_tags(const std::string &s);

} // namespace mq
