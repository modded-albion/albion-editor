$input a_position
$output v_worldPos, v_normal

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

uniform vec4 u_seaArea; // xy: the world x and z of the first corner; z: the width; w: the height of the sea

// One vertex of the flat sea. a_position.xy is the place of the vertex on the sea, from 0 to 1.
void main()
{
	vec3 world = vec3(u_seaArea.x + a_position.x * u_seaArea.z, u_seaArea.w, u_seaArea.y + a_position.y * u_seaArea.z);
	v_worldPos = world;
	v_normal = vec3(0.0, 1.0, 0.0);
	gl_Position = mul(u_viewProj, vec4(world, 1.0));
}
