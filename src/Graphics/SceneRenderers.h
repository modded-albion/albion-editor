/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

namespace moa::terrain
{
class Heightfield;
struct GridRect;
} // namespace moa::terrain

namespace moa::graphics
{

struct LandMaterial;

/// The light and fog of the 3D view, in the form that the scene shaders use. The land, the models, the water and the
/// markers use the same values.
struct SceneLight
{
	glm::vec3 sunDirection {0.4f, 0.8f, -0.3f}; ///< The direction to the light of the scene (the sun or the moon).
	glm::vec3 lightColour {1.8f};               ///< Linear, with the intensity.
	float shadowStrength = 0.8f;
	std::array<glm::vec3, 3> ambient {};       ///< The ambient light for the up component y of a normal (see the shader).
	glm::vec3 fogColour {0.62f, 0.70f, 0.80f}; ///< Linear.
	float fogDensity = 0.0f;                   ///< Exponential squared, by the depth from the eye.
	glm::vec3 eye {0.0f};
	glm::vec3 viewForward {0.0f, 0.0f, 1.0f};
	float reflectionIntensity = 1.0f;
	bgfx::TextureHandle reflection = BGFX_INVALID_HANDLE; ///< The reflection cubemap. Invalid: the shaders get black.
	bgfx::TextureHandle shadowMap = BGFX_INVALID_HANDLE;  ///< The depth from the light. Invalid: no shadows.
	glm::mat4 worldToShadow {1.0f};                       ///< To the texture coordinates and the depth of the map.
	float shadowTexel = 0.0f;       ///< The size of a texel in the texture coordinates of the map. 0: no shadows.
	float shadowTexelMetres = 0.0f; ///< The size of a texel in the world.
	float shadowBias = 0.0f;        ///< The depth bias of the shadow test.
	float time = 0.0f;              ///< Seconds, for the waves and the flow of water.
	/// The light of the water: the light that the editor used before it read the light of the game. The water draws
	/// after the post-processing with this light, so that it keeps its look.
	glm::vec3 waterSunDirection {0.4f, 0.8f, -0.3f};
	float waterFogDistance = 3000.0f; ///< The distance where the fog of the water is at 63 percent.
};

/// The texture stage of the reflection cubemap in the scene shaders.
constexpr uint8_t k_ReflectionStage = 7;
/// The texture stage of the shadow map in the scene shaders.
constexpr uint8_t k_ShadowStage = 8;

/// The uniforms of the scene light. Each renderer that draws with the scene shaders owns one set.
class SceneLightUniforms
{
public:
	SceneLightUniforms();
	SceneLightUniforms(const SceneLightUniforms&) = delete;
	SceneLightUniforms& operator=(const SceneLightUniforms&) = delete;
	SceneLightUniforms(SceneLightUniforms&& other) noexcept;
	SceneLightUniforms& operator=(SceneLightUniforms&&) = delete;
	~SceneLightUniforms();

	/// Set the light uniforms and the textures of the light for the next draw.
	void Set(const SceneLight& light) const
	{
		SetUniforms(light);
		BindTextures(light);
	}

	/// Set only the light uniforms. The GPU keeps uniform values from draw to draw, so a renderer that makes many draws
	/// with the same light sets them for its first draw, and binds the textures for each draw.
	void SetUniforms(const SceneLight& light) const;

	/// Bind the reflection cubemap and the shadow map for the next draw.
	void BindTextures(const SceneLight& light) const;

	/// Set the light uniforms of the water for the next draw.
	void SetWater(const SceneLight& light) const;

private:
	bgfx::UniformHandle _sun = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _lightColour = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _ambient = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _fogColour = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _eyeFog = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _viewForward = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _reflectionSampler = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _shadowMatrix = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _shadowParams = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _shadowSampler = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _waterSun = BGFX_INVALID_HANDLE;
	bgfx::UniformHandle _waterEyeFog = BGFX_INVALID_HANDLE;
	bgfx::TextureHandle _black = BGFX_INVALID_HANDLE; ///< A black cubemap for a light with no reflection.
};

/// The land: a texture of the heights, and one small grid mesh that the GPU puts at each patch of the land. Each
/// frame, a tree of patches gives large patches far from the eye and small patches near it. The tree has some
/// hundred nodes; the frame does not go through the samples of the land.
class LandRenderer
{
public:
	/// Return an empty value when the shaders do not load or the GPU cannot read a float texture in a vertex shader.
	[[nodiscard]] static std::optional<LandRenderer> Create();

	LandRenderer(const LandRenderer&) = delete;
	LandRenderer& operator=(const LandRenderer&) = delete;
	LandRenderer(LandRenderer&& other) noexcept;
	LandRenderer& operator=(LandRenderer&&) = delete;
	~LandRenderer();

