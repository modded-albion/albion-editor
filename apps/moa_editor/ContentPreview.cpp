/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "ContentPreview.h"

#include <cmath>
#include <cstdint>

#include <algorithm>
#include <array>
#include <utility>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "Graphics/ImGuiRenderer.h"
#include "Graphics/SceneRenderers.h"
#include "Resources/ResourceTypes.h"

namespace moa::editor
{
namespace
{
constexpr uint32_t k_Background = 0x40362eff; ///< RGBA for the clear of bgfx.
constexpr float k_FieldOfView = 40.0f;        ///< Degrees, vertical.
} // namespace

void AddBoxLines(std::vector<graphics::LineSegment>& lines, const glm::mat4& world, glm::vec3 low, glm::vec3 high,
                 uint32_t colour)
{
	std::array<glm::vec3, 8> corners {};
	for (size_t i = 0; i < corners.size(); ++i)
	{
		const glm::vec3 local((i & 1u) != 0 ? high.x : low.x, (i & 2u) != 0 ? high.y : low.y, (i & 4u) != 0 ? high.z : low.z);
		corners[i] = glm::vec3(world * glm::vec4(local, 1.0f));
	}
	constexpr std::array<std::array<size_t, 2>, 12> k_Edges {
	    {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}}};
	for (const auto& [a, b] : k_Edges)
	{
		lines.push_back({.from = corners[a], .to = corners[b], .colour = colour, .width = 2.0f});
	}
}

void AddCross(std::vector<graphics::LineSegment>& lines, glm::vec3 point, float size, uint32_t colour)
{
	for (const auto axis : {glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f)})
	{
		lines.push_back({.from = point - axis * size, .to = point + axis * size, .colour = colour, .width = 3.0f});
	}
}

GreyCubemap::GreyCubemap()
{
	// Six faces of one texel, RGBA8, a light grey.
	std::array<uint8_t, 6 * 4> texels {};
	for (size_t i = 0; i < texels.size(); i += 4)
	{
		texels[i] = 150;
		texels[i + 1] = 155;
		texels[i + 2] = 165;
		texels[i + 3] = 255;
	}
	_texture = bgfx::createTextureCube(1, false, 1, bgfx::TextureFormat::RGBA8, BGFX_SAMPLER_NONE,
	                                   bgfx::copy(texels.data(), static_cast<uint32_t>(texels.size())));
}

GreyCubemap::GreyCubemap(GreyCubemap&& other) noexcept
    : _texture(std::exchange(other._texture, BGFX_INVALID_HANDLE))
{
}

GreyCubemap::~GreyCubemap()
{
	if (bgfx::isValid(_texture))
	{
		bgfx::destroy(_texture);
	}
}

std::optional<ContentPreview> ContentPreview::Create(bgfx::ViewId view)
{
	auto models = graphics::ModelRenderer::Create();
	auto lines = graphics::LineRenderer::Create();
	if (!models || !lines)
	{
		return std::nullopt;
	}
	return ContentPreview(view, std::move(*models), std::move(*lines));
}

ContentPreview::ContentPreview(bgfx::ViewId view, graphics::ModelRenderer models, graphics::LineRenderer lines)
    : _view(view)
    , _models(std::move(models))
    , _lines(std::move(lines))
{
}

void ContentPreview::Draw(const PreviewScene& scene, ImVec2 size)
{
	const auto& io = ImGui::GetIO();
	size.x = std::max(size.x, 64.0f);
	size.y = std::max(size.y, 64.0f);
	const glm::ivec2 pixels(static_cast<int>(size.x * io.DisplayFramebufferScale.x),
	                        static_cast<int>(size.y * io.DisplayFramebufferScale.y));
	_target.Resize(pixels);
	if (!_target.Valid())
	{
		ImGui::Dummy(size);
		return;
	}

	// An orbit camera about the centre of the scene.
	const float distance = std::max(scene.radius, 0.1f) * 3.2f * _zoom;
	const float yaw = glm::radians(_yaw);
	const float pitch = glm::radians(_pitch);
	const glm::vec3 eye =
	    scene.centre + distance * glm::vec3(std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw));
	const auto view = glm::lookAtLH(eye, scene.centre, glm::vec3(0.0f, 1.0f, 0.0f));
	const float aspect = static_cast<float>(pixels.x) / static_cast<float>(pixels.y);
	const float nearPlane = std::max(0.01f, distance * 0.01f);
	const float farPlane = distance * 10.0f + scene.radius * 4.0f;
	const auto projection = bgfx::getCaps()->homogeneousDepth
	                            ? glm::perspectiveLH_NO(glm::radians(k_FieldOfView), aspect, nearPlane, farPlane)
	                            : glm::perspectiveLH_ZO(glm::radians(k_FieldOfView), aspect, nearPlane, farPlane);

	bgfx::setViewName(_view, "Custom content preview");
	bgfx::setViewFrameBuffer(_view, _target.FrameBuffer());
	bgfx::setViewRect(_view, 0, 0, static_cast<uint16_t>(pixels.x), static_cast<uint16_t>(pixels.y));
	bgfx::setViewClear(_view, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH, k_Background, 1.0f, 0);
	bgfx::setViewTransform(_view, glm::value_ptr(view), glm::value_ptr(projection));
	bgfx::touch(_view);

	// A fixed light from above and behind the camera, with a soft ambient light, so that the shape shows well.
	graphics::SceneLight light;
	light.sunDirection = glm::normalize(glm::vec3(0.4f, 0.9f, 0.3f));
	light.lightColour = glm::vec3(2.2f);
	light.ambient = {glm::vec3(0.35f), glm::vec3(0.45f), glm::vec3(0.55f)};
	light.eye = eye;
	light.viewForward = glm::normalize(scene.centre - eye);
	light.reflection = _reflection.Handle();
	light.reflectionIntensity = 1.0f;
	_models.Begin();
	for (const auto& item : scene.models)
	{
		if (item.model != nullptr)
		{
			_models.Add(item.model->parts, item.world);
		}
	}
	_models.Draw(_view, light);
	const float metresPerPixel = 2.0f * std::tan(glm::radians(k_FieldOfView) * 0.5f) / static_cast<float>(pixels.y);
	_lines.Draw(_view, scene.lines, eye, metresPerPixel, false);

	const bool flip = bgfx::getCaps()->originBottomLeft;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	ImGui::Image(graphics::ImGuiRenderer::ToTextureId(_target.Colour()), size, {0.0f, flip ? 1.0f : 0.0f},
	             {1.0f, flip ? 0.0f : 1.0f});
	ImGui::SetCursorScreenPos(origin);
	ImGui::InvisibleButton("##preview", size, ImGuiButtonFlags_MouseButtonLeft);
	if (ImGui::IsItemActive())
	{
		_yaw += io.MouseDelta.x * 0.4f;
		_pitch = std::clamp(_pitch + io.MouseDelta.y * 0.4f, -80.0f, 80.0f);
	}
	if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f)
	{
		_zoom = std::clamp(_zoom * std::pow(0.9f, io.MouseWheel), 0.2f, 5.0f);
	}
}

} // namespace moa::editor
