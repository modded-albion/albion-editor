/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "SceneRenderers.h"

#include <cmath>
#include <cstring>

#include <algorithm>
#include <array>
#include <string>
#include <utility>

#include <bgfx/embedded_shader.h>
#include <glm/geometric.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <moa/terrain/Heightfield.h>
#include <spdlog/spdlog.h>

#include "LandMaterial.h"

// clang-format off
#if !defined(__EMSCRIPTEN__)
#include "Shaders/generated/glsl/fs_land.sc.bin.h"
#include "Shaders/generated/glsl/vs_land.sc.bin.h"
#include "Shaders/generated/glsl/fs_marker.sc.bin.h"
#include "Shaders/generated/glsl/vs_marker.sc.bin.h"
#include "Shaders/generated/glsl/fs_sea.sc.bin.h"
#include "Shaders/generated/glsl/vs_sea.sc.bin.h"
#include "Shaders/generated/glsl/fs_shadow_land.sc.bin.h"
#endif
#if defined(_WIN32)
#include "Shaders/generated/dx11/fs_land.sc.bin.h"
#include "Shaders/generated/dx11/vs_land.sc.bin.h"
#include "Shaders/generated/dx11/fs_marker.sc.bin.h"
#include "Shaders/generated/dx11/vs_marker.sc.bin.h"
#include "Shaders/generated/dx11/fs_sea.sc.bin.h"
#include "Shaders/generated/dx11/vs_sea.sc.bin.h"
#include "Shaders/generated/dx11/fs_shadow_land.sc.bin.h"
#endif
#include "Shaders/generated/essl/fs_land.sc.bin.h"
#include "Shaders/generated/essl/vs_land.sc.bin.h"
#include "Shaders/generated/essl/fs_marker.sc.bin.h"
#include "Shaders/generated/essl/vs_marker.sc.bin.h"
#include "Shaders/generated/essl/fs_sea.sc.bin.h"
#include "Shaders/generated/essl/vs_sea.sc.bin.h"
#include "Shaders/generated/essl/fs_shadow_land.sc.bin.h"
#include "Shaders/generated/spirv/fs_land.sc.bin.h"
#include "Shaders/generated/spirv/vs_land.sc.bin.h"
#include "Shaders/generated/spirv/fs_marker.sc.bin.h"
#include "Shaders/generated/spirv/vs_marker.sc.bin.h"
#include "Shaders/generated/spirv/fs_sea.sc.bin.h"
#include "Shaders/generated/spirv/vs_sea.sc.bin.h"
#include "Shaders/generated/spirv/fs_shadow_land.sc.bin.h"
// clang-format on

