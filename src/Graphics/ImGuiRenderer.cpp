/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ImGuiRenderer.h"

#include <cstdint>
#include <cstring>

#include <algorithm>

#include <bgfx/embedded_shader.h>
#include <bx/math.h>
#include <imgui.h>
#include <spdlog/spdlog.h>

// Each platform embeds the shaders that cmake/ShaderCompile.cmake makes for it: the renderers of the embedded shader
// table of bgfx on that platform.
#if !defined(__EMSCRIPTEN__)
#include "Shaders/generated/glsl/fs_imgui.sc.bin.h"
#include "Shaders/generated/glsl/vs_imgui.sc.bin.h"
#endif
#if defined(_WIN32)
#include "Shaders/generated/dx11/fs_imgui.sc.bin.h"
#include "Shaders/generated/dx11/vs_imgui.sc.bin.h"
#endif
#include "Shaders/generated/essl/fs_imgui.sc.bin.h"
#include "Shaders/generated/essl/vs_imgui.sc.bin.h"
#include "Shaders/generated/spirv/fs_imgui.sc.bin.h"
#include "Shaders/generated/spirv/vs_imgui.sc.bin.h"

namespace moa::graphics
{

namespace
{
const bgfx::EmbeddedShader k_EmbeddedShaders[] = {
    BGFX_EMBEDDED_SHADER(vs_imgui),
    BGFX_EMBEDDED_SHADER(fs_imgui),
    BGFX_EMBEDDED_SHADER_END(),
};

constexpr uint64_t k_RenderState = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA |
                                   BGFX_STATE_BLEND_FUNC_SEPARATE(BGFX_STATE_BLEND_SRC_ALPHA, BGFX_STATE_BLEND_INV_SRC_ALPHA,
                                                                  BGFX_STATE_BLEND_ONE, BGFX_STATE_BLEND_INV_SRC_ALPHA);

[[nodiscard]] bgfx::TextureHandle ToHandle(ImTextureID id)
{
	return bgfx::TextureHandle {static_cast<uint16_t>(id)};
}

/// Copy a rectangle of the ImGui pixels into bgfx memory as RGBA8. ImGui gives RGBA32 or Alpha8 pixels.
[[nodiscard]] const bgfx::Memory* CopyRect(ImTextureData& texture, int x, int y, int width, int height)
{
	const auto* memory = bgfx::alloc(static_cast<uint32_t>(width * height * 4));
	for (int row = 0; row < height; ++row)
	{
		const auto* source = static_cast<const uint8_t*>(texture.GetPixelsAt(x, y + row));
		auto* destination = memory->data + static_cast<size_t>(row * width * 4);
		if (texture.Format == ImTextureFormat_RGBA32)
		{
			std::memcpy(destination, source, static_cast<size_t>(width * 4));
		}
		else
		{
			for (int column = 0; column < width; ++column)
			{
				destination[column * 4 + 0] = 255;
				destination[column * 4 + 1] = 255;
				destination[column * 4 + 2] = 255;
				destination[column * 4 + 3] = source[column];
			}
		}
	}
	return memory;
}
} // namespace

std::optional<ImGuiRenderer> ImGuiRenderer::Create(bgfx::ViewId view)
{
	const auto type = bgfx::getRendererType();
	const auto vertex = bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "vs_imgui");
	const auto fragment = bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "fs_imgui");
	const auto program = bgfx::createProgram(vertex, fragment, true);
	if (!bgfx::isValid(program))
	{
		spdlog::error("the ImGui shaders do not load for the {} renderer", bgfx::getRendererName(type));
		return std::nullopt;
	}
	const auto sampler = bgfx::createUniform("s_texture", bgfx::UniformType::Sampler);

	auto& io = ImGui::GetIO();
	io.BackendRendererName = "moa_bgfx";
	io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures;
	io.BackendFlags &= ~ImGuiBackendFlags_RendererHasViewports;
	return ImGuiRenderer(view, program, sampler);
}

ImGuiRenderer::ImGuiRenderer(bgfx::ViewId view, bgfx::ProgramHandle program, bgfx::UniformHandle sampler)
    : _view(view)
    , _program(program)
    , _sampler(sampler)
{
	_layout.begin()
	    .add(bgfx::Attrib::Position, 2, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
	    .end();
}

ImGuiRenderer::ImGuiRenderer(ImGuiRenderer&& other) noexcept
    : _view(other._view)
    , _program(other._program)
    , _sampler(other._sampler)
    , _layout(other._layout)
    , _owner(other._owner)
{
	other._owner = false;
}

ImGuiRenderer::~ImGuiRenderer()
{
	if (!_owner)
	{
		return;
	}
	// Destroy every texture that ImGui still uses, then tell ImGui that they are gone.
	if (ImGui::GetCurrentContext() != nullptr)
	{
		for (auto* texture : ImGui::GetPlatformIO().Textures)
		{
			if (texture->RefCount == 1)
			{
				DestroyTexture(*texture);
			}
		}
		auto& io = ImGui::GetIO();
		io.BackendRendererName = nullptr;
		io.BackendFlags &= ~(ImGuiBackendFlags_RendererHasVtxOffset | ImGuiBackendFlags_RendererHasTextures);
	}
	bgfx::destroy(_sampler);
	bgfx::destroy(_program);
}

ImTextureID ImGuiRenderer::ToTextureId(bgfx::TextureHandle texture)
{
	return static_cast<ImTextureID>(texture.idx);
}

void ImGuiRenderer::UpdateTexture(ImTextureData& texture) const
{
	if (texture.Status == ImTextureStatus_WantCreate)
	{
		// Make the texture with no data and then update it. bgfx makes a texture that gets data at creation immutable,
		// and ImGui adds glyphs to the font atlas later. Some renderers (OpenGL ES) then ignore the updates.
		const auto width = static_cast<uint16_t>(texture.Width);
		const auto height = static_cast<uint16_t>(texture.Height);
		const auto handle = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_NONE);
		bgfx::updateTexture2D(handle, 0, 0, 0, 0, width, height, CopyRect(texture, 0, 0, texture.Width, texture.Height));
		texture.SetTexID(ToTextureId(handle));
		texture.SetStatus(ImTextureStatus_OK);
	}
	else if (texture.Status == ImTextureStatus_WantUpdates)
	{
		const auto handle = ToHandle(texture.TexID);
		for (const auto& rect : texture.Updates)
		{
			bgfx::updateTexture2D(handle, 0, 0, rect.x, rect.y, rect.w, rect.h,
			                      CopyRect(texture, rect.x, rect.y, rect.w, rect.h));
		}
		texture.SetStatus(ImTextureStatus_OK);
	}
	else if (texture.Status == ImTextureStatus_WantDestroy && texture.UnusedFrames > 0)
	{
		DestroyTexture(texture);
	}
}

