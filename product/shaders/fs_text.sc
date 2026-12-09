// Copyright (c) 2026 Henry Frodsham
$input v_color0, v_texcoord0

// the atlas holds each glyph's coverage in its one channel
#include <bgfx_shader.sh>

SAMPLER2D(s_glyphs, 0);

void main()
{
	float Coverage = texture2D(s_glyphs, v_texcoord0).r;
	gl_FragColor = vec4(v_color0.rgb, v_color0.a * Coverage);
}
