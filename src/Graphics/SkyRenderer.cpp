/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "SkyRenderer.h"

#include <cmath>

#include <algorithm>
#include <utility>

#include <bgfx/embedded_shader.h>
#include <bx/uint32_t.h>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <glm/trigonometric.hpp>
#include <glm/vec4.hpp>
#include <spdlog/spdlog.h>

#include "PostProcess.h"

// clang-format off
#if !defined(__EMSCRIPTEN__)
#include "Shaders/generated/glsl/vs_screen.sc.bin.h"
#include "Shaders/generated/glsl/fs_sky.sc.bin.h"
#endif
#if defined(_WIN32)
#include "Shaders/generated/dx11/vs_screen.sc.bin.h"
#include "Shaders/generated/dx11/fs_sky.sc.bin.h"
#endif
#include "Shaders/generated/essl/vs_screen.sc.bin.h"
#include "Shaders/generated/essl/fs_sky.sc.bin.h"
#include "Shaders/generated/spirv/vs_screen.sc.bin.h"
#include "Shaders/generated/spirv/fs_sky.sc.bin.h"
// clang-format on

namespace moa::graphics
{

namespace
{
const bgfx::EmbeddedShader k_EmbeddedShaders[] = {
    BGFX_EMBEDDED_SHADER(vs_screen),
    BGFX_EMBEDDED_SHADER(fs_sky),
    BGFX_EMBEDDED_SHADER_END(),
};

constexpr uint64_t k_CubeSampler = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP | BGFX_SAMPLER_W_CLAMP;
constexpr uint8_t k_CubeSides = 6;

template <typename Handle>
void DestroyIfValid(Handle& handle)
{
	if (bgfx::isValid(handle))
	{
		bgfx::destroy(handle);
	}
	handle = BGFX_INVALID_HANDLE;
}

/// Put the mip levels of a cubemap on the GPU as half floats. The decoder of the editor reads the unsigned BC6H of
/// Unity, which the GPU formats of bgfx read as signed. The faces of a Unity cubemap keep their top row first.
[[nodiscard]] bgfx::TextureHandle MakeCube(const unitymesh::TextureMips& mips)
{
	const auto mipBytes = [&](uint32_t level) {
		return unitymesh::MipByteSize(mips.format, std::max(1u, mips.width >> level), std::max(1u, mips.height >> level));
	};
	std::vector<uint16_t> halves;
	size_t at = 0;
	for (uint32_t face = 0; face < mips.layers; ++face)
	{
		for (uint32_t level = 0; level < mips.mipCount; ++level)
		{
			const uint32_t width = std::max(1u, mips.width >> level);
			const uint32_t height = std::max(1u, mips.height >> level);
			auto bytes = mipBytes(level);
			if (!bytes || at + *bytes > mips.bytes.size())
			{
				spdlog::warn("the sky cubemap '{}' is shorter than its mip levels", mips.name);
				return BGFX_INVALID_HANDLE;
			}
			auto pixels = unitymesh::DecodeMipToFloat(mips.format, width, height, std::span(mips.bytes).subspan(at, *bytes));
			at += *bytes;
			if (!pixels)
			{
				spdlog::warn("the sky cubemap '{}' does not decode: {}", mips.name, pixels.GetError().message);
				return BGFX_INVALID_HANDLE;
			}
			const size_t row = static_cast<size_t>(width) * 4;
			for (uint32_t y = 0; y < height; ++y)
			{
				const float* source = pixels->data() + y * row;
				for (size_t i = 0; i < row; ++i)
				{
					halves.push_back(bx::halfFromFloat(source[i]));
				}
			}
		}
	}
	return bgfx::createTextureCube(static_cast<uint16_t>(mips.width), mips.mipCount > 1, 1, bgfx::TextureFormat::RGBA16F,
	                               k_CubeSampler,
	                               bgfx::copy(halves.data(), static_cast<uint32_t>(halves.size() * sizeof(uint16_t))));
}
} // namespace

std::optional<SkyRenderer> SkyRenderer::Create()
{
	const auto type = bgfx::getRendererType();
	Handles handles;
	handles.program = bgfx::createProgram(bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "vs_screen"),
	                                      bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "fs_sky"), true);
	if (!bgfx::isValid(handles.program))
	{
		spdlog::error("the sky shader does not load for this renderer");
		return std::nullopt;
	}
	handles.triangle = MakeScreenTriangle();
	handles.samplers = {bgfx::createUniform("s_skyDay", bgfx::UniformType::Sampler),
	                    bgfx::createUniform("s_skySunset", bgfx::UniformType::Sampler),
	                    bgfx::createUniform("s_skyNight", bgfx::UniformType::Sampler)};
	handles.inverseViewProjection = bgfx::createUniform("u_skyInverseViewProjection", bgfx::UniformType::Mat4);
	handles.blend = bgfx::createUniform("u_skyBlend", bgfx::UniformType::Vec4);
	handles.eye = bgfx::createUniform("u_skyEye", bgfx::UniformType::Vec4);
	return SkyRenderer(handles);
}

SkyRenderer::SkyRenderer(Handles handles)
    : _handles(handles)
{
}

