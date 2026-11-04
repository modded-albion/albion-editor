$input a_position, a_normal, a_tangent, a_texcoord0, i_data0, i_data1, i_data2, i_data3
$output v_worldPos, v_normal, v_tangent, v_texcoord0

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

uniform vec4 u_textureTransform; // xy: the scale of the texture coordinates; zw: the offset

// One instance for each place of a model part. i_data0 to i_data3 are the columns of its world matrix.
void main()
{
	mat4 model = mtxFromCols(i_data0, i_data1, i_data2, i_data3);
	vec4 world = mul(model, vec4(a_position, 1.0));
	v_worldPos = world.xyz;
	v_normal = normalize(mul(model, vec4(a_normal, 0.0)).xyz);
	v_tangent = vec4(normalize(mul(model, vec4(a_tangent.xyz, 0.0)).xyz), a_tangent.w);
	// Unity puts the texture coordinate (0, 0) at the bottom left. The images start with their top row.
	vec2 uv = a_texcoord0 * u_textureTransform.xy + u_textureTransform.zw;
	v_texcoord0 = vec2(uv.x, 1.0 - uv.y);
	gl_Position = mul(u_viewProj, world);
}
