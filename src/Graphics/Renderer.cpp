/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Renderer.h"

#include <cstdint>

#include <algorithm>
#include <array>
#include <utility>

#include <bgfx/bgfx.h>
#include <bgfx/platform.h>
#include <spdlog/spdlog.h>

#include "ScreenShots.h"
#include "Window/Window.h"

#if defined(__EMSCRIPTEN__)
#include <emscripten.h>
#endif

namespace moa::graphics
{

namespace
{
constexpr bgfx::ViewId k_MainView = 0;
constexpr uint32_t k_ClearColour = 0x303845ff;
constexpr uint32_t k_VsyncFlags = BGFX_RESET_VSYNC;

constexpr std::array<std::pair<std::string_view, RendererKind>, 5> k_RendererNames {{
    {"auto", RendererKind::Auto},
    {"vulkan", RendererKind::Vulkan},
    {"d3d11", RendererKind::Direct3D11},
    {"d3d12", RendererKind::Direct3D12},
    {"gles", RendererKind::OpenGLES},
}};

[[nodiscard]] bgfx::RendererType::Enum ToBgfx(RendererKind kind)
{
	switch (kind)
	{
	case RendererKind::Vulkan:
		return bgfx::RendererType::Vulkan;
	case RendererKind::Direct3D11:
		return bgfx::RendererType::Direct3D11;
	case RendererKind::Direct3D12:
		return bgfx::RendererType::Direct3D12;
	case RendererKind::OpenGLES:
		return bgfx::RendererType::OpenGLES;
	case RendererKind::Auto:
		break;
	}
	return bgfx::RendererType::Count; // bgfx picks the best renderer for the platform.
}

/// Return true if this build of bgfx has the renderer.
[[nodiscard]] bool IsSupported(bgfx::RendererType::Enum type)
{
	std::array<bgfx::RendererType::Enum, bgfx::RendererType::Count> supported {};
	const auto count = bgfx::getSupportedRenderers(static_cast<uint8_t>(supported.size()), supported.data());
	return std::find(supported.begin(), supported.begin() + count, type) != supported.begin() + count;
}

[[nodiscard]] bool Initialise(const Window& window, bgfx::RendererType::Enum type, uint32_t resetFlags,
                              bgfx::CallbackI* callback)
{
	const auto handles = window.GetNativeHandles();
	const auto size = window.GetPixelSize();
	bgfx::Init init;
	init.type = type;
	init.platformData.nwh = handles.window;
	init.platformData.ndt = handles.display;
	init.resolution.width = static_cast<uint32_t>(size.x);
	init.resolution.height = static_cast<uint32_t>(size.y);
	init.resolution.reset = resetFlags;
	init.callback = callback;
	return bgfx::init(init);
}
} // namespace

std::optional<RendererKind> ParseRendererKind(std::string_view name)
{
	for (const auto& [text, kind] : k_RendererNames)
	{
		if (text == name)
		{
			return kind;
		}
	}
	return std::nullopt;
}

std::string_view RendererKindName(RendererKind kind)
{
	for (const auto& [text, item] : k_RendererNames)
	{
		if (item == kind)
		{
			return text;
		}
	}
	return "auto";
}

std::optional<Renderer> Renderer::Create(const Window& window, RendererKind kind, bool vsync)
{
	const uint32_t resetFlags = vsync ? k_VsyncFlags : BGFX_RESET_NONE;
#if defined(__EMSCRIPTEN__)
	// The browser has one thread for the GPU, so bgfx renders on this thread. Without this call, bgfx makes its own
	// render thread.
	bgfx::renderFrame();
#endif
	// On the desktop, bgfx renders on a thread of its own. The render thread sends the commands of a frame to the GPU
	// while this thread makes the next frame.

	// bgfx keeps a pointer to the callbacks until it stops. The renderer owns them, and stops bgfx first.
	auto callback = std::make_unique<ScreenShotCallback>();
	const auto requested = ToBgfx(kind);
	bool started = false;
	if (requested != bgfx::RendererType::Count && !IsSupported(requested))
	{
		spdlog::warn("this build of bgfx has no {} renderer", RendererKindName(kind));
	}
	else
	{
		started = Initialise(window, requested, resetFlags, callback.get());
		if (!started)
		{
			spdlog::warn("bgfx could not start the {} renderer", RendererKindName(kind));
		}
	}
	if (!started && requested != bgfx::RendererType::Count)
	{
		spdlog::info("bgfx tries the renderer that it thinks is best");
		started = Initialise(window, bgfx::RendererType::Count, resetFlags, callback.get());
	}
	if (!started)
	{
		spdlog::error("bgfx could not start");
		return std::nullopt;
	}

	spdlog::info("bgfx uses the {} renderer", bgfx::getRendererName(bgfx::getRendererType()));
	bgfx::setViewClear(k_MainView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, k_ClearColour, 1.0f, 0);
	return Renderer(window.GetPixelSize(), resetFlags, std::move(callback));
}

Renderer::Renderer(glm::ivec2 size, uint32_t resetFlags, std::unique_ptr<ScreenShotCallback> callback)
    : _size(size)
    , _resetFlags(resetFlags)
    , _callback(std::move(callback))
{
}

Renderer::Renderer(Renderer&& other) noexcept
    : _size(other._size)
    , _resetFlags(other._resetFlags)
    , _owner(other._owner)
    , _callback(std::move(other._callback))
{
	other._owner = false;
}

Renderer::~Renderer()
{
	if (_owner)
	{
		bgfx::shutdown();
	}
}

void Renderer::Resize(glm::ivec2 size)
{
	if (size == _size || size.x <= 0 || size.y <= 0)
	{
		return;
	}
	_size = size;
	bgfx::reset(static_cast<uint32_t>(size.x), static_cast<uint32_t>(size.y), _resetFlags);
}

void Renderer::BeginFrame()
{
	bgfx::setViewRect(k_MainView, 0, 0, static_cast<uint16_t>(_size.x), static_cast<uint16_t>(_size.y));
	// Submit nothing to the view, so that bgfx clears it.
	bgfx::touch(k_MainView);
	bgfx::dbgTextClear();
}

void Renderer::EndFrame()
{
	bgfx::frame();
#if defined(__EMSCRIPTEN__)
	// Give control back to the browser, so that it shows the frame and sends the input events. Asyncify lets the loop
	// of the program continue after this call.
	emscripten_sleep(0);
#endif
}

} // namespace moa::graphics
