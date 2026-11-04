$input v_worldPos, v_normal

/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include <bgfx_shader.sh>
#include "scene_lighting.sh"

// The weights of the layers: four splat maps with the weights of four layers in RGBA.
SAMPLER2D(s_splat0, 1);
SAMPLER2D(s_splat1, 2);
SAMPLER2D(s_splat2, 3);
SAMPLER2D(s_splat3, 4);
// A slice for each layer: the colour in RGB and the height in A.
SAMPLER2DARRAY(s_layerColours, 5);
// A slice for each layer: the smoothness in R, the normal Y in G, the occlusion in B and the normal X in A.
SAMPLER2DARRAY(s_layerNormals, 6);

// Sample a layer with the derivatives of its texture coordinates. Near the border of two layers, the nearest pixels can
// sample other layers, so the GPU cannot find the derivatives itself.
#if BGFX_SHADER_LANGUAGE_GLSL
#define SampleLayerGrad(_sampler, _uv, _dx, _dy) textureGrad(_sampler, _uv, _dx, _dy)
#else
#define SampleLayerGrad(_sampler, _uv, _dx, _dy) _sampler.m_texture.SampleGrad(_sampler.m_sampler, _uv, _dx, _dy)
#endif

uniform vec4 u_landGrid;   // x, y: the world x and z of the first sample; z: metres between samples; w: samples on a side
uniform vec4 u_landColour; // x: the lowest height; y: the highest height; z: metres between height lines; w: 1 with layers
uniform vec4 u_landBlend;  // x: the part of the highest point in which layers blend; y: the texels of a splat map side
uniform vec4 u_landLayers[48]; // Three for each layer: UV scale and offset; tint and brightness; normal strength,
                               // smoothness, occlusion strength and contrast

// Put a layer in the list of the four layers with the largest weights. The list is sorted, largest first.
void Insert(float weight, float layer, inout vec4 best, inout vec4 index)
{
	if (weight <= best.w)
	{
		return;
	}
	if (weight <= best.z)
	{
		best.w = weight;
		index.w = layer;
		return;
	}
	best.w = best.z;
	index.w = index.z;
	if (weight <= best.y)
	{
		best.z = weight;
		index.z = layer;
		return;
	}
	best.z = best.y;
	index.z = index.y;
	if (weight <= best.x)
	{
		best.y = weight;
		index.y = layer;
		return;
	}
	best.y = best.x;
	index.y = index.x;
	best.x = weight;
	index.x = layer;
}

void InsertFour(vec4 weights, float first, inout vec4 best, inout vec4 index)
{
	Insert(weights.x, first, best, index);
	Insert(weights.y, first + 1.0, best, index);
	Insert(weights.z, first + 2.0, best, index);
	Insert(weights.w, first + 3.0, best, index);
}

// The colour (linear, with the height in A) and the packed normal of one layer at a point of the land.
void SampleLayer(float layer, vec2 landUv, vec2 dx, vec2 dy, out vec4 colour, out vec4 packedNormal)
{
	int first = int(layer) * 3;
	vec4 uvTransform = u_landLayers[first];
	vec4 tintBrightness = u_landLayers[first + 1];
	float contrast = u_landLayers[first + 2].w;
	vec3 uv = vec3(landUv * uvTransform.xy + uvTransform.zw, layer);
	colour = SampleLayerGrad(s_layerColours, uv, dx * uvTransform.xy, dy * uvTransform.xy);
	packedNormal = SampleLayerGrad(s_layerNormals, uv, dx * uvTransform.xy, dy * uvTransform.xy);
	colour.rgb = saturate((colour.rgb - 0.5) * contrast + 0.5 + tintBrightness.w) * tintBrightness.rgb;
}

// The normal of one layer in the space of the surface, with the strength of the layer.
vec3 LayerNormal(vec4 packedNormal, float layer)
{
	vec2 xy = (packedNormal.ag * 2.0 - 1.0) * u_landLayers[int(layer) * 3 + 2].x;
	return vec3(xy, sqrt(saturate(1.0 - dot(xy, xy))));
}

// Blend the weights by the heights of the layers, as the land shader of the game does.
vec4 HeightBlend(vec4 weights, vec4 heights)
{
	float total = dot(weights, vec4_splat(1.0));
	weights = total > 0.0 ? weights / total : vec4(1.0, 0.0, 0.0, 0.0);
	vec4 blended = weights * max(heights, vec4_splat(1.0 / 1024.0));
	float highest = max(max(blended.x, blended.y), max(blended.z, blended.w));
	float transition = max(u_landBlend.x * highest, 1.0 / 1024.0);
	blended = saturate((blended - (highest - transition)) / transition);
	return blended / max(dot(blended, vec4_splat(1.0)), 1.0e-5);
}