namespace moa::graphics
{

namespace
{
const bgfx::EmbeddedShader k_EmbeddedShaders[] = {
    BGFX_EMBEDDED_SHADER(vs_land),        BGFX_EMBEDDED_SHADER(fs_land), BGFX_EMBEDDED_SHADER(vs_marker),
    BGFX_EMBEDDED_SHADER(fs_marker),      BGFX_EMBEDDED_SHADER(vs_sea),  BGFX_EMBEDDED_SHADER(fs_sea),
    BGFX_EMBEDDED_SHADER(fs_shadow_land), BGFX_EMBEDDED_SHADER_END(),
};

/// The cells on each side of one patch. A patch with a step of one sample covers 64 x 64 samples.
constexpr int32_t k_PatchCells = 64;
/// A node of the tree divides while the eye is nearer than this many node widths.
constexpr float k_DetailDistance = 2.2f;
/// The metres between the height lines on the land.
constexpr float k_HeightLineSpacing = 5.0f;
/// The sea reaches this far from the centre of the land on each side, to the horizon of the view.
constexpr float k_SeaReach = 12000.0f;
/// The cells on each side of the sea mesh.
constexpr int32_t k_SeaCells = 32;
/// The colours of the water of the game (its Crest ocean material): the light that the water takes in each metre, and
/// the colour of deep water.
constexpr glm::vec4 k_SeaAbsorption {0.326f, 0.167f, 0.121f, 0.0f};
constexpr glm::vec4 k_SeaScattering {0.018f, 0.045f, 0.057f, 0.0f};
constexpr uint64_t k_SeaState = BGFX_STATE_WRITE_RGB | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA | BGFX_STATE_BLEND_ALPHA;
/// Only the depth, with no culling, so that thin surfaces cast shadows from both sides.
constexpr uint64_t k_ShadowState = BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS;
constexpr uint64_t k_SceneState =
    BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LESS | BGFX_STATE_MSAA;

[[nodiscard]] bgfx::ProgramHandle LoadProgram(const char* vertex, const char* fragment)
{
	const auto type = bgfx::getRendererType();
	return bgfx::createProgram(bgfx::createEmbeddedShader(k_EmbeddedShaders, type, vertex),
	                           bgfx::createEmbeddedShader(k_EmbeddedShaders, type, fragment), true);
}

template <typename Handle>
void DestroyIfValid(Handle& handle)
{
	if (bgfx::isValid(handle))
	{
		bgfx::destroy(handle);
	}
	handle = BGFX_INVALID_HANDLE;
}

/// The vertex of the patch mesh: the place in the cells of the patch, and 1 in z for a vertex of the skirt.
struct PatchVertex
{
	float x;
	float y;
	float skirt;
};

/// Make the mesh of one patch: a grid of cells, and a skirt that goes down along each of its four edges.
void MakePatchMesh(std::vector<PatchVertex>& vertices, std::vector<uint16_t>& indices)
{
	constexpr int32_t k_Side = k_PatchCells + 1;
	for (int32_t row = 0; row < k_Side; ++row)
	{
		for (int32_t column = 0; column < k_Side; ++column)
		{
			vertices.push_back({static_cast<float>(column), static_cast<float>(row), 0.0f});
		}
	}
	const auto gridIndex = [](int32_t column, int32_t row) { return static_cast<uint16_t>(row * k_Side + column); };
	for (int32_t row = 0; row < k_PatchCells; ++row)
	{
		for (int32_t column = 0; column < k_PatchCells; ++column)
		{
			const auto a = gridIndex(column, row);
			const auto b = gridIndex(column + 1, row);
			const auto c = gridIndex(column, row + 1);
			const auto d = gridIndex(column + 1, row + 1);
			indices.insert(indices.end(), {a, c, b, b, c, d});
		}
	}
	// Each edge: the edge vertices of the grid, and a copy of each one that the vertex shader moves down.
	const std::array<std::array<int32_t, 4>, 4> edges {{
	    {0, 0, 1, 0},            // The first row: start (0, 0), step (1, 0)
	    {0, k_PatchCells, 1, 0}, // The last row
	    {0, 0, 0, 1},            // The first column
	    {k_PatchCells, 0, 0, 1}, // The last column
	}};
	for (const auto& edge : edges)
	{
		const auto first = static_cast<uint16_t>(vertices.size());
		for (int32_t i = 0; i < k_Side; ++i)
		{
			const int32_t column = edge[0] + edge[2] * i;
			const int32_t row = edge[1] + edge[3] * i;
			vertices.push_back({static_cast<float>(column), static_cast<float>(row), 1.0f});
		}
		for (int32_t i = 0; i < k_PatchCells; ++i)
		{
			const auto top0 = gridIndex(edge[0] + edge[2] * i, edge[1] + edge[3] * i);
			const auto top1 = gridIndex(edge[0] + edge[2] * (i + 1), edge[1] + edge[3] * (i + 1));
			const auto bottom0 = static_cast<uint16_t>(first + i);
			const auto bottom1 = static_cast<uint16_t>(first + i + 1);
			indices.insert(indices.end(), {top0, bottom0, top1, top1, bottom0, bottom1});
		}
	}
}

/// Return true if a vertex shader can read a texture of this format. bgfx sets the flag for this on Direct3D and
/// Vulkan. Its OpenGL backend never sets it, for any format, but OpenGL 3 and OpenGL ES 3 (WebGL 2) require vertex
/// textures. On those renderers, a format that the GPU can use as a 2D texture is enough. The land reads the
/// texture without filtering, so the format need not be filterable.
[[nodiscard]] bool VertexCanReadTexture(bgfx::TextureFormat::Enum format)
{
	const auto* caps = bgfx::getCaps();
	const auto flags = caps->formats[format];
	if ((flags & BGFX_CAPS_FORMAT_TEXTURE_VERTEX) != 0)
	{
		return true;
	}
	const bool openGl = caps->rendererType == bgfx::RendererType::OpenGL || caps->rendererType == bgfx::RendererType::OpenGLES;
	return openGl && (flags & BGFX_CAPS_FORMAT_TEXTURE_2D) != 0;
}

/// Return true if all the corners of the box are outside one plane of the view.
[[nodiscard]] bool OutsideView(const glm::mat4& viewProjection, glm::vec3 low, glm::vec3 high)
{
	std::array<glm::vec4, 8> corners;
	for (size_t i = 0; i < corners.size(); ++i)
	{
		const glm::vec3 corner((i & 1) != 0 ? high.x : low.x, (i & 2) != 0 ? high.y : low.y, (i & 4) != 0 ? high.z : low.z);
		corners[i] = viewProjection * glm::vec4(corner, 1.0f);
	}
	// The planes in clip space: -w <= x <= w, -w <= y <= w, and w > 0 for the near side.
	const std::array<glm::vec4, 5> planes {glm::vec4(1, 0, 0, 1), glm::vec4(-1, 0, 0, 1), glm::vec4(0, 1, 0, 1),
	                                       glm::vec4(0, -1, 0, 1), glm::vec4(0, 0, 0, 1)};
	return std::ranges::any_of(planes, [&](const glm::vec4& plane) {
		return std::ranges::all_of(corners, [&](const glm::vec4& corner) { return glm::dot(plane, corner) < 0.0f; });
	});
}
} // namespace

std::optional<LandRenderer> LandRenderer::Create()
{
	const auto* caps = bgfx::getCaps();
	if (!VertexCanReadTexture(bgfx::TextureFormat::R32F))
	{
		spdlog::error("the GPU cannot read a float texture in a vertex shader (bgfx gives the R32F format the flags 0x{:x}); "
		              "the 3D view cannot show the land",
		              caps->formats[bgfx::TextureFormat::R32F]);
		return std::nullopt;
	}
	if ((caps->supported & BGFX_CAPS_INSTANCING) == 0)
	{
		spdlog::error("the GPU cannot draw instances; the 3D view cannot show the land");
		return std::nullopt;
	}
	Handles handles;
	handles.program = LoadProgram("vs_land", "fs_land");
	handles.shadowProgram = LoadProgram("vs_land", "fs_shadow_land");
	if (!bgfx::isValid(handles.program))
	{
		spdlog::error("the land shaders do not load for the {} renderer", bgfx::getRendererName(bgfx::getRendererType()));
		return std::nullopt;
	}
	std::vector<PatchVertex> vertices;
	std::vector<uint16_t> indices;
	MakePatchMesh(vertices, indices);
	bgfx::VertexLayout layout;
	layout.begin().add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float).end();
	handles.vertices = bgfx::createVertexBuffer(
	    bgfx::copy(vertices.data(), static_cast<uint32_t>(vertices.size() * sizeof(PatchVertex))), layout);
	handles.indices =
	    bgfx::createIndexBuffer(bgfx::copy(indices.data(), static_cast<uint32_t>(indices.size() * sizeof(uint16_t))));
	handles.heightsSampler = bgfx::createUniform("s_heights", bgfx::UniformType::Sampler);
	handles.grid = bgfx::createUniform("u_landGrid", bgfx::UniformType::Vec4);
	handles.colour = bgfx::createUniform("u_landColour", bgfx::UniformType::Vec4);
	for (size_t i = 0; i < handles.splatSamplers.size(); ++i)
	{
		const auto name = "s_splat" + std::to_string(i);
		handles.splatSamplers[i] = bgfx::createUniform(name.c_str(), bgfx::UniformType::Sampler);
	}
	handles.layerColoursSampler = bgfx::createUniform("s_layerColours", bgfx::UniformType::Sampler);
	handles.layerNormalsSampler = bgfx::createUniform("s_layerNormals", bgfx::UniformType::Sampler);
	handles.blend = bgfx::createUniform("u_landBlend", bgfx::UniformType::Vec4);
	handles.seaProgram = LoadProgram("vs_sea", "fs_sea");
	{
		std::vector<PatchVertex> seaVertices;
		std::vector<uint16_t> seaIndices;
		constexpr int32_t k_Side = k_SeaCells + 1;
		for (int32_t row = 0; row < k_Side; ++row)
		{
			for (int32_t column = 0; column < k_Side; ++column)
			{
				seaVertices.push_back({static_cast<float>(column) / k_SeaCells, static_cast<float>(row) / k_SeaCells, 0.0f});
			}
		}
		for (int32_t row = 0; row < k_SeaCells; ++row)
		{
			for (int32_t column = 0; column < k_SeaCells; ++column)
			{
				const auto a = static_cast<uint16_t>(row * k_Side + column);
				const auto c = static_cast<uint16_t>(a + k_Side);
				seaIndices.insert(seaIndices.end(), {a, c, static_cast<uint16_t>(a + 1), static_cast<uint16_t>(a + 1), c,
				                                     static_cast<uint16_t>(c + 1)});
			}
		}
		handles.seaVertices = bgfx::createVertexBuffer(
		    bgfx::copy(seaVertices.data(), static_cast<uint32_t>(seaVertices.size() * sizeof(PatchVertex))), layout);
		handles.seaIndices =
		    bgfx::createIndexBuffer(bgfx::copy(seaIndices.data(), static_cast<uint32_t>(seaIndices.size() * sizeof(uint16_t))));
	}
	handles.seaArea = bgfx::createUniform("u_seaArea", bgfx::UniformType::Vec4);
	handles.seaWater = bgfx::createUniform("u_seaWater", bgfx::UniformType::Vec4);
	handles.seaAbsorption = bgfx::createUniform("u_seaAbsorption", bgfx::UniformType::Vec4);
	handles.seaScattering = bgfx::createUniform("u_seaScattering", bgfx::UniformType::Vec4);
	handles.layers = bgfx::createUniform("u_landLayers", bgfx::UniformType::Vec4,
	                                     static_cast<uint16_t>(k_MaxLandLayers * k_LandLayerValues));
	return LandRenderer(handles);
}

