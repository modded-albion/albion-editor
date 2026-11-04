/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <moa/unitymesh/UnityTexture.h>

namespace moa::graphics
{

/// The six faces of a cubemap (+x, -x, +y, -y, +z, -z) as linear RGBA floats.
struct CubeFaces
{
	uint32_t size = 0;
	std::span<const float> pixels;
};

/// The sky of the 3D view: the skybox of the game behind the scene, and the reflection cubemap of the scene shaders.
/// The game blends three skyboxes and three reflection cubemaps (day, sunset and night) with the time of day.
class SkyRenderer
{
public:
	/// Return an empty value when the sky shader does not load.
	[[nodiscard]] static std::optional<SkyRenderer> Create();

	SkyRenderer(const SkyRenderer&) = delete;
	SkyRenderer& operator=(const SkyRenderer&) = delete;
	SkyRenderer(SkyRenderer&& other) noexcept;
	SkyRenderer& operator=(SkyRenderer&&) = delete;
	~SkyRenderer();

	/// Put the skyboxes and the reflection cubemaps of the day, the sunset and the night on the GPU. An absent
	/// skybox removes the skybox; an absent reflection cubemap is black.
	void SetSky(const std::array<const unitymesh::TextureMips*, 3>& skyboxes, const std::array<CubeFaces, 3>& reflections);

	[[nodiscard]] bool HasSkybox() const { return bgfx::isValid(_skyboxes[0]); }

	/// Blend the reflection cubemaps with the weights of the day, the sunset and the night. As in the game, the blend
	/// is clamped to 0 to 1 and kept as sRGB bytes.
	void UpdateReflection(const std::array<float, 3>& weights);

	/// The blended reflection cubemap, or an invalid handle when the sky has no reflection cubemaps.
	[[nodiscard]] bgfx::TextureHandle Reflection() const { return _reflection; }

	/// Draw the skybox over the whole view, behind the scene.
	void Draw(bgfx::ViewId view, const glm::mat4& viewProjection, glm::vec3 eye, float sunsetBlend, float nightBlend,
	          float rotationDegrees) const;

private:
	struct Handles
	{
		bgfx::ProgramHandle program = BGFX_INVALID_HANDLE;
		bgfx::VertexBufferHandle triangle = BGFX_INVALID_HANDLE;
		std::array<bgfx::UniformHandle, 3> samplers {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
		bgfx::UniformHandle inverseViewProjection = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle blend = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle eye = BGFX_INVALID_HANDLE;
	};

	explicit SkyRenderer(Handles handles);
	void DestroyTextures();

	Handles _handles;
	std::array<bgfx::TextureHandle, 3> _skyboxes {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}};
	bgfx::TextureHandle _reflection = BGFX_INVALID_HANDLE;
	uint32_t _reflectionSize = 0;
	std::array<std::vector<float>, 3> _reflectionSources;
	std::array<float, 3> _reflectionWeights {-1.0f, -1.0f, -1.0f};
	std::vector<uint8_t> _reflectionBytes;
	bool _owner = true;
};

} // namespace moa::graphics
