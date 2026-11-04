/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <optional>
#include <span>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <imgui.h>

#include "Graphics/LineRenderer.h"
#include "Graphics/ModelRenderer.h"
#include "Graphics/RenderTarget.h"

namespace moa::resources
{
struct RenderModel;
} // namespace moa::resources

namespace moa::editor
{

/// What the preview of a custom item shows: models at world matrices, lines (colliders, points, a measure of the
/// height of a person), and the part of the space that the camera looks at.
struct PreviewScene
{
	struct Model
	{
		const resources::RenderModel* model = nullptr;
		glm::mat4 world {1.0f};
	};
	std::vector<Model> models;
	std::vector<graphics::LineSegment> lines;
	glm::vec3 centre {0.0f};
	float radius = 1.0f;
};

/// Make an RGBA colour for a line: each value from 0 to 255.
[[nodiscard]] constexpr uint32_t LineColour(uint32_t red, uint32_t green, uint32_t blue, uint32_t alpha = 255)
{
	return (alpha << 24u) | (blue << 16u) | (green << 8u) | red;
}

/// Add the twelve edges of a box to a list of lines.
void AddBoxLines(std::vector<graphics::LineSegment>& lines, const glm::mat4& world, glm::vec3 low, glm::vec3 high,
                 uint32_t colour);

/// Add a small cross with three axes at a point.
void AddCross(std::vector<graphics::LineSegment>& lines, glm::vec3 point, float size, uint32_t colour);

/// A cubemap of one grey texel on each face: the reflection of the preview, so that a metal surface shows its shape.
class GreyCubemap
{
public:
	GreyCubemap();
	GreyCubemap(const GreyCubemap&) = delete;
	GreyCubemap& operator=(const GreyCubemap&) = delete;
	GreyCubemap(GreyCubemap&& other) noexcept;
	GreyCubemap& operator=(GreyCubemap&&) = delete;
	~GreyCubemap();

	[[nodiscard]] bgfx::TextureHandle Handle() const { return _texture; }

private:
	bgfx::TextureHandle _texture = BGFX_INVALID_HANDLE;
};

/// A small 3D view in a panel: it renders a preview scene into its own frame buffer, and shows it as an ImGui image.
/// A drag with the left button turns the camera about the centre, and the mouse wheel moves it nearer or further.
class ContentPreview
{
public:
	/// The preview uses one bgfx view. Return an empty value if the renderers do not start.
	[[nodiscard]] static std::optional<ContentPreview> Create(bgfx::ViewId view);

	ContentPreview(const ContentPreview&) = delete;
	ContentPreview& operator=(const ContentPreview&) = delete;
	ContentPreview(ContentPreview&&) noexcept = default;
	ContentPreview& operator=(ContentPreview&&) = delete;
	~ContentPreview() = default;

	/// Render the scene and show it at the cursor, with a size in points.
	void Draw(const PreviewScene& scene, ImVec2 size);

private:
	ContentPreview(bgfx::ViewId view, graphics::ModelRenderer models, graphics::LineRenderer lines);

	bgfx::ViewId _view;
	graphics::RenderTarget _target;
	graphics::ModelRenderer _models;
	graphics::LineRenderer _lines;
	GreyCubemap _reflection;
	float _yaw = 35.0f;   ///< Degrees about the up axis.
	float _pitch = 20.0f; ///< Degrees above the horizon.
	float _zoom = 1.0f;   ///< A factor of the distance.
};

} // namespace moa::editor
