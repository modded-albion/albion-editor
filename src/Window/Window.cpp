/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "Window.h"

#include <SDL3/SDL.h>
#include <spdlog/spdlog.h>

namespace moa
{

void Window::WindowDeleter::operator()(SDL_Window* window) const
{
	SDL_DestroyWindow(window);
	SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

std::optional<Window> Window::Create(const std::string& title, glm::ivec2 size)
{
	if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
	{
		spdlog::error("SDL could not start the video subsystem: {}", SDL_GetError());
		return std::nullopt;
	}

	auto* window = SDL_CreateWindow(title.c_str(), size.x, size.y, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY);
	if (window == nullptr)
	{
		spdlog::error("SDL could not make the window: {}", SDL_GetError());
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
		return std::nullopt;
	}

	return Window(std::unique_ptr<SDL_Window, WindowDeleter>(window));
}

Window::Window(std::unique_ptr<SDL_Window, WindowDeleter> window)
    : _window(std::move(window))
{
}

Window::~Window() = default;

bool Window::PollEvents(const EventListener& listener)
{
	SDL_Event event;
	while (SDL_PollEvent(&event))
	{
		if (listener)
		{
			listener(event);
		}
		if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
		{
			return false;
		}
	}
	return true;
}

glm::ivec2 Window::GetPixelSize() const
{
	glm::ivec2 size {0, 0};
	SDL_GetWindowSizeInPixels(_window.get(), &size.x, &size.y);
	return size;
}

NativeHandles Window::GetNativeHandles() const
{
	NativeHandles handles;
	const auto properties = SDL_GetWindowProperties(_window.get());
#if defined(SDL_PLATFORM_EMSCRIPTEN)
	// bgfx finds the WebGL canvas by its CSS selector.
	static_cast<void>(properties);
	handles.window = const_cast<char*>("#canvas");
#elif defined(SDL_PLATFORM_WINDOWS)
	handles.window = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(SDL_PLATFORM_MACOS)
	handles.window = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_COCOA_WINDOW_POINTER, nullptr);
#elif defined(SDL_PLATFORM_LINUX)
	if (const auto* driver = SDL_GetCurrentVideoDriver(); driver != nullptr && SDL_strcmp(driver, "wayland") == 0)
	{
		handles.window = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
		handles.display = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
	}
	else
	{
		handles.window = reinterpret_cast<void*>(
		    static_cast<uintptr_t>(SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)));
		handles.display = SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
	}
#endif
	return handles;
}

} // namespace moa