	/// Put the heights in a texture. If the GPU cannot hold the full grid, use every second sample. An empty field
	/// removes the land.
	void SetLand(const terrain::Heightfield& heights);

	/// Put the heights of a rectangle of samples of the field in the texture again, after an edit. The field must have
	/// the grid of the last `SetLand`. Only the texels of the rectangle go to the GPU.
	void UpdateLand(const terrain::Heightfield& heights, const terrain::GridRect& rect);

	[[nodiscard]] bool HasLand() const { return bgfx::isValid(_heights); }

	/// Give the land its material: the layer textures, the splat maps and the settings of the layers. With no
	/// material, the land gets a colour from its height and slope.
	void SetMaterial(std::shared_ptr<const LandMaterial> material);

	/// Return the number of patches that the last frame drew.
	[[nodiscard]] size_t PatchCount() const { return _patchCount; }

	/// Draw the sea around the land when the material of the land gives a sea level. The sea uses the light of the water
	/// and colours of the screen, so it draws after the post-processing.
	void DrawSea(bgfx::ViewId view, const SceneLight& light) const;

	/// Draw the land in a view.
	/// `viewProjection` removes patches that are outside the view.
	void Draw(bgfx::ViewId view, const glm::mat4& viewProjection, const SceneLight& light);

	/// Draw the depth of the patches of the last draw into a shadow map view. Call it in the same frame.
	void DrawShadows(bgfx::ViewId view) const;

private:
	struct Handles
	{
		bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
		bgfx::ProgramHandle shadowProgram = BGFX_INVALID_HANDLE;
		bgfx::VertexBufferHandle vertices = BGFX_INVALID_HANDLE;
		bgfx::IndexBufferHandle indices = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle heightsSampler = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle grid = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle colour = BGFX_INVALID_HANDLE;
		std::array<bgfx::UniformHandle, 4> splatSamplers {
		    {BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
		bgfx::UniformHandle layerColoursSampler = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle layerNormalsSampler = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle blend = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle layers = BGFX_INVALID_HANDLE;
		bgfx::ProgramHandle seaProgram = BGFX_INVALID_HANDLE;
		bgfx::VertexBufferHandle seaVertices = BGFX_INVALID_HANDLE;
		bgfx::IndexBufferHandle seaIndices = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle seaArea = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle seaWater = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle seaAbsorption = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle seaScattering = BGFX_INVALID_HANDLE;
	};

	explicit LandRenderer(Handles handles);
	void SetMaterialUniforms() const;
	void SelectPatches(const glm::mat4& viewProjection, glm::vec3 eye, std::vector<glm::vec4>& patches) const;

	Handles _handles;
	SceneLightUniforms _light;
	bgfx::TextureHandle _heights = BGFX_INVALID_HANDLE;
	std::shared_ptr<const LandMaterial> _material;
	int32_t _resolution = 0;
	int32_t _step = 1;        ///< The texture has every `_step` sample of the field, when the GPU cannot hold the full grid.
	glm::vec3 _origin {0.0f}; ///< The world x and z of the first sample, and the lowest height in y.
	float _spacing = 1.0f;
	float _maxHeight = 0.0f;
	size_t _patchCount = 0;
	bgfx::InstanceDataBuffer _patches {}; ///< The patches of the last draw, for the shadow map.
	bool _owner = true;
};

/// One box for a map object.
struct Marker
{
	glm::vec3 ground {0.0f}; ///< The point that the box stands on.
	float size = 1.0f;       ///< The width of the box; it is two widths high.
	glm::vec4 colour {1.0f};
};

/// The boxes of the map objects, in one draw with one instance for each box.
class MarkerRenderer
{
public:
	[[nodiscard]] static std::optional<MarkerRenderer> Create();

	MarkerRenderer(const MarkerRenderer&) = delete;
	MarkerRenderer& operator=(const MarkerRenderer&) = delete;
	MarkerRenderer(MarkerRenderer&& other) noexcept;
	MarkerRenderer& operator=(MarkerRenderer&&) = delete;
	~MarkerRenderer();

	void Draw(bgfx::ViewId view, std::span<const Marker> markers, const SceneLight& light);

private:
	struct Handles
	{
		bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
		bgfx::VertexBufferHandle vertices = BGFX_INVALID_HANDLE;
		bgfx::IndexBufferHandle indices = BGFX_INVALID_HANDLE;
	};

	explicit MarkerRenderer(Handles handles);

	Handles _handles;
	SceneLightUniforms _light;
	bool _owner = true;
};

} // namespace moa::graphics
