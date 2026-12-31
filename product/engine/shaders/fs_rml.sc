// Copyright (c) 2026 Henry Frodsham
$input v_color0, v_texcoord0

// RmlUi's texture times its vertex colour, both premultiplied. a negative
// texture coordinate is untextured geometry, which is the colour alone
// (RmlUiRenderer)
#include <bgfx_shader.sh>

SAMPLER2D(s_texture, 0);

void main()
{
	vec4 texel = texture2D(s_texture, v_texcoord0);
	gl_FragColor = (v_texcoord0.x < 0.0 ? vec4_splat(1.0) : texel) * v_color0;
}
