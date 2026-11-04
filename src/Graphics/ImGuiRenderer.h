/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <optional>

#include <bgfx/bgfx.h>
#include <imgui.h>

namespace moa::graphics
{

/// Draw Dear ImGui with bgfx. It creates, updates and destroys the textures that ImGui asks for (the font atlas),
/// and it draws each command list with a scissor rectangle.
class ImGuiRenderer
{
public:
	/// Return an empty value when the shaders do not load. Call after ImGui::CreateContext().
	[[nodiscard]] static std::optional<ImGuiRenderer> Create(bgfx::ViewId view);

	ImGuiRenderer(const ImGuiRenderer&) = delete;
	ImGuiRenderer& operator=(const ImGuiRenderer&) = delete;
	ImGuiRenderer(ImGuiRenderer&& other) noexcept;
	ImGuiRenderer& operator=(ImGuiRenderer&&) = delete;
	~ImGuiRenderer();

	/// Do the texture requests of the frame, then submit the draw lists to the view.
	void Render(ImDrawData* drawData);

	/// Make an ImGui texture identifier for a bgfx texture, so that ImGui::Image can show it.
	[[nodiscard]] static ImTextureID ToTextureId(bgfx::TextureHandle texture);

private:
	ImGuiRenderer(bgfx::ViewId view, bgfx::ProgramHandle program, bgfx::UniformHandle sampler);

	void UpdateTexture(ImTextureData& texture) const;
	void DestroyTexture(ImTextureData& texture) const;

	bgfx::ViewId _view;
	bgfx::ProgramHandle _program;
	bgfx::UniformHandle _sampler;
	bgfx::VertexLayout _layout;
	bool _owner = true;
};

} // namespace moa::graphics
