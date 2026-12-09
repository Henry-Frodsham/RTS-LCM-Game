// Copyright (c) 2026 Henry Frodsham
// drawn in u_colour on its owner's viewport and nowhere else: a facing arrow
// (yellow) or a path preview (blue). was facing_arrow_fp.glsl and
// path_preview_fp.glsl, whose only difference was the colour
#include <bgfx_shader.sh>

// x: the player who owns the object, y: the player whose viewport this is
uniform vec4 u_owner;
uniform vec4 u_colour;

void main()
{
	if (abs(u_owner.x - u_owner.y) >= 0.5)
	{
		discard;
	}
	gl_FragColor = u_colour;
}
