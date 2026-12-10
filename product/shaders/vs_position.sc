// Copyright (c) 2026 Henry Frodsham
$input a_position

// position only, for the meshes coloured by a uniform: units and cities,
// facing arrows, path previews. was unit_vp.glsl
#include <bgfx_shader.sh>

void main()
{
	gl_Position = mul(u_modelViewProj, vec4(a_position, 1.0));
}