SceneLightUniforms::SceneLightUniforms()
    : _sun(bgfx::createUniform("u_sunDirection", bgfx::UniformType::Vec4))
    , _lightColour(bgfx::createUniform("u_lightColour", bgfx::UniformType::Vec4))
    , _ambient(bgfx::createUniform("u_ambient", bgfx::UniformType::Vec4, 3))
    , _fogColour(bgfx::createUniform("u_fogColour", bgfx::UniformType::Vec4))
    , _eyeFog(bgfx::createUniform("u_eyeFog", bgfx::UniformType::Vec4))
    , _viewForward(bgfx::createUniform("u_viewForward", bgfx::UniformType::Vec4))
    , _reflectionSampler(bgfx::createUniform("s_reflection", bgfx::UniformType::Sampler))
    , _shadowMatrix(bgfx::createUniform("u_shadowMatrix", bgfx::UniformType::Mat4))
    , _shadowParams(bgfx::createUniform("u_shadowParams", bgfx::UniformType::Vec4))
    , _shadowSampler(bgfx::createUniform("s_shadowMap", bgfx::UniformType::Sampler))
    , _waterSun(bgfx::createUniform("u_waterSunDirection", bgfx::UniformType::Vec4))
    , _waterEyeFog(bgfx::createUniform("u_waterEyeFog", bgfx::UniformType::Vec4))
{
	const std::array<uint32_t, 6> black {};
	_black = bgfx::createTextureCube(1, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_NONE,
	                                 bgfx::copy(black.data(), sizeof(black)));
}

