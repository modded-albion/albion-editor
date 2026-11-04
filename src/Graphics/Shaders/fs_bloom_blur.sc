$input v_texcoord0, v_ndc

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The blur passes of the bloom of URP: a 9-tap Gaussian across the rows that also halves the size, then a 5-tap
// Gaussian down the columns with bilinear samples.
SAMPLER2D(s_source, 0);
uniform vec4 u_bloomBlur; // xy: the step between two taps in texture coordinates; z: 1 for the 5-tap pass

void main()
{
	vec2 stepUv = u_bloomBlur.xy;
	vec3 colour;
	if (u_bloomBlur.z < 0.5)
	{
		colour = texture2D(s_source, v_texcoord0 - stepUv * 4.0).xyz * 0.01621622;
		colour += texture2D(s_source, v_texcoord0 - stepUv * 3.0).xyz * 0.05405405;
		colour += texture2D(s_source, v_texcoord0 - stepUv * 2.0).xyz * 0.12162162;
		colour += texture2D(s_source, v_texcoord0 - stepUv).xyz * 0.19459459;
		colour += texture2D(s_source, v_texcoord0).xyz * 0.22702703;
		colour += texture2D(s_source, v_texcoord0 + stepUv).xyz * 0.19459459;
		colour += texture2D(s_source, v_texcoord0 + stepUv * 2.0).xyz * 0.12162162;
		colour += texture2D(s_source, v_texcoord0 + stepUv * 3.0).xyz * 0.05405405;
		colour += texture2D(s_source, v_texcoord0 + stepUv * 4.0).xyz * 0.01621622;
	}
	else
	{
		colour = texture2D(s_source, v_texcoord0 - stepUv * 3.23076923).xyz * 0.07027027;
		colour += texture2D(s_source, v_texcoord0 - stepUv * 1.38461538).xyz * 0.31621622;
		colour += texture2D(s_source, v_texcoord0).xyz * 0.22702703;
		colour += texture2D(s_source, v_texcoord0 + stepUv * 1.38461538).xyz * 0.31621622;
		colour += texture2D(s_source, v_texcoord0 + stepUv * 3.23076923).xyz * 0.07027027;
	}
	gl_FragColor = vec4(colour, 1.0);
}
