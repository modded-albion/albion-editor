/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "RenderTarget.h"

#include <array>
#include <utility>

namespace moa::graphics
{

RenderTarget::RenderTarget(RenderTarget&& other) noexcept
    : _size(other._size)
    , _frameBuffer(std::exchange(other._frameBuffer, BGFX_INVALID_HANDLE))
    , _colour(std::exchange(other._colour, BGFX_INVALID_HANDLE))
{
}

RenderTarget& RenderTarget::operator=(RenderTarget&& other) noexcept
{
	if (this != &other)
	{
		Destroy();
		_size = other._size;
		_frameBuffer = std::exchange(other._frameBuffer, BGFX_INVALID_HANDLE);
		_colour = std::exchange(other._colour, BGFX_INVALID_HANDLE);
	}
	return *this;
}

RenderTarget::~RenderTarget()
{
	Destroy();
}

void RenderTarget::Destroy()
{
	// The frame buffer owns its textures, and destroys them with it.
	if (bgfx::isValid(_frameBuffer))
	{
		bgfx::destroy(_frameBuffer);
	}
	_frameBuffer = BGFX_INVALID_HANDLE;
	_colour = BGFX_INVALID_HANDLE;
	_size = {0, 0};
}

void RenderTarget::Resize(glm::ivec2 size)
{
	if (size == _size && Valid())
	{
		return;
	}
	Destroy();
	if (size.x <= 0 || size.y <= 0)
	{
		return;
	}
	const auto width = static_cast<uint16_t>(size.x);
	const auto height = static_cast<uint16_t>(size.y);
	constexpr uint64_t k_Sampler = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
	std::array<bgfx::TextureHandle, 2> textures {
	    bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8, BGFX_TEXTURE_RT | k_Sampler),
	    bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT_WRITE_ONLY),
	};
	_colour = textures[0];
	_frameBuffer = bgfx::createFrameBuffer(static_cast<uint8_t>(textures.size()), textures.data(), true);
	_size = size;
}

} // namespace moa::graphics
