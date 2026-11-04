$input v_worldPos, v_normal

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>
#include "water_lighting.sh"

// The heights of the land in metres, one texel for each sample.
SAMPLER2D(s_heights, 0);

uniform vec4 u_landGrid; // x, y: the world x and z of the first sample; z: metres between samples; w: samples on a side
uniform vec4 u_seaWater; // x: the time in seconds; y: 1 when the land heights are bound
uniform vec4 u_seaAbsorption; // xyz: how much light the water takes in each metre (red, green, blue)
uniform vec4 u_seaScattering; // xyz: the colour of deep water

// The height of the land below a point, or far below the sea outside the land.
float LandHeight(vec2 world)
{
	if (u_seaWater.y < 0.5)
	{
		return -1000.0;
	}
	// Outside the land, the sea floor goes down from the nearest edge of the land.
	vec2 grid = (world - u_landGrid.xy) / u_landGrid.z;
	vec2 edge = clamp(grid, vec2_splat(0.0), vec2_splat(u_landGrid.w - 1.0));
	float outside = length(grid - edge) * u_landGrid.z;
	return texture2DLod(s_heights, (edge + vec2_splat(0.5)) / u_landGrid.w, 0.0).x - outside * 0.1;
}

// The slope of one wave train: a direction, a length in metres, a height and a speed.
vec2 WaveSlope(vec2 position, vec2 direction, float wavelength, float height, float time)
{
	float k = 6.2831853 / wavelength;
	float speed = sqrt(9.81 / k); // Deep water waves.
	float phase = k * (dot(direction, position) - speed * time);
	return direction * (k * height * cos(phase));
}

void main()
{
	float time = u_seaWater.x;
	vec2 position = v_worldPos.xz;

	// Small waves on a calm sea. Their slopes give the normal of the surface.
	vec2 slope = WaveSlope(position, normalize(vec2(1.0, 0.3)), 23.0, 0.12, time);
	slope += WaveSlope(position, normalize(vec2(0.6, 1.0)), 11.0, 0.06, time);
	slope += WaveSlope(position, normalize(vec2(-0.7, 0.8)), 5.3, 0.025, time);
	slope += WaveSlope(position, normalize(vec2(0.9, -0.5)), 2.1, 0.01, time);
	slope += WaveSlope(position, normalize(vec2(-0.2, -1.0)), 1.3, 0.005, time);
	vec3 normal = normalize(vec3(-slope.x, 1.0, -slope.y));

	vec3 toEye = normalize(u_waterEyeFog.xyz - v_worldPos);
	float depth = max(v_worldPos.y - LandHeight(position), 0.0);

	// The light that comes back through the water to the eye, and how much of the land below the water shows.
	vec3 transmittance = exp(-u_seaAbsorption.xyz * depth * 2.0);
	float opacity = 1.0 - dot(transmittance, vec3_splat(1.0 / 3.0));
	vec3 toSun = normalize(u_waterSunDirection.xyz);
	vec3 body = u_seaScattering.xyz * (0.6 + 1.6 * max(toSun.y, 0.0));

	// The reflection of the sky, more at a low angle, and the highlight of the sun.
	float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(normal, toEye), 0.0), 5.0);
	vec3 reflected = reflect(-toEye, normal);
	vec3 sky = mix(vec3(0.55, 0.65, 0.78), vec3(0.30, 0.45, 0.70), saturate(reflected.y));
	vec3 halfway = normalize(toSun + toEye);
	float highlight = pow(max(dot(normal, halfway), 0.0), 600.0) * 30.0;
	vec3 colour = mix(body, sky, fresnel) + vec3(1.0, 0.96, 0.88) * highlight;

	// Foam where the water is shallow at the shore.
	float foam = (1.0 - smoothstep(0.0, 0.6, depth)) * (0.6 + 0.4 * sin(time * 1.3 + dot(position, vec2(0.7, 0.5))));
	colour = mix(colour, vec3_splat(0.85), saturate(foam) * 0.8);
	float alpha = saturate(max(max(opacity, fresnel), foam * 0.8));
	alpha = max(alpha, saturate(highlight));
	gl_FragColor = vec4(SceneFog(ToScreen(colour), v_worldPos), alpha);
}
