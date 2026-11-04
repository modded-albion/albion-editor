/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// The light of the water (the sea and the water materials): the light that the editor used before it read the light
// of the game, so that the water keeps its look. The water draws after the post-processing, in colours of the screen.

uniform vec4 u_waterSunDirection; // xyz: the direction to the sun
uniform vec4 u_waterEyeFog;       // xyz: the eye position; w: the distance where the fog is at 63 percent

// A simple light for colours of the screen (not linear), for the markers and the land with no layers.
vec3 SceneLight(vec3 albedo, vec3 normal)
{
	float sun = max(dot(normal, normalize(u_waterSunDirection.xyz)), 0.0);
	float sky = 0.5 + 0.5 * normal.y;
	return albedo * (0.25 * sky + 0.85 * sun);
}

// The light on a surface, in linear colour: the sun and the sky on a diffuse surface, and a highlight of the sun that
// gets smaller and brighter as the surface gets smoother. Metal has no diffuse colour; its highlight has its colour.
vec3 SurfaceLight(vec3 albedo, vec3 normal, vec3 toEye, float metallic, float smoothness, float occlusion)
{
	vec3 toSun = normalize(u_waterSunDirection.xyz);
	vec3 sunColour = vec3(1.0, 0.96, 0.88) * 1.8;
	vec3 skyColour = vec3(0.42, 0.50, 0.62);
	vec3 groundColour = vec3(0.22, 0.20, 0.17);

	float sunLight = max(dot(normal, toSun), 0.0);
	vec3 ambient = mix(groundColour, skyColour, 0.5 + 0.5 * normal.y) * occlusion;
	vec3 diffuse = albedo * (1.0 - metallic);

	// A GGX highlight, with the Schlick approximation of the reflection at a low angle.
	vec3 halfway = normalize(toSun + toEye);
	float roughness = max(1.0 - smoothness, 0.05);
	float alpha = roughness * roughness;
	float alpha2 = alpha * alpha;
	float nh = max(dot(normal, halfway), 0.0);
	float d = nh * nh * (alpha2 - 1.0) + 1.0;
	float distribution = alpha2 / (3.14159265 * d * d);
	vec3 f0 = mix(vec3_splat(0.04), albedo, metallic);
	float vh = max(dot(toEye, halfway), 0.0);
	vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vh, 5.0);
	vec3 specular = fresnel * min(distribution * 0.25, 16.0);

	return diffuse * (ambient + sunColour * sunLight) + specular * sunColour * sunLight + f0 * ambient * 0.5 * occlusion;
}

// Give a linear colour the colour of the screen. A filmic curve (an approximation of ACES) keeps bright colours below
// white and their hue.
vec3 ToScreen(vec3 linearColour)
{
	vec3 x = max(linearColour, vec3_splat(0.0));
	vec3 mapped = saturate((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14));
	return pow(mapped, vec3_splat(1.0 / 2.2));
}

vec3 SceneFog(vec3 colour, vec3 worldPosition)
{
	float range = length(worldPosition - u_waterEyeFog.xyz);
	float fog = 1.0 - exp(-range / max(u_waterEyeFog.w, 1.0));
	return mix(colour, vec3(0.62, 0.70, 0.80), clamp(fog * 0.75, 0.0, 1.0));
}
