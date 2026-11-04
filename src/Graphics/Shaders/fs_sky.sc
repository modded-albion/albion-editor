$input v_texcoord0, v_ndc

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>

// The skybox of the game: three cubemaps (day, sunset and night) that blend with the time of day, and turn about the
// up axis with the sun.
SAMPLERCUBE(s_skyDay, 0);
SAMPLERCUBE(s_skySunset, 1);
SAMPLERCUBE(s_skyNight, 2);

uniform mat4 u_skyInverseViewProjection;
uniform vec4 u_skyBlend; // x: the sunset blend; y: the night blend; z, w: the cosine and the sine of the turn
uniform vec4 u_skyEye;   // xyz: the eye position

void main()
{
	vec4 far = mul(u_skyInverseViewProjection, vec4(v_ndc, 1.0, 1.0));
	vec3 direction = normalize(far.xyz / far.w - u_skyEye.xyz);
	// Turn the direction about the up axis, as the skybox shader of Unity does with its rotation.
	vec3 turned = vec3(u_skyBlend.z * direction.x - u_skyBlend.w * direction.z, direction.y,
	                   u_skyBlend.w * direction.x + u_skyBlend.z * direction.z);
	vec3 day = textureCube(s_skyDay, turned).xyz;
	vec3 sunset = textureCube(s_skySunset, turned).xyz;
	vec3 night = textureCube(s_skyNight, turned).xyz;
	vec3 colour = mix(mix(day, sunset, u_skyBlend.x), night, u_skyBlend.y);
	gl_FragColor = vec4(colour, 1.0);
}
