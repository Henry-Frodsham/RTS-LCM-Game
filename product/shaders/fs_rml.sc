// Copyright (c) 2026 Henry Frodsham
$input v_color0, v_texcoord0

// RmlUi's texture times its vertex colour, both premultiplied. untextured
// geometry is drawn with a white texture
#include <bgfx_shader.sh>

SAMPLER2D(s_texture, 0);

void main()
{
	gl_FragColor = texture2D(s_texture, v_texcoord0) * v_color0;
}
