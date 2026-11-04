$input a_position, a_color0
$output v_color0

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The lines of the 3D view: the CPU makes a strip of two triangles for each line, in world space.
void main()
{
	v_color0 = a_color0;
	gl_Position = mul(u_viewProj, vec4(a_position, 1.0));
}
