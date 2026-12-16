#version 450
// TextMeshPro's signed distance field glyphs: the atlas's alpha is the distance, 0.5 the outline of the glyph.
layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 0) out vec4 o_color;
layout(set = 0, binding = 0) uniform sampler2D u_texture;

void main()
{
	float d = texture(u_texture, v_uv).a;
	float a = clamp((d - 0.42) / 0.16, 0.0, 1.0);
	o_color = vec4(v_color.rgb, v_color.a * a);
}
