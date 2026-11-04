/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <optional>

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

namespace moa::graphics
{

/// The view of the light that draws the shadow map, and the matrix that finds a world point in the map.
struct ShadowView
{
	glm::mat4 view {1.0f};
	glm::mat4 projection {1.0f};
	glm::mat4 worldToMap {1.0f}; ///< To the texture coordinates (xy) and the depth (z) of the shadow map.
	glm::vec3 centre {0.0f};     ///< The centre of the sphere that the map covers.
	float radius = 0.0f;
	float texelMetres = 0.0f; ///< The size of one texel of the map in the world.
};

/// The camera part of the shadow fit: the eye, the view direction and the shape of the view.
struct ShadowCamera
{
	glm::vec3 eye {0.0f};
	glm::vec3 forward {0.0f, 0.0f, 1.0f};
	float tanHalfWidth = 1.0f;  ///< The tangent of half the horizontal field of view.
	float tanHalfHeight = 1.0f; ///< The tangent of half the vertical field of view.
	float nearPlane = 0.5f;
	float shadowDistance = 312.0f; ///< The depth from the eye up to which surfaces get shadows.
};

/// Fit an orthographic view of the light to the part of the camera view that gets shadows: a sphere around that part,
/// with its centre on the texels of the map so that the shadows do not move when the camera turns. The light view
/// also takes casters up to `casterReach` metres before the sphere.
[[nodiscard]] ShadowView FitShadowView(const ShadowCamera& camera, glm::vec3 toLight, uint16_t mapSize, float casterReach,
                                       bool homogeneousDepth, bool originBottomLeft);

/// The depth texture of the light of the scene, with its frame buffer.
class ShadowMap
{
public:
	/// Return an empty value when the GPU cannot draw to a depth texture that it compares.
	[[nodiscard]] static std::optional<ShadowMap> Create(uint16_t size);

	ShadowMap(const ShadowMap&) = delete;
	ShadowMap& operator=(const ShadowMap&) = delete;
	ShadowMap(ShadowMap&& other) noexcept;
	ShadowMap& operator=(ShadowMap&&) = delete;
	~ShadowMap();

	[[nodiscard]] uint16_t Size() const { return _size; }
	[[nodiscard]] bgfx::TextureHandle Texture() const { return _texture; }

	/// Prepare a view to draw the depth of the casters for a light view.
	void SetView(bgfx::ViewId view, const ShadowView& light) const;

private:
	ShadowMap(uint16_t size, bgfx::TextureHandle texture, bgfx::FrameBufferHandle frameBuffer);

	uint16_t _size = 0;
	bgfx::TextureHandle _texture = BGFX_INVALID_HANDLE;
	bgfx::FrameBufferHandle _frameBuffer = BGFX_INVALID_HANDLE;
};

} // namespace moa::graphics
