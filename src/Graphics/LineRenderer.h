/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstdint>

#include <optional>
#include <span>

#include <bgfx/bgfx.h>
#include <glm/vec3.hpp>

namespace moa::graphics
{

/// One straight line in the world, with a colour (0xAABBGGRR, the order of ImGui colours).
struct LineSegment
{
	glm::vec3 from {0.0f};
	glm::vec3 to {0.0f};
	uint32_t colour = 0xffffffff;
	float width = 2.0f; ///< In pixels.
};

/// One corner of a triangle of a flat surface in the world, for example the ribbon of a path on the land.
struct SurfaceVertex
{
	glm::vec3 position {0.0f};
	uint32_t colour = 0xffffffff; ///< 0xAABBGGRR, the order of ImGui colours.
};

/// Wide lines in the 3D view, for example the paths on the land. Each frame, the CPU makes a strip of two triangles
/// for each line that faces the eye, so the lines have the same width in pixels at each distance.
class LineRenderer
{
public:
	/// Return an empty value when the shaders do not load.
	[[nodiscard]] static std::optional<LineRenderer> Create();

	LineRenderer(const LineRenderer&) = delete;
	LineRenderer& operator=(const LineRenderer&) = delete;
	LineRenderer(LineRenderer&& other) noexcept;
	LineRenderer& operator=(LineRenderer&&) = delete;
	~LineRenderer();

	/// Draw the lines. `metresPerPixel` is the width of one pixel at one metre from the eye. With `depthTest`, the
	/// land and the models in front hide the lines.
	void Draw(bgfx::ViewId view, std::span<const LineSegment> lines, glm::vec3 eye, float metresPerPixel, bool depthTest);

	/// Draw triangles with the colours of their corners: three vertices for each triangle. With `depthTest`, the land
	/// and the models in front hide the triangles.
	void DrawTriangles(bgfx::ViewId view, std::span<const SurfaceVertex> vertices, bool depthTest);

	/// Keep triangles on the GPU, in place of the triangles of the last call: three vertices for each triangle.
	/// `DrawSurface` draws them in each frame with no upload.
	void SetSurface(std::span<const SurfaceVertex> vertices);

	/// Draw the triangles of the last `SetSurface`.
	void DrawSurface(bgfx::ViewId view, bool depthTest) const;

private:
	explicit LineRenderer(bgfx::ProgramHandle program);

	bgfx::ProgramHandle _program = BGFX_INVALID_HANDLE;
	bgfx::VertexLayout _layout;
	bgfx::VertexBufferHandle _surface = BGFX_INVALID_HANDLE;
	bool _owner = true;
};

} // namespace moa::graphics