SkyRenderer::SkyRenderer(SkyRenderer&& other) noexcept
    : _handles(other._handles)
    , _skyboxes(std::exchange(other._skyboxes, {{BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE, BGFX_INVALID_HANDLE}}))
    , _reflection(std::exchange(other._reflection, BGFX_INVALID_HANDLE))
    , _reflectionSize(other._reflectionSize)
    , _reflectionSources(std::move(other._reflectionSources))
    , _reflectionWeights(other._reflectionWeights)
    , _reflectionBytes(std::move(other._reflectionBytes))
    , _owner(std::exchange(other._owner, false))
{
}

SkyRenderer::~SkyRenderer()
{
	if (!_owner)
	{
		return;
	}
	DestroyTextures();
	DestroyIfValid(_handles.program);
	DestroyIfValid(_handles.triangle);
	for (auto& sampler : _handles.samplers)
	{
		DestroyIfValid(sampler);
	}
	DestroyIfValid(_handles.inverseViewProjection);
	DestroyIfValid(_handles.blend);
	DestroyIfValid(_handles.eye);
}

void SkyRenderer::DestroyTextures()
{
	for (auto& skybox : _skyboxes)
	{
		DestroyIfValid(skybox);
	}
	DestroyIfValid(_reflection);
	_reflectionSize = 0;
	for (auto& source : _reflectionSources)
	{
		source.clear();
	}
	_reflectionWeights = {-1.0f, -1.0f, -1.0f};
}

void SkyRenderer::SetSky(const std::array<const unitymesh::TextureMips*, 3>& skyboxes,
                         const std::array<CubeFaces, 3>& reflections)
{
	DestroyTextures();
	if (std::ranges::all_of(skyboxes, [](const auto* mips) { return mips != nullptr && mips->layers == k_CubeSides; }))
	{
		for (size_t i = 0; i < skyboxes.size(); ++i)
		{
			_skyboxes[i] = MakeCube(*skyboxes[i]);
		}
		if (!std::ranges::all_of(_skyboxes, [](bgfx::TextureHandle handle) { return bgfx::isValid(handle); }))
		{
			for (auto& skybox : _skyboxes)
			{
				DestroyIfValid(skybox);
			}
		}
	}

	// The reflection cubemaps stay on the CPU; the GPU gets their blend for the time of day.
	const uint32_t size = reflections[0].size;
	const size_t floats = static_cast<size_t>(size) * size * 4 * k_CubeSides;
	if (size == 0 || !std::ranges::all_of(reflections, [&](const CubeFaces& faces) {
		    return faces.size == size && faces.pixels.size() == floats;
	    }))
	{
		return;
	}
	for (size_t i = 0; i < reflections.size(); ++i)
	{
		_reflectionSources[i].assign(reflections[i].pixels.begin(), reflections[i].pixels.end());
	}
	_reflectionSize = size;
	_reflection = bgfx::createTextureCube(static_cast<uint16_t>(size), false, 1, bgfx::TextureFormat::RGBA8,
	                                      BGFX_TEXTURE_SRGB | k_CubeSampler);
}

void SkyRenderer::UpdateReflection(const std::array<float, 3>& weights)
{
	if (!bgfx::isValid(_reflection))
	{
		return;
	}
	constexpr float k_Change = 1.0e-4f;
	if (std::abs(weights[0] - _reflectionWeights[0]) < k_Change && std::abs(weights[1] - _reflectionWeights[1]) < k_Change &&
	    std::abs(weights[2] - _reflectionWeights[2]) < k_Change)
	{
		return;
	}
	_reflectionWeights = weights;
	const size_t faceValues = static_cast<size_t>(_reflectionSize) * _reflectionSize * 4;
	_reflectionBytes.resize(faceValues * k_CubeSides);
	for (size_t i = 0; i < _reflectionBytes.size(); ++i)
	{
		const float value = weights[0] * _reflectionSources[0][i] + weights[1] * _reflectionSources[1][i] +
		                    weights[2] * _reflectionSources[2][i];
		_reflectionBytes[i] = static_cast<uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
	}
	const auto size = static_cast<uint16_t>(_reflectionSize);
	for (uint8_t side = 0; side < k_CubeSides; ++side)
	{
		bgfx::updateTextureCube(_reflection, 0, side, 0, 0, 0, size, size,
		                        bgfx::copy(_reflectionBytes.data() + side * faceValues, static_cast<uint32_t>(faceValues)));
	}
}

void SkyRenderer::Draw(bgfx::ViewId view, const glm::mat4& viewProjection, glm::vec3 eye, float sunsetBlend, float nightBlend,
                       float rotationDegrees) const
{
	if (!HasSkybox())
	{
		return;
	}
	const glm::mat4 inverse = glm::inverse(viewProjection);
	const float turn = glm::radians(rotationDegrees);
	const glm::vec4 blend(sunsetBlend, nightBlend, std::cos(turn), std::sin(turn));
	const glm::vec4 eyeValue(eye, 0.0f);
	bgfx::setUniform(_handles.inverseViewProjection, glm::value_ptr(inverse));
	bgfx::setUniform(_handles.blend, glm::value_ptr(blend));
	bgfx::setUniform(_handles.eye, glm::value_ptr(eyeValue));
	for (uint8_t i = 0; i < _skyboxes.size(); ++i)
	{
		bgfx::setTexture(i, _handles.samplers[i], _skyboxes[i]);
	}
	bgfx::setVertexBuffer(0, _handles.triangle);
	bgfx::setState(BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A);
	bgfx::submit(view, _handles.program);
}

} // namespace moa::graphics