void ImGuiRenderer::DestroyTexture(ImTextureData& texture) const
{
	if (texture.TexID != ImTextureID_Invalid)
	{
		bgfx::destroy(ToHandle(texture.TexID));
	}
	texture.SetTexID(ImTextureID_Invalid);
	texture.SetStatus(ImTextureStatus_Destroyed);
}

void ImGuiRenderer::Render(ImDrawData* drawData)
{
	if (drawData->Textures != nullptr)
	{
		for (auto* texture : *drawData->Textures)
		{
			if (texture->Status != ImTextureStatus_OK)
			{
				UpdateTexture(*texture);
			}
		}
	}

	const auto width = drawData->DisplaySize.x * drawData->FramebufferScale.x;
	const auto height = drawData->DisplaySize.y * drawData->FramebufferScale.y;
	if (width <= 0.0f || height <= 0.0f)
	{
		return;
	}

	bgfx::setViewName(_view, "ImGui");
	bgfx::setViewMode(_view, bgfx::ViewMode::Sequential);
	bgfx::setViewRect(_view, 0, 0, static_cast<uint16_t>(width), static_cast<uint16_t>(height));
	const auto* caps = bgfx::getCaps();
	float projection[16];
	bx::mtxOrtho(projection, drawData->DisplayPos.x, drawData->DisplayPos.x + drawData->DisplaySize.x,
	             drawData->DisplayPos.y + drawData->DisplaySize.y, drawData->DisplayPos.y, 0.0f, 1000.0f, 0.0f,
	             caps->homogeneousDepth);
	bgfx::setViewTransform(_view, nullptr, projection);

	const auto clipOffset = drawData->DisplayPos;
	const auto clipScale = drawData->FramebufferScale;
	for (const auto* list : drawData->CmdLists)
	{
		const auto vertexCount = static_cast<uint32_t>(list->VtxBuffer.size());
		const auto indexCount = static_cast<uint32_t>(list->IdxBuffer.size());
		constexpr bool k_Index32 = sizeof(ImDrawIdx) == 4;
		if (bgfx::getAvailTransientVertexBuffer(vertexCount, _layout) != vertexCount ||
		    bgfx::getAvailTransientIndexBuffer(indexCount, k_Index32) != indexCount)
		{
			// The transient buffers are full for this frame. Skip the rest of the user interface.
			break;
		}
		bgfx::TransientVertexBuffer vertices;
		bgfx::TransientIndexBuffer indices;
		bgfx::allocTransientVertexBuffer(&vertices, vertexCount, _layout);
		bgfx::allocTransientIndexBuffer(&indices, indexCount, k_Index32);
		std::memcpy(vertices.data, list->VtxBuffer.Data, vertexCount * sizeof(ImDrawVert));
		std::memcpy(indices.data, list->IdxBuffer.Data, indexCount * sizeof(ImDrawIdx));

		for (const auto& command : list->CmdBuffer)
		{
			if (command.UserCallback != nullptr)
			{
				if (command.UserCallback != ImDrawCallback_ResetRenderState)
				{
					command.UserCallback(list, &command);
				}
				continue;
			}
			if (command.ElemCount == 0)
			{
				continue;
			}
			const auto left = std::max((command.ClipRect.x - clipOffset.x) * clipScale.x, 0.0f);
			const auto top = std::max((command.ClipRect.y - clipOffset.y) * clipScale.y, 0.0f);
			const auto right = std::min((command.ClipRect.z - clipOffset.x) * clipScale.x, width);
			const auto bottom = std::min((command.ClipRect.w - clipOffset.y) * clipScale.y, height);
			if (right <= left || bottom <= top)
			{
				continue;
			}
			bgfx::setScissor(static_cast<uint16_t>(left), static_cast<uint16_t>(top), static_cast<uint16_t>(right - left),
			                 static_cast<uint16_t>(bottom - top));
			bgfx::setState(k_RenderState);
			bgfx::setTexture(0, _sampler, ToHandle(command.GetTexID()));
			bgfx::setVertexBuffer(0, &vertices, command.VtxOffset, vertexCount - command.VtxOffset);
			bgfx::setIndexBuffer(&indices, command.IdxOffset, command.ElemCount);
			bgfx::submit(_view, _program);
		}
	}
}

} // namespace moa::graphics