SceneLightUniforms::SceneLightUniforms(SceneLightUniforms&& other) noexcept
    : _sun(std::exchange(other._sun, BGFX_INVALID_HANDLE))
    , _lightColour(std::exchange(other._lightColour, BGFX_INVALID_HANDLE))
    , _ambient(std::exchange(other._ambient, BGFX_INVALID_HANDLE))
    , _fogColour(std::exchange(other._fogColour, BGFX_INVALID_HANDLE))
    , _eyeFog(std::exchange(other._eyeFog, BGFX_INVALID_HANDLE))
    , _viewForward(std::exchange(other._viewForward, BGFX_INVALID_HANDLE))
    , _reflectionSampler(std::exchange(other._reflectionSampler, BGFX_INVALID_HANDLE))
    , _shadowMatrix(std::exchange(other._shadowMatrix, BGFX_INVALID_HANDLE))
    , _shadowParams(std::exchange(other._shadowParams, BGFX_INVALID_HANDLE))
    , _shadowSampler(std::exchange(other._shadowSampler, BGFX_INVALID_HANDLE))
    , _waterSun(std::exchange(other._waterSun, BGFX_INVALID_HANDLE))
    , _waterEyeFog(std::exchange(other._waterEyeFog, BGFX_INVALID_HANDLE))
    , _black(std::exchange(other._black, BGFX_INVALID_HANDLE))
{
}

SceneLightUniforms::~SceneLightUniforms()
{
	DestroyIfValid(_sun);
	DestroyIfValid(_lightColour);
	DestroyIfValid(_ambient);
	DestroyIfValid(_fogColour);
	DestroyIfValid(_eyeFog);
	DestroyIfValid(_viewForward);
	DestroyIfValid(_reflectionSampler);
	DestroyIfValid(_shadowMatrix);
	DestroyIfValid(_shadowParams);
	DestroyIfValid(_shadowSampler);
	DestroyIfValid(_waterSun);
	DestroyIfValid(_waterEyeFog);
	DestroyIfValid(_black);
}

