// Copyright (c) 2026 Henry Frodsham
$input a_position, a_color0, a_texcoord0
$output v_color0, v_texcoord0

// RmlUi's geometry: a position in the viewport's pixels, a premultiplied
// colour and a texture coordinate (RmlUiRenderer.h)
#include <bgfx_shader.sh>

void main()
{
	gl_Position = mul(u_modelViewProj, vec4(a_position.xy, 0.0, 1.0));
	v_color0 = a_color0;
	v_texcoord0 = a_texcoord0;
}
