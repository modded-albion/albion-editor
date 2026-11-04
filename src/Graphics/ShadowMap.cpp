/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ShadowMap.h"

#include <cmath>

#include <algorithm>
#include <utility>

#include <glm/geometric.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <spdlog/spdlog.h>

namespace moa::graphics
{

ShadowView FitShadowView(const ShadowCamera& camera, glm::vec3 toLight, uint16_t mapSize, float casterReach,
                         bool homogeneousDepth, bool originBottomLeft)
{
	// The smallest sphere around the part of the view frustum from the near plane to the shadow distance.
	const float nearDepth = camera.nearPlane;
	const float farDepth = std::max(camera.shadowDistance, nearDepth + 1.0f);
	const float spread2 = camera.tanHalfWidth * camera.tanHalfWidth + camera.tanHalfHeight * camera.tanHalfHeight;
	float centreDepth = (farDepth + nearDepth) * (1.0f + spread2) * 0.5f;
	centreDepth = std::min(centreDepth, farDepth);
	const float radius = std::sqrt((farDepth - centreDepth) * (farDepth - centreDepth) + farDepth * farDepth * spread2);

	ShadowView result;
	result.radius = radius;
	result.texelMetres = 2.0f * radius / static_cast<float>(mapSize);

	// The view of the light looks along the direction in which the light travels.
	const glm::vec3 travel = -glm::normalize(toLight);
	const glm::vec3 up = std::abs(travel.y) > 0.99f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	const glm::mat4 rotation = glm::lookAtLH(glm::vec3(0.0f), travel, up);
	glm::vec3 centre = camera.eye + glm::normalize(camera.forward) * centreDepth;
	glm::vec3 local = glm::vec3(rotation * glm::vec4(centre, 1.0f));
	// Keep the centre on the texels of the map, so that the edges of the shadows stay still.
	local.x = std::round(local.x / result.texelMetres) * result.texelMetres;
	local.y = std::round(local.y / result.texelMetres) * result.texelMetres;
	result.centre = glm::vec3(glm::inverse(rotation) * glm::vec4(local, 1.0f));

	result.view = rotation;
	const float nearPlane = local.z - radius - casterReach;
	const float farPlane = local.z + radius;
	result.projection =
	    homogeneousDepth
	        ? glm::orthoLH_NO(local.x - radius, local.x + radius, local.y - radius, local.y + radius, nearPlane, farPlane)
	        : glm::orthoLH_ZO(local.x - radius, local.x + radius, local.y - radius, local.y + radius, nearPlane, farPlane);
	// From clip space to the texture coordinates and the depth of the map.
	glm::mat4 crop(1.0f);
	crop[0][0] = 0.5f;
	crop[1][1] = originBottomLeft ? 0.5f : -0.5f;
	crop[2][2] = homogeneousDepth ? 0.5f : 1.0f;
	crop[3] = glm::vec4(0.5f, 0.5f, homogeneousDepth ? 0.5f : 0.0f, 1.0f);
	result.worldToMap = crop * result.projection * result.view;
	return result;
}

std::optional<ShadowMap> ShadowMap::Create(uint16_t size)
{
	const auto* caps = bgfx::getCaps();
	constexpr auto k_Format = bgfx::TextureFormat::D32F;
	if ((caps->supported & BGFX_CAPS_TEXTURE_COMPARE_LEQUAL) == 0 ||
	    (caps->formats[k_Format] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) == 0)
	{
		spdlog::warn("the GPU cannot compare a depth texture, so the 3D view has no shadows");
		return std::nullopt;
	}
	const auto texture =
	    bgfx::createTexture2D(size, size, false, 1, k_Format,
	                          BGFX_TEXTURE_RT | BGFX_SAMPLER_COMPARE_LEQUAL | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP);
	const auto frameBuffer = bgfx::createFrameBuffer(1, &texture, false);
	if (!bgfx::isValid(texture) || !bgfx::isValid(frameBuffer))
	{
		spdlog::warn("the shadow map does not make, so the 3D view has no shadows");
		return std::nullopt;
	}
	return ShadowMap(size, texture, frameBuffer);
}

ShadowMap::ShadowMap(uint16_t size, bgfx::TextureHandle texture, bgfx::FrameBufferHandle frameBuffer)
    : _size(size)
    , _texture(texture)
    , _frameBuffer(frameBuffer)
{
}

ShadowMap::ShadowMap(ShadowMap&& other) noexcept
    : _size(other._size)
    , _texture(std::exchange(other._texture, BGFX_INVALID_HANDLE))
    , _frameBuffer(std::exchange(other._frameBuffer, BGFX_INVALID_HANDLE))
{
}

ShadowMap::~ShadowMap()
{
	if (bgfx::isValid(_frameBuffer))
	{
		bgfx::destroy(_frameBuffer);
	}
	if (bgfx::isValid(_texture))
	{
		bgfx::destroy(_texture);
	}
}

void ShadowMap::SetView(bgfx::ViewId view, const ShadowView& light) const
{
	bgfx::setViewName(view, "Shadow map");
	bgfx::setViewFrameBuffer(view, _frameBuffer);
	bgfx::setViewRect(view, 0, 0, _size, _size);
	bgfx::setViewClear(view, BGFX_CLEAR_DEPTH, 0, 1.0f, 0);
	bgfx::setViewTransform(view, glm::value_ptr(light.view), glm::value_ptr(light.projection));
	bgfx::touch(view);
}

} // namespace moa::graphics
