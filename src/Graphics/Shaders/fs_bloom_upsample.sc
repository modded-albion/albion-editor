$input v_texcoord0, v_ndc

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The upsample pass of the bloom of URP: blend each level with the larger blur of the level below it.
SAMPLER2D(s_source, 0); // This level of the downsample chain
SAMPLER2D(s_lower, 1);  // The result of the level below, at half the size
uniform vec4 u_bloomParams; // w: the scatter

void main()
{
	vec3 high = texture2D(s_source, v_texcoord0).xyz;
	vec3 low = texture2D(s_lower, v_texcoord0).xyz;
	gl_FragColor = vec4(mix(high, low, u_bloomParams.w), 1.0);
}
