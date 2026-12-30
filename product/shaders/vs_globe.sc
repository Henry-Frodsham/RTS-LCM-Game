// Copyright (c) 2026 Henry Frodsham
$input a_position, a_color0, a_color1
$output v_color0

// the globe: its biomes' colours (a_color0), or while the lens is on, how rich
// each vertex is in the deposit it shows, from a_color1 (GlobeLens.h)
#include <bgfx_shader.sh>

// as GlobeLens lists them: channel, poorest, richest, rank
uniform vec4 u_lens[4];

void main()
{
	gl_Position = mul(u_modelViewProj, vec4(a_position, 1.0));
	float richness = dot(a_color1, u_lens[0]) * 255.0;
	vec3 colour = a_color0.xyz;
	if (u_lens[1].w > 0.5)
	{
		// 255 is kNoDeposit: the biome's colour, darkened
		if (richness > 254.5)
		{
			colour *= u_lens[2].w;
		}
		else
		{
			float rank = clamp(richness * u_lens[3].x + u_lens[3].y, 0.0, 1.0);
			colour = mix(u_lens[1].xyz, u_lens[2].xyz, rank);
		}
	}
	v_color0 = vec4(colour, 1.0);
}
