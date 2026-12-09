// Copyright (c) 2026 Henry Frodsham
// a unit or city: u_ownedColour on its owner's viewport (white, or red
// while selected), the same dark red on everyone else's. was unit_fp.glsl
// and unit_selected_fp.glsl, whose only difference was the owned colour
#include <bgfx_shader.sh>

// x: the player who owns the object, y: the player whose viewport this is
uniform vec4 u_owner;
uniform vec4 u_ownedColour;

void main()
{
	if (abs(u_owner.x - u_owner.y) < 0.5)
	{
		gl_FragColor = u_ownedColour;
	}
	else
	{
		gl_FragColor = vec4(0.2, 0.04, 0.04, 1.0);
	}
}
