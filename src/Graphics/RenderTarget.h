/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <bgfx/bgfx.h>
#include <glm/vec2.hpp>

namespace moa::graphics
{

/// A colour and depth frame buffer that a view renders to, for example the 3D view that an ImGui window shows. It
/// owns its bgfx handles.
class RenderTarget
{
public:
	RenderTarget() = default;
	RenderTarget(const RenderTarget&) = delete;
	RenderTarget& operator=(const RenderTarget&) = delete;
	RenderTarget(RenderTarget&& other) noexcept;
	RenderTarget& operator=(RenderTarget&& other) noexcept;
	~RenderTarget();

	/// Make the frame buffer again if the size changed. A size of zero removes it.
	void Resize(glm::ivec2 size);

	[[nodiscard]] bool Valid() const { return bgfx::isValid(_frameBuffer); }
	[[nodiscard]] glm::ivec2 Size() const { return _size; }
	[[nodiscard]] bgfx::FrameBufferHandle FrameBuffer() const { return _frameBuffer; }
	[[nodiscard]] bgfx::TextureHandle Colour() const { return _colour; }

private:
	void Destroy();

	glm::ivec2 _size {0, 0};
	bgfx::FrameBufferHandle _frameBuffer = BGFX_INVALID_HANDLE;
	bgfx::TextureHandle _colour = BGFX_INVALID_HANDLE;
};

} // namespace moa::graphics
