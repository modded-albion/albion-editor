$input a_position, a_normal, i_data0, i_data1
$output v_worldPos, v_normal, v_color0

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// One box for each map object. a_position is a cube from -0.5 to 0.5. i_data0.xyz is the ground point of the object
// and i_data0.w is the width of the box; the box is two widths high and stands on the point. i_data1 is the colour.
void main()
{
	float size = i_data0.w;
	vec3 world = i_data0.xyz + a_position * vec3(size, 2.0 * size, size) + vec3(0.0, size, 0.0);
	v_worldPos = world;
	v_normal = a_normal;
	v_color0 = i_data1;
	gl_Position = mul(u_viewProj, vec4(world, 1.0));
}
