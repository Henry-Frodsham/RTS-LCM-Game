$input a_position, i_data0, i_data1, i_data2, i_data3, i_data4
$output v_color0

// Copyright (c) 2026 Henry Frodsham
// units and cities, drawn instanced: one draw per mesh per view. each
// instance brings its model matrix (i_data0 to i_data3) and its owned colour
// and owner (i_data4); u_owner.y is the player whose viewport this is. the
// owner sees the owned colour (white, or red while selected), everyone else
// the same dark red. was vs_position + fs_unit with a draw per unit. houses
// are no one's (owner -1) and look the same to everyone
#include <bgfx_shader.sh>

uniform vec4 u_owner;

void main()
{
	mat4 model = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
	gl_Position = mul(u_viewProj, mul(model, vec4(a_position, 1.0)));
	// an owner of -1 is no one's, a city's house: every viewer sees its colour
	if (i_data4.w < -0.5 || abs(i_data4.w - u_owner.y) < 0.5)
	{
		v_color0 = vec4(i_data4.xyz, 1.0);
	}
	else
	{
		v_color0 = vec4(0.2, 0.04, 0.04, 1.0);
	}
}
