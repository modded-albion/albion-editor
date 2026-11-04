$input v_worldPos, v_normal, v_tangent, v_texcoord0

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>
#include "scene_lighting.sh"

SAMPLER2D(s_baseColour, 0);                 // sRGB
SAMPLER2D(s_normalMap, 1);
SAMPLER2D(s_occlusionRoughnessMetallic, 2); // Occlusion in R, roughness in G, metallic in B
SAMPLER2D(s_emissive, 3);                   // sRGB

uniform vec4 u_baseColour;      // Linear
uniform vec4 u_materialFlags;   // x: 1 when the material has a normal map; y: the alpha cutoff, 0 for none;
                                // zw: the size of the base map in pixels
uniform vec4 u_materialSurface; // x: metallic; y: roughness; z: 1 when the surface blends by its alpha
uniform vec4 u_emissive;        // xyz: the linear emission colour; w: the time in seconds
uniform vec4 u_materialColour;  // x: brightness; y: contrast; z: saturation of the base colour; w: 1 for water

// Return the mip level that the GPU reads for texture coordinates on a texture of a size.
float MipLevel(vec2 texcoord, vec2 size)
{
	vec2 dx = dFdx(texcoord * size);
	vec2 dy = dFdy(texcoord * size);
	return max(0.0, 0.5 * log2(max(dot(dx, dx), dot(dy, dy))));
}

// A surface of the metallic-roughness model, lit by the sun and the sky.
void main()
{
	vec4 albedo = texture2D(s_baseColour, v_texcoord0) * u_baseColour;
	vec3 adjusted = albedo.rgb * u_materialColour.x;
	adjusted = max((adjusted - 0.18) * u_materialColour.y + 0.18, vec3_splat(0.0));
	albedo.rgb = mix(vec3_splat(dot(adjusted, vec3(0.2126, 0.7152, 0.0722))), adjusted, u_materialColour.z);
	if (u_materialFlags.y > 0.0)
	{
		// The mip levels of a cut-out texture average the alpha, so leaves get thin far from the eye. Increase the
		// alpha with the mip level to keep the area of the leaves.
		float alpha = albedo.a * (1.0 + MipLevel(v_texcoord0, u_materialFlags.zw) * 0.25);
		if (alpha < u_materialFlags.y)
		{
			discard;
		}
	}
	vec3 normal = normalize(v_normal);
	bool water = u_materialColour.w > 0.5;
	if (u_materialFlags.x > 0.5)
	{
		vec3 tangent = normalize(v_tangent.xyz);
		vec3 bitangent = cross(normal, tangent) * v_tangent.w;
		vec3 mapped = texture2D(s_normalMap, v_texcoord0).xyz * 2.0 - 1.0;
		if (water)
		{
			// Two layers of ripples flow along the texture coordinates of the water, at two speeds.
			float time = u_emissive.w;
			vec3 first = texture2D(s_normalMap, v_texcoord0 * 3.0 + vec2(0.02, -0.35) * time).xyz * 2.0 - 1.0;
			vec3 second = texture2D(s_normalMap, v_texcoord0 * 5.0 + vec2(-0.05, -0.6) * time).xyz * 2.0 - 1.0;
			mapped = vec3((first.xy + second.xy) * 0.5, 1.0);
		}
		normal = normalize(tangent * mapped.x + bitangent * mapped.y + normal * mapped.z);
	}
	// A face that the eye sees from behind (for example a leaf) uses the normal on the side of the eye.
	vec3 toEye = normalize(u_eyeFog.xyz - v_worldPos);
	if (dot(normal, toEye) < 0.0)
	{
		normal = -normal;
	}

	vec3 orm = texture2D(s_occlusionRoughnessMetallic, v_texcoord0).rgb;
	float roughness = orm.g * u_materialSurface.y;
	float metallic = orm.b * u_materialSurface.x;
	vec3 emission = texture2D(s_emissive, v_texcoord0).rgb * u_emissive.rgb;
	// Water keeps its light as before; the other surfaces get the shadows of the scene.
	float shadow = water ? 1.0 : SceneShadow(v_worldPos, normalize(v_normal));
	vec3 lit = SurfaceLightShadowed(albedo.rgb, normal, toEye, metallic, 1.0 - roughness, orm.r, shadow) + emission;
	float alpha = u_materialSurface.z > 0.5 ? albedo.a : 1.0;
	if (water)
	{
		// Water reflects the sky, more at a low angle.
		float fresnel = 0.02 + 0.98 * pow(1.0 - max(dot(normal, toEye), 0.0), 5.0);
		vec3 sky = mix(vec3(0.55, 0.65, 0.78), vec3(0.30, 0.45, 0.70), saturate(reflect(-toEye, normal).y));
		lit = mix(lit, sky, fresnel);
		alpha = max(alpha, fresnel);
	}
	gl_FragColor = vec4(SceneFog(ToScreen(lit), v_worldPos), alpha);
}
