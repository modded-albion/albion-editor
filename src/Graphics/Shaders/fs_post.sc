$input v_texcoord0, v_ndc

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The last pass of the post-processing of URP, with the effects that the game uses: the bloom, the vignette, the
// colour grading (exposure, contrast, colour filter and saturation) and the tone mapping. The result is sRGB for the
// screen.
SAMPLER2D(s_scene, 0);
SAMPLER2D(s_bloom, 1);

uniform vec4 u_postGrading;        // x: the exposure multiplier; y: the contrast; z: the saturation; w: the tone mapper
uniform vec4 u_postFilter;         // rgb: the colour filter; w: 1 to grade the colour
uniform vec4 u_postBloom;          // rgb: the tint multiplied by the intensity; w: 1 to add the bloom
uniform vec4 u_postVignette;       // x: the intensity; y: the smoothness; z: the roundness; w: 1 to apply the vignette
uniform vec4 u_postVignetteColour; // rgb: the colour
uniform vec4 u_postVignetteCentre; // xy: the centre

// The log encoding (ALEXA LogC) in which URP changes the contrast.
vec3 LinearToLogC(vec3 x)
{
	vec3 encoded = 0.244161 * (log2(5.555556 * x + 0.047996) * 0.30103) + 0.386036;
	vec3 straight = 5.301883 * x + 0.092819;
	return mix(straight, encoded, step(vec3_splat(0.011361), x));
}

vec3 LogCToLinear(vec3 x)
{
	vec3 decoded = (exp2((x - 0.386036) / 0.244161 * 3.32192809) - 0.047996) / 5.555556;
	vec3 straight = (x - 0.092819) / 5.301883;
	return mix(straight, decoded, step(vec3_splat(5.301883 * 0.011361 + 0.092819), x));
}

vec3 NeutralCurve(vec3 x)
{
	return ((x * (0.2 * x + 0.24 * 0.29) + 0.272 * 0.02) / (x * (0.2 * x + 0.29) + 0.272 * 0.3)) - 0.02 / 0.3;
}

vec3 Tonemap(vec3 colour, float mapper)
{
	vec3 x = max(colour, vec3_splat(0.0));
	if (mapper > 1.5)
	{
		return (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
	}
	if (mapper > 0.5)
	{
		vec3 whiteScale = vec3_splat(1.0) / NeutralCurve(vec3_splat(5.3));
		return NeutralCurve(x * whiteScale) * whiteScale;
	}
	return x;
}

vec3 LinearToSrgb(vec3 x)
{
	x = saturate(x);
	vec3 curve = 1.055 * pow(x, vec3_splat(1.0 / 2.4)) - 0.055;
	return mix(x * 12.92, curve, step(vec3_splat(0.0031308), x));
}

void main()
{
	vec3 colour = texture2D(s_scene, v_texcoord0).xyz;
	if (u_postBloom.w > 0.5)
	{
		colour += texture2D(s_bloom, v_texcoord0).xyz * u_postBloom.xyz;
	}
	if (u_postVignette.w > 0.5)
	{
		vec2 offset = abs(v_texcoord0 - u_postVignetteCentre.xy) * u_postVignette.x;
		offset.x *= u_postVignette.z;
		float factor = pow(saturate(1.0 - dot(offset, offset)), u_postVignette.y);
		colour *= mix(u_postVignetteColour.xyz, vec3_splat(1.0), factor);
	}
	if (u_postFilter.w > 0.5)
	{
		colour *= u_postGrading.x;
		vec3 logColour = (LinearToLogC(max(colour, vec3_splat(0.0))) - 0.4135884) * u_postGrading.y + 0.4135884;
		colour = max(LogCToLinear(logColour) * u_postFilter.xyz, vec3_splat(0.0));
		float luma = dot(colour, vec3(0.2126729, 0.7151522, 0.0721750));
		colour = max(vec3_splat(luma) + u_postGrading.z * (colour - vec3_splat(luma)), vec3_splat(0.0));
	}
	gl_FragColor = vec4(LinearToSrgb(Tonemap(colour, u_postGrading.w)), 1.0);
}
