$input a_position, i_data0
$output v_worldPos, v_normal

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The heights of the land in metres, one texel for each sample.
SAMPLER2D(s_heights, 0);

uniform vec4 u_landGrid; // x, y: the world x and z of the first sample; z: metres between samples; w: samples on a side

// Return the height of a sample. A sample outside the grid takes the nearest edge sample.
float HeightAt(vec2 grid)
{
	vec2 cell = clamp(grid, vec2_splat(0.0), vec2_splat(u_landGrid.w - 1.0));
	return texture2DLod(s_heights, (cell + vec2_splat(0.5)) / u_landGrid.w, 0.0).x;
}

// One vertex of a patch. a_position.xy is the vertex in the cells of the patch; a_position.z is 1 for a vertex of the
// skirt, which goes down from the edge of the patch to hide gaps between patches of a different detail.
// i_data0.xy is the first sample of the patch, and i_data0.z is the number of samples for each cell (the stride).
void main()
{
	float stride = i_data0.z;
	vec2 grid = i_data0.xy + a_position.xy * stride;
	float height = HeightAt(grid);
	float left = HeightAt(grid - vec2(stride, 0.0));
	float right = HeightAt(grid + vec2(stride, 0.0));
	float back = HeightAt(grid - vec2(0.0, stride));
	float front = HeightAt(grid + vec2(0.0, stride));
	float span = 2.0 * stride * u_landGrid.z;
	v_normal = normalize(vec3(left - right, span, back - front));

	float skirt = a_position.z * stride * u_landGrid.z * 2.0;
	vec3 world = vec3(u_landGrid.x + grid.x * u_landGrid.z, height - skirt, u_landGrid.y + grid.y * u_landGrid.z);
	v_worldPos = world;
	gl_Position = mul(u_viewProj, vec4(world, 1.0));
}