// Colour the land by height and slope, with thin lines at heights. The land uses this when it has no layers.
vec3 HeightColour(vec3 normal, vec3 worldPos)
{
	float slope = 1.0 - normal.y;
	float level = clamp((worldPos.y - u_landColour.x) / max(u_landColour.y - u_landColour.x, 1.0), 0.0, 1.0);
	vec3 low = vec3(0.30, 0.40, 0.18);
	vec3 high = vec3(0.50, 0.52, 0.32);
	vec3 rock = vec3(0.47, 0.44, 0.40);
	vec3 albedo = mix(mix(low, high, level), rock, smoothstep(0.12, 0.40, slope));
	float band = abs(fract(worldPos.y / u_landColour.z) - 0.5);
	float width = fwidth(worldPos.y / u_landColour.z);
	albedo *= mix(0.80, 1.0, smoothstep(0.0, 1.5 * width, 0.5 - band));
	// The colours above are colours of the screen; the light is linear.
	return SceneLight(pow(max(albedo, vec3_splat(0.0)), vec3_splat(2.2)), normal);
}

void main()
{
	vec3 normal = normalize(v_normal);
	if (u_landColour.w < 0.5)
	{
		gl_FragColor = vec4(SceneFog(HeightColour(normal, v_worldPos), v_worldPos), 1.0);
		return;
	}

	// The texture coordinates on the full land, from 0 to 1. The splat maps put the corners of the land on the
	// centres of their corner texels.
	float side = (u_landGrid.w - 1.0) * u_landGrid.z;
	vec2 landUv = (v_worldPos.xz - u_landGrid.xy) / side;
	vec2 splatUv = (landUv * (u_landBlend.y - 1.0) + 0.5) / u_landBlend.y;

	vec4 best = vec4_splat(-1.0);
	vec4 index = vec4_splat(0.0);
	InsertFour(texture2D(s_splat0, splatUv), 0.0, best, index);
	InsertFour(texture2D(s_splat1, splatUv), 4.0, best, index);
	InsertFour(texture2D(s_splat2, splatUv), 8.0, best, index);
	InsertFour(texture2D(s_splat3, splatUv), 12.0, best, index);
	best = max(best, vec4_splat(0.0));

	vec4 colour0;
	vec4 colour1;
	vec4 colour2;
	vec4 colour3;
	vec4 packed0;
	vec4 packed1;
	vec4 packed2;
	vec4 packed3;
	vec2 dx = dFdx(landUv);
	vec2 dy = dFdy(landUv);
	SampleLayer(index.x, landUv, dx, dy, colour0, packed0);
	SampleLayer(index.y, landUv, dx, dy, colour1, packed1);
	SampleLayer(index.z, landUv, dx, dy, colour2, packed2);
	SampleLayer(index.w, landUv, dx, dy, colour3, packed3);
	vec4 weights = HeightBlend(best, vec4(colour0.a, colour1.a, colour2.a, colour3.a));

	vec3 albedo = colour0.rgb * weights.x + colour1.rgb * weights.y + colour2.rgb * weights.z + colour3.rgb * weights.w;
	vec3 surfaceNormal = LayerNormal(packed0, index.x) * weights.x + LayerNormal(packed1, index.y) * weights.y +
	                     LayerNormal(packed2, index.z) * weights.z + LayerNormal(packed3, index.w) * weights.w;
	vec4 smoothness = vec4(packed0.r, packed1.r, packed2.r, packed3.r) +
	                  vec4(u_landLayers[int(index.x) * 3 + 2].y, u_landLayers[int(index.y) * 3 + 2].y,
	                       u_landLayers[int(index.z) * 3 + 2].y, u_landLayers[int(index.w) * 3 + 2].y);
	vec4 occlusionStrength = vec4(u_landLayers[int(index.x) * 3 + 2].z, u_landLayers[int(index.y) * 3 + 2].z,
	                              u_landLayers[int(index.z) * 3 + 2].z, u_landLayers[int(index.w) * 3 + 2].z);
	vec4 occlusion = mix(vec4_splat(1.0), vec4(packed0.b, packed1.b, packed2.b, packed3.b), saturate(occlusionStrength));

	// The surface of the land: x along world x, y along world z.
	vec3 tangent = normalize(vec3(1.0, 0.0, 0.0) - normal * normal.x);
	vec3 bitangent = cross(tangent, normal);
	vec3 shaded = normalize(tangent * surfaceNormal.x + bitangent * surfaceNormal.y + normal * surfaceNormal.z);

	vec3 toEye = normalize(u_eyeFog.xyz - v_worldPos);
	vec3 lit = SurfaceLightShadowed(albedo, shaded, toEye, 0.0, saturate(dot(smoothness, weights)), dot(occlusion, weights),
	                                SceneShadow(v_worldPos, normal));
	gl_FragColor = vec4(SceneFog(ToScreen(lit), v_worldPos), 1.0);
}