void SceneLightUniforms::SetUniforms(const SceneLight& light) const
{
	const glm::vec4 sun(glm::normalize(light.sunDirection), 0.0f);
	const glm::vec4 colour(light.lightColour, light.shadowStrength);
	const std::array<glm::vec4, 3> ambient {glm::vec4(light.ambient[0], 0.0f), glm::vec4(light.ambient[1], 0.0f),
	                                        glm::vec4(light.ambient[2], 0.0f)};
	const glm::vec4 fog(light.fogColour, light.fogDensity);
	const glm::vec4 eye(light.eye, 0.0f);
	const glm::vec4 forward(light.viewForward, light.reflectionIntensity);
	bgfx::setUniform(_sun, glm::value_ptr(sun));
	bgfx::setUniform(_lightColour, glm::value_ptr(colour));
	bgfx::setUniform(_ambient, ambient.data(), 3);
	bgfx::setUniform(_fogColour, glm::value_ptr(fog));
	bgfx::setUniform(_eyeFog, glm::value_ptr(eye));
	bgfx::setUniform(_viewForward, glm::value_ptr(forward));
	const bool shadows = bgfx::isValid(light.shadowMap) && light.shadowTexel > 0.0f;
	const glm::vec4 shadowParams(light.shadowTexelMetres, light.shadowStrength, shadows ? light.shadowTexel : 0.0f,
	                             light.shadowBias);
	bgfx::setUniform(_shadowMatrix, glm::value_ptr(light.worldToShadow));
	bgfx::setUniform(_shadowParams, glm::value_ptr(shadowParams));
}

void SceneLightUniforms::SetWater(const SceneLight& light) const
{
	const glm::vec4 sun(glm::normalize(light.waterSunDirection), 0.0f);
	const glm::vec4 eyeFog(light.eye, light.waterFogDistance);
	bgfx::setUniform(_waterSun, glm::value_ptr(sun));
	bgfx::setUniform(_waterEyeFog, glm::value_ptr(eyeFog));
}

void SceneLightUniforms::BindTextures(const SceneLight& light) const
{
	bgfx::setTexture(k_ReflectionStage, _reflectionSampler, bgfx::isValid(light.reflection) ? light.reflection : _black);
	if (bgfx::isValid(light.shadowMap))
	{
		bgfx::setTexture(k_ShadowStage, _shadowSampler, light.shadowMap);
	}
}

LandRenderer::LandRenderer(Handles handles)
    : _handles(handles)
{
}

LandRenderer::LandRenderer(LandRenderer&& other) noexcept
    : _handles(other._handles)
    , _light(std::move(other._light))
    , _heights(std::exchange(other._heights, BGFX_INVALID_HANDLE))
    , _material(std::move(other._material))
    , _resolution(other._resolution)
    , _step(other._step)
    , _origin(other._origin)
    , _spacing(other._spacing)
    , _maxHeight(other._maxHeight)
    , _patchCount(other._patchCount)
    , _owner(std::exchange(other._owner, false))
{
}

LandRenderer::~LandRenderer()
{
	if (!_owner)
	{
		return;
	}
	DestroyIfValid(_heights);
	DestroyIfValid(_handles.program);
	DestroyIfValid(_handles.shadowProgram);
	DestroyIfValid(_handles.vertices);
	DestroyIfValid(_handles.indices);
	DestroyIfValid(_handles.heightsSampler);
	DestroyIfValid(_handles.grid);
	DestroyIfValid(_handles.colour);
	for (auto& sampler : _handles.splatSamplers)
	{
		DestroyIfValid(sampler);
	}
	DestroyIfValid(_handles.layerColoursSampler);
	DestroyIfValid(_handles.layerNormalsSampler);
	DestroyIfValid(_handles.blend);
	DestroyIfValid(_handles.layers);
	DestroyIfValid(_handles.seaProgram);
	DestroyIfValid(_handles.seaVertices);
	DestroyIfValid(_handles.seaIndices);
	DestroyIfValid(_handles.seaArea);
	DestroyIfValid(_handles.seaWater);
	DestroyIfValid(_handles.seaAbsorption);
	DestroyIfValid(_handles.seaScattering);
}

