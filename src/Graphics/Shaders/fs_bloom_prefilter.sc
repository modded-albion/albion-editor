$input v_texcoord0, v_ndc

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The first pass of the bloom of URP: keep the light above the threshold, with a soft knee, at half resolution.
SAMPLER2D(s_source, 0);
uniform vec4 u_bloomParams; // x: the threshold; y: the knee; z: the largest value; w: the scatter

void main()
{
	vec3 colour = min(texture2D(s_source, v_texcoord0).xyz, vec3_splat(u_bloomParams.z));
	float brightness = max(colour.x, max(colour.y, colour.z));
	float threshold = u_bloomParams.x;
	float knee = u_bloomParams.y;
	float softness = clamp(brightness - threshold + knee, 0.0, 2.0 * knee);
	softness = (softness * softness) / (4.0 * knee + 1.0e-4);
	float multiplier = max(brightness - threshold, softness) / max(brightness, 1.0e-4);
	gl_FragColor = vec4(max(colour * multiplier, vec3_splat(0.0)), 1.0);
}
