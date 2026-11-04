/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

// The light of the 3D view, as the game sets it: one directional light (the sun, or the moon at night), the ambient
// gradient of the sky, the reflection cubemap of the sky, and the fog of the scene. The scene shaders write linear HDR
// colour. The post-processing pass maps it to the screen.

uniform vec4 u_sunDirection; // xyz: the direction to the light of the scene
uniform vec4 u_lightColour;  // rgb: the linear colour of the light, with its intensity; w: the shadow strength
uniform vec4 u_ambient[3];   // The ambient light for the up component y of a normal: [0] + [1] y + [2] (3 y y - 1)
uniform vec4 u_fogColour;    // rgb: the linear fog colour; w: the fog density (exponential squared)
uniform vec4 u_eyeFog;       // xyz: the eye position
uniform vec4 u_viewForward;  // xyz: the direction of the view; w: the intensity of the reflections

uniform mat4 u_shadowMatrix;  // From the world to the texture coordinates and the depth of the shadow map
uniform vec4 u_shadowParams;  // x: a texel in metres; y: the strength; z: a texel in the map, 0 for no shadows; w: the bias

SAMPLERCUBE(s_reflection, 7);   // The reflection cubemap of the sky, sRGB
SAMPLER2DSHADOW(s_shadowMap, 8); // The depth of the scene from the light of the scene

vec3 AmbientLight(vec3 normal)
{
	float y = normal.y;
	return max(u_ambient[0].xyz + u_ambient[1].xyz * y + u_ambient[2].xyz * (3.0 * y * y - 1.0), vec3_splat(0.0));
}

// A simple light for colours without a surface model: the markers and the land with no layers.
vec3 SceneLight(vec3 albedo, vec3 normal)
{
	float light = max(dot(normal, normalize(u_sunDirection.xyz)), 0.0);
	return albedo * (AmbientLight(normal) + u_lightColour.xyz * light);
}

// Return the part of the light of the scene that gets to a point: 1 in the light, less in a shadow. Nine samples of the
// shadow map make the edge soft. Points outside the shadow map get the full light.
float SceneShadow(vec3 worldPosition, vec3 normal)
{
	if (u_shadowParams.z <= 0.0)
	{
		return 1.0;
	}
	// Move the point along its normal by a texel, so that a surface does not shadow itself.
	vec4 position = mul(u_shadowMatrix, vec4(worldPosition + normal * u_shadowParams.x * 1.5, 1.0));
	vec3 coordinate = position.xyz / position.w;
	if (coordinate.x <= 0.0 || coordinate.x >= 1.0 || coordinate.y <= 0.0 || coordinate.y >= 1.0 || coordinate.z >= 1.0)
	{
		return 1.0;
	}
	float lit = 0.0;
	for (int y = -1; y <= 1; ++y)
	{
		for (int x = -1; x <= 1; ++x)
		{
			vec2 offset = vec2(float(x), float(y)) * u_shadowParams.z;
			lit += shadow2D(s_shadowMap, vec3(coordinate.xy + offset, coordinate.z - u_shadowParams.w));
		}
	}
	return mix(1.0, lit / 9.0, u_shadowParams.y);
}

// The light on a surface, in linear colour, with the metallic-roughness model of URP: the direct light of the sun
// (Lambert and a GGX highlight), the ambient gradient, and the reflection of the sky with the environment BRDF.
vec3 SurfaceLightShadowed(vec3 albedo, vec3 normal, vec3 toEye, float metallic, float smoothness, float occlusion,
                          float shadow)
{
	vec3 toLight = normalize(u_sunDirection.xyz);
	float perceptualRoughness = 1.0 - smoothness;
	float roughness = max(perceptualRoughness * perceptualRoughness, 0.0078125);
	float roughness2 = max(roughness * roughness, 6.103515625e-5);
	float oneMinusReflectivity = 0.96 * (1.0 - metallic);
	vec3 diffuse = albedo * oneMinusReflectivity;
	vec3 specular = mix(vec3_splat(0.04), albedo, metallic);
	float grazing = saturate(smoothness + 1.0 - oneMinusReflectivity);

	// The direct light: a GGX highlight in the form that URP uses.
	vec3 halfway = normalize(toLight + toEye);
	float nl = saturate(dot(normal, toLight));
	float nh = saturate(dot(normal, halfway));
	float lh = saturate(dot(toLight, halfway));
	float d = nh * nh * (roughness2 - 1.0) + 1.00001;
	float specularTerm = roughness2 / ((d * d) * max(0.1, lh * lh) * (roughness * 4.0 + 2.0));
	// URP clamps the highlight where it keeps colour in half floats, as the HDR target of the editor does.
	specularTerm = clamp(specularTerm, 0.0, 100.0);
	vec3 direct = (diffuse + specular * specularTerm) * u_lightColour.xyz * (nl * shadow);

	// The indirect light: the ambient gradient, and the reflection of the sky.
	float nv = saturate(dot(normal, toEye));
	vec3 reflected = reflect(-toEye, normal);
	vec3 environment = textureCube(s_reflection, reflected).xyz * u_viewForward.w;
	float fresnel = (1.0 - nv) * (1.0 - nv);
	fresnel *= fresnel;
	float surfaceReduction = 1.0 / (roughness2 + 1.0);
	vec3 environmentBrdf = surfaceReduction * mix(specular, vec3_splat(grazing), fresnel);
	vec3 indirect = (AmbientLight(normal) * diffuse + environment * environmentBrdf) * occlusion;
	return direct + indirect;
}

// The light on a surface with no shadow.
vec3 SurfaceLight(vec3 albedo, vec3 normal, vec3 toEye, float metallic, float smoothness, float occlusion)
{
	return SurfaceLightShadowed(albedo, normal, toEye, metallic, smoothness, occlusion, 1.0);
}

// The scene shaders write linear colour; the post-processing pass changes it to the colour of the screen.
vec3 ToScreen(vec3 linearColour)
{
	return linearColour;
}

// The fog of the scene: exponential squared with the depth from the eye, as the fog of Unity.
vec3 SceneFog(vec3 colour, vec3 worldPosition)
{
	float depth = max(dot(worldPosition - u_eyeFog.xyz, u_viewForward.xyz), 0.0);
	float amount = u_fogColour.w * depth;
	float visible = saturate(exp(-amount * amount));
	return mix(u_fogColour.xyz, colour, visible);
}