void LandRenderer::DrawSea(bgfx::ViewId view, const SceneLight& light) const
{
	if (!HasLand() || _material == nullptr || !_material->seaLevel || !bgfx::isValid(_handles.seaProgram))
	{
		return;
	}
	const float seaLevel = *_material->seaLevel;
	const float side = static_cast<float>(_resolution - 1) * _spacing;
	const glm::vec2 centre(_origin.x + side * 0.5f, _origin.z + side * 0.5f);
	const glm::vec4 area(centre.x - k_SeaReach, centre.y - k_SeaReach, 2.0f * k_SeaReach, seaLevel);
	const glm::vec4 grid(_origin.x, _origin.z, _spacing, static_cast<float>(_resolution));
	const glm::vec4 water(light.time, HasLand() ? 1.0f : 0.0f, 0.0f, 0.0f);
	bgfx::setUniform(_handles.seaArea, glm::value_ptr(area));
	bgfx::setUniform(_handles.grid, glm::value_ptr(grid));
	bgfx::setUniform(_handles.seaWater, glm::value_ptr(water));
	bgfx::setUniform(_handles.seaAbsorption, glm::value_ptr(k_SeaAbsorption));
	bgfx::setUniform(_handles.seaScattering, glm::value_ptr(k_SeaScattering));
	_light.SetWater(light);
	bgfx::setTexture(0, _handles.heightsSampler, _heights);
	bgfx::setVertexBuffer(0, _handles.seaVertices);
	bgfx::setIndexBuffer(_handles.seaIndices);
	bgfx::setState(k_SeaState);
	bgfx::submit(view, _handles.seaProgram);
}

void LandRenderer::SetMaterial(std::shared_ptr<const LandMaterial> material)
{
	_material = std::move(material);
}

void LandRenderer::SetMaterialUniforms() const
{
	// The splat maps hold weights at points: clamp at the edges of the land. The layers repeat.
	constexpr uint32_t k_SplatFlags = BGFX_SAMPLER_UVW_CLAMP;
	for (size_t i = 0; i < _handles.splatSamplers.size(); ++i)
	{
		const auto texture =
		    i < _material->splatMaps.size() ? _material->splatMaps[i]->Handle() : _material->splatMaps[0]->Handle();
		bgfx::setTexture(static_cast<uint8_t>(1 + i), _handles.splatSamplers[i], texture, k_SplatFlags);
	}
	bgfx::setTexture(5, _handles.layerColoursSampler, _material->colours->Handle());
	bgfx::setTexture(6, _handles.layerNormalsSampler, _material->normals->Handle());
	const float splatSide = static_cast<float>(_material->splatMaps[0]->Width());
	const glm::vec4 blend(_material->blendContrast, splatSide, 0.0f, 0.0f);
	bgfx::setUniform(_handles.blend, glm::value_ptr(blend));
	bgfx::setUniform(_handles.layers, _material->layerValues.data(), static_cast<uint16_t>(_material->layerValues.size()));
}

void LandRenderer::SetLand(const terrain::Heightfield& heights)
{
	DestroyIfValid(_heights);
	_resolution = 0;
	if (heights.Empty())
	{
		return;
	}
	const auto limit = static_cast<int32_t>(bgfx::getCaps()->limits.maxTextureSize);
	terrain::Heightfield fitted = heights;
	while (fitted.Resolution() > limit)
	{
		fitted = fitted.Halved();
	}
	if (fitted.Resolution() != heights.Resolution())
	{
		spdlog::warn("the GPU holds textures of {} texels at most; the land uses {} of {} samples on a side", limit,
		             fitted.Resolution(), heights.Resolution());
	}
	const auto side = static_cast<uint16_t>(fitted.Resolution());
	const auto samples = fitted.Heights();
	// A texture without data at the start can change later, so the editor can put edits of the land on the GPU.
	_heights = bgfx::createTexture2D(side, side, false, 1, bgfx::TextureFormat::R32F,
	                                 BGFX_SAMPLER_POINT | BGFX_SAMPLER_UVW_CLAMP, nullptr);
	bgfx::updateTexture2D(_heights, 0, 0, 0, 0, side, side,
	                      bgfx::copy(samples.data(), static_cast<uint32_t>(samples.size_bytes())));
	_resolution = fitted.Resolution();
	_step = (heights.Resolution() - 1) / std::max(fitted.Resolution() - 1, 1);
	_origin = {fitted.Origin()[0], fitted.MinHeight(), fitted.Origin()[1]};
	_spacing = fitted.Spacing()[0];
	_maxHeight = fitted.MaxHeight();
}

