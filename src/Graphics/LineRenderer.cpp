/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "LineRenderer.h"

#include <algorithm>
#include <utility>

#include <bgfx/embedded_shader.h>
#include <glm/geometric.hpp>
#include <spdlog/spdlog.h>

// clang-format off
#if !defined(__EMSCRIPTEN__)
#include "Shaders/generated/glsl/fs_line.sc.bin.h"
#include "Shaders/generated/glsl/vs_line.sc.bin.h"
#endif
#if defined(_WIN32)
#include "Shaders/generated/dx11/fs_line.sc.bin.h"
#include "Shaders/generated/dx11/vs_line.sc.bin.h"
#endif
#include "Shaders/generated/essl/fs_line.sc.bin.h"
#include "Shaders/generated/essl/vs_line.sc.bin.h"
#include "Shaders/generated/spirv/fs_line.sc.bin.h"
#include "Shaders/generated/spirv/vs_line.sc.bin.h"
// clang-format on

namespace moa::graphics
{

namespace
{
const bgfx::EmbeddedShader k_EmbeddedShaders[] = {
    BGFX_EMBEDDED_SHADER(vs_line),
    BGFX_EMBEDDED_SHADER(fs_line),
    BGFX_EMBEDDED_SHADER_END(),
};

struct LineVertex
{
	float x, y, z;
	uint32_t colour;
};

constexpr uint32_t k_VerticesPerLine = 6;
constexpr uint64_t k_BlendState = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A | BGFX_STATE_MSAA | BGFX_STATE_BLEND_ALPHA;
} // namespace

std::optional<LineRenderer> LineRenderer::Create()
{
	const auto type = bgfx::getRendererType();
	const auto program = bgfx::createProgram(bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "vs_line"),
	                                         bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "fs_line"), true);
	if (!bgfx::isValid(program))
	{
		spdlog::error("the line shaders do not load for the {} renderer", bgfx::getRendererName(type));
		return std::nullopt;
	}
	return LineRenderer(program);
}

LineRenderer::LineRenderer(bgfx::ProgramHandle program)
    : _program(program)
{
	_layout.begin()
	    .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
	    .end();
}

LineRenderer::LineRenderer(LineRenderer&& other) noexcept
    : _program(other._program)
    , _layout(other._layout)
    , _surface(std::exchange(other._surface, bgfx::VertexBufferHandle BGFX_INVALID_HANDLE))
    , _owner(std::exchange(other._owner, false))
{
}

LineRenderer::~LineRenderer()
{
	if (_owner && bgfx::isValid(_program))
	{
		bgfx::destroy(_program);
	}
	if (bgfx::isValid(_surface))
	{
		bgfx::destroy(_surface);
	}
}

void LineRenderer::Draw(bgfx::ViewId view, std::span<const LineSegment> lines, glm::vec3 eye, float metresPerPixel,
                        bool depthTest)
{
	if (lines.empty())
	{
		return;
	}
	const auto available = bgfx::getAvailTransientVertexBuffer(UINT32_MAX, _layout) / k_VerticesPerLine;
	const auto count = static_cast<uint32_t>(std::min<size_t>(lines.size(), available));
	if (count == 0)
	{
		return;
	}
	bgfx::TransientVertexBuffer buffer;
	bgfx::allocTransientVertexBuffer(&buffer, count * k_VerticesPerLine, _layout);
	auto* vertex = reinterpret_cast<LineVertex*>(buffer.data);
	for (uint32_t i = 0; i < count; ++i)
	{
		const auto& line = lines[i];
		// The side of the line that faces the eye; each end gets the width of its own distance.
		const glm::vec3 along = line.to - line.from;
		const glm::vec3 middle = (line.from + line.to) * 0.5f;
		glm::vec3 side = glm::cross(along, eye - middle);
		const float sideLength = glm::length(side);
		side = sideLength > 1.0e-6f ? side / sideLength : glm::vec3(0.0f);
		const float half = line.width * 0.5f * metresPerPixel;
		const glm::vec3 fromSide = side * (half * glm::length(eye - line.from));
		const glm::vec3 toSide = side * (half * glm::length(eye - line.to));
		const glm::vec3 corners[4] = {line.from - fromSide, line.from + fromSide, line.to + toSide, line.to - toSide};
		for (const int corner : {0, 1, 2, 0, 2, 3})
		{
			*vertex++ = {corners[corner].x, corners[corner].y, corners[corner].z, line.colour};
		}
	}
	bgfx::setVertexBuffer(0, &buffer);
	bgfx::setState(k_BlendState | (depthTest ? BGFX_STATE_DEPTH_TEST_LEQUAL : BGFX_STATE_DEPTH_TEST_ALWAYS));
	bgfx::submit(view, _program);
}

void LineRenderer::DrawTriangles(bgfx::ViewId view, std::span<const SurfaceVertex> vertices, bool depthTest)
{
	const auto available = bgfx::getAvailTransientVertexBuffer(UINT32_MAX, _layout);
	const auto count = static_cast<uint32_t>(std::min<size_t>(vertices.size(), available) / 3 * 3);
	if (count == 0)
	{
		return;
	}
	bgfx::TransientVertexBuffer buffer;
	bgfx::allocTransientVertexBuffer(&buffer, count, _layout);
	auto* vertex = reinterpret_cast<LineVertex*>(buffer.data);
	for (uint32_t i = 0; i < count; ++i)
	{
		const auto& source = vertices[i];
		vertex[i] = {source.position.x, source.position.y, source.position.z, source.colour};
	}
	bgfx::setVertexBuffer(0, &buffer);
	bgfx::setState(k_BlendState | (depthTest ? BGFX_STATE_DEPTH_TEST_LEQUAL : BGFX_STATE_DEPTH_TEST_ALWAYS));
	bgfx::submit(view, _program);
}

void LineRenderer::SetSurface(std::span<const SurfaceVertex> vertices)
{
	if (bgfx::isValid(_surface))
	{
		bgfx::destroy(_surface);
		_surface = BGFX_INVALID_HANDLE;
	}
	const auto count = static_cast<uint32_t>(vertices.size() / 3 * 3);
	if (count == 0)
	{
		return;
	}
	const auto* memory = bgfx::alloc(count * _layout.getStride());
	auto* vertex = reinterpret_cast<LineVertex*>(memory->data);
	for (uint32_t i = 0; i < count; ++i)
	{
		const auto& source = vertices[i];
		vertex[i] = {source.position.x, source.position.y, source.position.z, source.colour};
	}
	_surface = bgfx::createVertexBuffer(memory, _layout);
}

void LineRenderer::DrawSurface(bgfx::ViewId view, bool depthTest) const
{
	if (!bgfx::isValid(_surface))
	{
		return;
	}
	bgfx::setVertexBuffer(0, _surface);
	bgfx::setState(k_BlendState | (depthTest ? BGFX_STATE_DEPTH_TEST_LEQUAL : BGFX_STATE_DEPTH_TEST_ALWAYS));
	bgfx::submit(view, _program);
}

} // namespace moa::graphics
