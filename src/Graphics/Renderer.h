/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <memory>
#include <optional>
#include <string_view>

#include <glm/vec2.hpp>

namespace moa
{
class Window;
}

namespace moa::graphics
{

/// The graphics API that bgfx uses. The targets are Vulkan, Direct3D 11 and 12, and WebGL 2 (OpenGL ES).
class ScreenShotCallback;

enum class RendererKind : uint8_t
{
	Auto,
	Vulkan,
	Direct3D11,
	Direct3D12,
	OpenGLES,
};

#if defined(__EMSCRIPTEN__)
constexpr RendererKind k_DefaultRendererKind = RendererKind::OpenGLES;
#else
constexpr RendererKind k_DefaultRendererKind = RendererKind::Vulkan;
#endif

/// Return the renderer for a name: auto, vulkan, d3d11, d3d12 or gles. Return an empty value for another name.
[[nodiscard]] std::optional<RendererKind> ParseRendererKind(std::string_view name);

/// Return the name that ParseRendererKind reads for this renderer.
[[nodiscard]] std::string_view RendererKindName(RendererKind kind);

/// The bgfx renderer. Only one can exist, because bgfx has one global state.
class Renderer
{
public:
	/// Start bgfx on the window with the renderer that the caller asks for. If that renderer does not start, try the
	/// renderer that bgfx thinks is best. Return an empty value when bgfx does not start. The log gets the reason.
	/// Without vsync, frames do not wait for the screen, so that a test can measure the time of a frame.
	[[nodiscard]] static std::optional<Renderer> Create(const Window& window, RendererKind kind = k_DefaultRendererKind,
	                                                    bool vsync = true);

	Renderer(const Renderer&) = delete;
	Renderer& operator=(const Renderer&) = delete;
	Renderer(Renderer&& other) noexcept;
	Renderer& operator=(Renderer&&) = delete;
	~Renderer();

	/// Change the back buffer size when the window size changes.
	void Resize(glm::ivec2 size);

	/// Clear the main view and start a frame.
	void BeginFrame();

	/// Send the frame to the GPU.
	void EndFrame();

private:
	Renderer(glm::ivec2 size, uint32_t resetFlags, std::unique_ptr<ScreenShotCallback> callback);

	glm::ivec2 _size;
	uint32_t _resetFlags = 0;
	bool _owner = true;
	/// The callbacks of bgfx: they write the screen shots that `bgfx::requestScreenShot` asks for.
	std::unique_ptr<ScreenShotCallback> _callback;
};

} // namespace moa::graphics