void LandRenderer::UpdateLand(const terrain::Heightfield& heights, const terrain::GridRect& rect)
{
	if (!HasLand() || rect.Empty() || (heights.Resolution() - 1) != (_resolution - 1) * _step)
	{
		return;
	}
	// The texels whose samples are in the rectangle.
	const int32_t first = (rect.column + _step - 1) / _step;
	const int32_t firstRow = (rect.row + _step - 1) / _step;
	const int32_t end = std::min((rect.EndColumn() - 1) / _step + 1, _resolution);
	const int32_t endRow = std::min((rect.EndRow() - 1) / _step + 1, _resolution);
	if (end <= first || endRow <= firstRow)
	{
		return;
	}
	const auto width = static_cast<uint16_t>(end - first);
	const auto height = static_cast<uint16_t>(endRow - firstRow);
	const auto* memory = bgfx::alloc(static_cast<uint32_t>(width) * height * sizeof(float));
	auto* texels = reinterpret_cast<float*>(memory->data);
	for (int32_t row = firstRow; row < endRow; ++row)
	{
		for (int32_t column = first; column < end; ++column)
		{
			*texels++ = heights.Sample(column * _step, row * _step);
		}
	}
	bgfx::updateTexture2D(_heights, 0, 0, static_cast<uint16_t>(first), static_cast<uint16_t>(firstRow), width, height, memory);
	// The bounds of the patches grow when the land gets higher or lower than before.
	_origin.y = std::min(_origin.y, heights.MinHeight());
	_maxHeight = std::max(_maxHeight, heights.MaxHeight());
}

void LandRenderer::SelectPatches(const glm::mat4& viewProjection, glm::vec3 eye, std::vector<glm::vec4>& patches) const
{
	// A node is a square of cells: its first sample (column, row) and its width in cells.
	struct Node
	{
		float column;
		float row;
		float cells;
	};
	const auto rootCells = static_cast<float>(_resolution - 1);
	std::vector<Node> stack {{0.0f, 0.0f, rootCells}};
	while (!stack.empty())
	{
		const auto node = stack.back();
		stack.pop_back();
		const glm::vec3 low(_origin.x + node.column * _spacing, _origin.y, _origin.z + node.row * _spacing);
		const float width = node.cells * _spacing;
		const glm::vec3 high(low.x + width, _maxHeight, low.z + width);
		if (OutsideView(viewProjection, low, high))
		{
			continue;
		}
		const glm::vec3 nearest = glm::clamp(eye, low, high);
		const bool divide =
		    node.cells > static_cast<float>(k_PatchCells) && glm::length(eye - nearest) < width * k_DetailDistance;
		if (!divide)
		{
			patches.emplace_back(node.column, node.row, node.cells / static_cast<float>(k_PatchCells), 0.0f);
			continue;
		}
		const float half = node.cells * 0.5f;
		stack.push_back({node.column, node.row, half});
		stack.push_back({node.column + half, node.row, half});
		stack.push_back({node.column, node.row + half, half});
		stack.push_back({node.column + half, node.row + half, half});
	}
}

void LandRenderer::DrawShadows(bgfx::ViewId view) const
{
	if (_patchCount == 0 || !bgfx::isValid(_handles.shadowProgram))
	{
		return;
	}
	const glm::vec4 grid(_origin.x, _origin.z, _spacing, static_cast<float>(_resolution));
	bgfx::setUniform(_handles.grid, glm::value_ptr(grid));
	bgfx::setTexture(0, _handles.heightsSampler, _heights);
	bgfx::setVertexBuffer(0, _handles.vertices);
	bgfx::setIndexBuffer(_handles.indices);
	bgfx::setInstanceDataBuffer(&_patches);
	bgfx::setState(k_ShadowState);
	bgfx::submit(view, _handles.shadowProgram);
}

void LandRenderer::Draw(bgfx::ViewId view, const glm::mat4& viewProjection, const SceneLight& light)
{
	_patchCount = 0;
	if (!HasLand())
	{
		return;
	}
	std::vector<glm::vec4> patches;
	SelectPatches(viewProjection, light.eye, patches);
	const auto count = static_cast<uint32_t>(patches.size());
	if (count == 0 || bgfx::getAvailInstanceDataBuffer(count, sizeof(glm::vec4)) < count)
	{
		return;
	}
	bgfx::InstanceDataBuffer instances;
	bgfx::allocInstanceDataBuffer(&instances, count, sizeof(glm::vec4));
	std::memcpy(instances.data, patches.data(), patches.size() * sizeof(glm::vec4));
	_patchCount = patches.size();
	_patches = instances;

	const glm::vec4 grid(_origin.x, _origin.z, _spacing, static_cast<float>(_resolution));
	const bool layered = _material != nullptr && !_material->splatMaps.empty();
	const glm::vec4 colour(_origin.y, _maxHeight, k_HeightLineSpacing, layered ? 1.0f : 0.0f);
	bgfx::setUniform(_handles.grid, glm::value_ptr(grid));
	bgfx::setUniform(_handles.colour, glm::value_ptr(colour));
	_light.Set(light);
	bgfx::setTexture(0, _handles.heightsSampler, _heights);
	if (layered)
	{
		SetMaterialUniforms();
	}
	bgfx::setVertexBuffer(0, _handles.vertices);
	bgfx::setIndexBuffer(_handles.indices);
	bgfx::setInstanceDataBuffer(&instances);
	bgfx::setState(k_SceneState);
	bgfx::submit(view, _handles.program);
}

