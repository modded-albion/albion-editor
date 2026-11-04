/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include <glm/vec2.hpp>

struct SDL_Window;
union SDL_Event;

namespace moa
{

struct NativeHandles
{
	void* window = nullptr;
	void* display = nullptr;
};

/// The SDL3 window of an app. It owns SDL video and the window.
class Window
{
public:
	/// Return an empty value when SDL or the window does not start. The log gets the reason.
	[[nodiscard]] static std::optional<Window> Create(const std::string& title, glm::ivec2 size);

	Window(Window&&) noexcept = default;
	Window& operator=(Window&&) noexcept = default;
	~Window();

	using EventListener = std::function<void(const SDL_Event&)>;

	/// Read all the waiting events, and give each one to the listener. Return false when the user closes the window.
	[[nodiscard]] bool PollEvents(const EventListener& listener = {});

	[[nodiscard]] glm::ivec2 GetPixelSize() const;
	[[nodiscard]] NativeHandles GetNativeHandles() const;
	[[nodiscard]] SDL_Window* GetHandle() const { return _window.get(); }

private:
	struct WindowDeleter
	{
		void operator()(SDL_Window* window) const;
	};

	explicit Window(std::unique_ptr<SDL_Window, WindowDeleter> window);

	std::unique_ptr<SDL_Window, WindowDeleter> _window;
};

} // namespace moa