std::optional<MarkerRenderer> MarkerRenderer::Create()
{
	if ((bgfx::getCaps()->supported & BGFX_CAPS_INSTANCING) == 0)
	{
		spdlog::error("the GPU cannot draw instances; the 3D view cannot show the map objects");
		return std::nullopt;
	}
	Handles handles;
	handles.program = LoadProgram("vs_marker", "fs_marker");
	if (!bgfx::isValid(handles.program))
	{
		spdlog::error("the marker shaders do not load for the {} renderer", bgfx::getRendererName(bgfx::getRendererType()));
		return std::nullopt;
	}
	// A cube from -0.5 to 0.5, with four vertices for each face so that each face has its own normal.
	struct CubeVertex
	{
		float x, y, z;
		float nx, ny, nz;
	};
	std::vector<CubeVertex> vertices;
	std::vector<uint16_t> indices;
	const std::array<glm::vec3, 6> normals {glm::vec3(1, 0, 0),  glm::vec3(-1, 0, 0), glm::vec3(0, 1, 0),
	                                        glm::vec3(0, -1, 0), glm::vec3(0, 0, 1),  glm::vec3(0, 0, -1)};
	for (const auto& normal : normals)
	{
		// Two directions across the face.
		const glm::vec3 across = std::abs(normal.y) > 0.5f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
		const glm::vec3 other = glm::cross(normal, across);
		const auto first = static_cast<uint16_t>(vertices.size());
		for (const auto& [a, b] :
		     std::array<std::pair<float, float>, 4> {{{-0.5f, -0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}, {-0.5f, 0.5f}}})
		{
			const glm::vec3 position = normal * 0.5f + across * a + other * b;
			vertices.push_back({position.x, position.y, position.z, normal.x, normal.y, normal.z});
		}
		indices.insert(indices.end(), {first, static_cast<uint16_t>(first + 1), static_cast<uint16_t>(first + 2), first,
		                               static_cast<uint16_t>(first + 2), static_cast<uint16_t>(first + 3)});
	}
	bgfx::VertexLayout layout;
	layout.begin()
	    .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
	    .end();
	handles.vertices = bgfx::createVertexBuffer(
	    bgfx::copy(vertices.data(), static_cast<uint32_t>(vertices.size() * sizeof(CubeVertex))), layout);
	handles.indices =
	    bgfx::createIndexBuffer(bgfx::copy(indices.data(), static_cast<uint32_t>(indices.size() * sizeof(uint16_t))));
	return MarkerRenderer(handles);
}

MarkerRenderer::MarkerRenderer(Handles handles)
    : _handles(handles)
{
}

MarkerRenderer::MarkerRenderer(MarkerRenderer&& other) noexcept
    : _handles(other._handles)
    , _light(std::move(other._light))
    , _owner(std::exchange(other._owner, false))
{
}

MarkerRenderer::~MarkerRenderer()
{
	if (!_owner)
	{
		return;
	}
	DestroyIfValid(_handles.program);
	DestroyIfValid(_handles.vertices);
	DestroyIfValid(_handles.indices);
}

void MarkerRenderer::Draw(bgfx::ViewId view, std::span<const Marker> markers, const SceneLight& light)
{
	const auto count = static_cast<uint32_t>(markers.size());
	constexpr uint16_t k_Stride = sizeof(glm::vec4) * 2;
	if (count == 0 || bgfx::getAvailInstanceDataBuffer(count, k_Stride) < count)
	{
		return;
	}
	bgfx::InstanceDataBuffer instances;
	bgfx::allocInstanceDataBuffer(&instances, count, k_Stride);
	auto* data = reinterpret_cast<glm::vec4*>(instances.data);
	for (const auto& marker : markers)
	{
		*data++ = glm::vec4(marker.ground, marker.size);
		*data++ = marker.colour;
	}
	_light.Set(light);
	bgfx::setVertexBuffer(0, _handles.vertices);
	bgfx::setIndexBuffer(_handles.indices);
	bgfx::setInstanceDataBuffer(&instances);
	bgfx::setState(k_SceneState);
	bgfx::submit(view, _handles.program);
}

} // namespace moa::graphics
