/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#include "PostProcess.h"

#include <cmath>

#include <algorithm>
#include <utility>

#include <bgfx/embedded_shader.h>
#include <glm/gtc/type_ptr.hpp>
#include <glm/vec4.hpp>
#include <spdlog/spdlog.h>

// clang-format off
#if !defined(__EMSCRIPTEN__)
#include "Shaders/generated/glsl/vs_screen.sc.bin.h"
#include "Shaders/generated/glsl/fs_bloom_prefilter.sc.bin.h"
#include "Shaders/generated/glsl/fs_bloom_blur.sc.bin.h"
#include "Shaders/generated/glsl/fs_bloom_upsample.sc.bin.h"
#include "Shaders/generated/glsl/fs_post.sc.bin.h"
#endif
#if defined(_WIN32)
#include "Shaders/generated/dx11/vs_screen.sc.bin.h"
#include "Shaders/generated/dx11/fs_bloom_prefilter.sc.bin.h"
#include "Shaders/generated/dx11/fs_bloom_blur.sc.bin.h"
#include "Shaders/generated/dx11/fs_bloom_upsample.sc.bin.h"
#include "Shaders/generated/dx11/fs_post.sc.bin.h"
#endif
#include "Shaders/generated/essl/vs_screen.sc.bin.h"
#include "Shaders/generated/essl/fs_bloom_prefilter.sc.bin.h"
#include "Shaders/generated/essl/fs_bloom_blur.sc.bin.h"
#include "Shaders/generated/essl/fs_bloom_upsample.sc.bin.h"
#include "Shaders/generated/essl/fs_post.sc.bin.h"
#include "Shaders/generated/spirv/vs_screen.sc.bin.h"
#include "Shaders/generated/spirv/fs_bloom_prefilter.sc.bin.h"
#include "Shaders/generated/spirv/fs_bloom_blur.sc.bin.h"
#include "Shaders/generated/spirv/fs_bloom_upsample.sc.bin.h"
#include "Shaders/generated/spirv/fs_post.sc.bin.h"
// clang-format on

namespace moa::graphics
{

namespace
{
const bgfx::EmbeddedShader k_EmbeddedShaders[] = {
    BGFX_EMBEDDED_SHADER(vs_screen),     BGFX_EMBEDDED_SHADER(fs_bloom_prefilter),
    BGFX_EMBEDDED_SHADER(fs_bloom_blur), BGFX_EMBEDDED_SHADER(fs_bloom_upsample),
    BGFX_EMBEDDED_SHADER(fs_post),       BGFX_EMBEDDED_SHADER_END(),
};

constexpr uint64_t k_ClampSampler = BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;
constexpr uint64_t k_TargetFlags = BGFX_TEXTURE_RT | k_ClampSampler;
constexpr uint64_t k_PassState = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;

template <typename Handle>
void DestroyIfValid(Handle& handle)
{
	if (bgfx::isValid(handle))
	{
		bgfx::destroy(handle);
	}
	handle = BGFX_INVALID_HANDLE;
}

[[nodiscard]] bgfx::ProgramHandle MakeProgram(bgfx::RendererType::Enum type, const char* fragment)
{
	return bgfx::createProgram(bgfx::createEmbeddedShader(k_EmbeddedShaders, type, "vs_screen"),
	                           bgfx::createEmbeddedShader(k_EmbeddedShaders, type, fragment), true);
}

void SetVec4(bgfx::UniformHandle uniform, const glm::vec4& value)
{
	bgfx::setUniform(uniform, glm::value_ptr(value));
}
} // namespace

bgfx::VertexBufferHandle MakeScreenTriangle()
{
	struct Vertex
	{
		float x, y, z, u, v;
	};
	bgfx::VertexLayout layout;
	layout.begin()
	    .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
	    .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
	    .end();
	// The texture rows start at the top on Direct3D and Vulkan, and at the bottom on OpenGL.
	const bool bottomLeft = bgfx::getCaps()->originBottomLeft;
	const auto v = [bottomLeft](float y) { return bottomLeft ? y * 0.5f + 0.5f : 0.5f - y * 0.5f; };
	const std::array<Vertex, 3> vertices {{
	    {-1.0f, -1.0f, 0.0f, 0.0f, v(-1.0f)},
	    {3.0f, -1.0f, 0.0f, 2.0f, v(-1.0f)},
	    {-1.0f, 3.0f, 0.0f, 0.0f, v(3.0f)},
	}};
	return bgfx::createVertexBuffer(bgfx::copy(vertices.data(), sizeof(vertices)), layout);
}

std::optional<PostProcess> PostProcess::Create()
{
	const auto* caps = bgfx::getCaps();
	if ((caps->formats[bgfx::TextureFormat::RGBA16F] & BGFX_CAPS_FORMAT_TEXTURE_FRAMEBUFFER) == 0)
	{
		spdlog::warn("the GPU cannot draw to a half-float texture, so the 3D view has no post-processing");
		return std::nullopt;
	}
	const auto type = bgfx::getRendererType();
	Handles handles;
	handles.prefilter = MakeProgram(type, "fs_bloom_prefilter");
	handles.blur = MakeProgram(type, "fs_bloom_blur");
	handles.upsample = MakeProgram(type, "fs_bloom_upsample");
	handles.post = MakeProgram(type, "fs_post");
	if (!bgfx::isValid(handles.prefilter) || !bgfx::isValid(handles.blur) || !bgfx::isValid(handles.upsample) ||
	    !bgfx::isValid(handles.post))
	{
		spdlog::error("the post-processing shaders do not load for this renderer");
		DestroyIfValid(handles.prefilter);
		DestroyIfValid(handles.blur);
		DestroyIfValid(handles.upsample);
		DestroyIfValid(handles.post);
		return std::nullopt;
	}
	handles.triangle = MakeScreenTriangle();
	handles.source = bgfx::createUniform("s_source", bgfx::UniformType::Sampler);
	handles.lower = bgfx::createUniform("s_lower", bgfx::UniformType::Sampler);
	handles.scene = bgfx::createUniform("s_scene", bgfx::UniformType::Sampler);
	handles.bloomTexture = bgfx::createUniform("s_bloom", bgfx::UniformType::Sampler);
	handles.bloomParams = bgfx::createUniform("u_bloomParams", bgfx::UniformType::Vec4);
	handles.bloomBlur = bgfx::createUniform("u_bloomBlur", bgfx::UniformType::Vec4);
	handles.grading = bgfx::createUniform("u_postGrading", bgfx::UniformType::Vec4);
	handles.filter = bgfx::createUniform("u_postFilter", bgfx::UniformType::Vec4);
	handles.bloom = bgfx::createUniform("u_postBloom", bgfx::UniformType::Vec4);
	handles.vignette = bgfx::createUniform("u_postVignette", bgfx::UniformType::Vec4);
	handles.vignetteColour = bgfx::createUniform("u_postVignetteColour", bgfx::UniformType::Vec4);
	handles.vignetteCentre = bgfx::createUniform("u_postVignetteCentre", bgfx::UniformType::Vec4);
	return PostProcess(handles);
}

PostProcess::PostProcess(Handles handles)
    : _handles(handles)
{
}

PostProcess::PostProcess(PostProcess&& other) noexcept
    : _handles(other._handles)
    , _size(other._size)
    , _sceneColour(std::exchange(other._sceneColour, BGFX_INVALID_HANDLE))
    , _depth(std::exchange(other._depth, BGFX_INVALID_HANDLE))
    , _output(std::exchange(other._output, BGFX_INVALID_HANDLE))
    , _sceneFrameBuffer(std::exchange(other._sceneFrameBuffer, BGFX_INVALID_HANDLE))
    , _outputFrameBuffer(std::exchange(other._outputFrameBuffer, BGFX_INVALID_HANDLE))
    , _levels(std::exchange(other._levels, {}))
    , _levelCount(std::exchange(other._levelCount, 0))
    , _owner(std::exchange(other._owner, false))
{
}

PostProcess::~PostProcess()
{
	if (!_owner)
	{
		return;
	}
	DestroyTargets();
	DestroyIfValid(_handles.prefilter);
	DestroyIfValid(_handles.blur);
	DestroyIfValid(_handles.upsample);
	DestroyIfValid(_handles.post);
	DestroyIfValid(_handles.triangle);
	DestroyIfValid(_handles.source);
	DestroyIfValid(_handles.lower);
	DestroyIfValid(_handles.scene);
	DestroyIfValid(_handles.bloomTexture);
	DestroyIfValid(_handles.bloomParams);
	DestroyIfValid(_handles.bloomBlur);
	DestroyIfValid(_handles.grading);
	DestroyIfValid(_handles.filter);
	DestroyIfValid(_handles.bloom);
	DestroyIfValid(_handles.vignette);
	DestroyIfValid(_handles.vignetteColour);
	DestroyIfValid(_handles.vignetteCentre);
}

void PostProcess::DestroyTargets()
{
	// The frame buffers do not own the scene textures, because the two frame buffers share the depth.
	DestroyIfValid(_sceneFrameBuffer);
	DestroyIfValid(_outputFrameBuffer);
	DestroyIfValid(_sceneColour);
	DestroyIfValid(_depth);
	DestroyIfValid(_output);
	for (auto& level : _levels)
	{
		DestroyIfValid(level.down);
		DestroyIfValid(level.work);
		level.size = {0, 0};
	}
	_levelCount = 0;
	_size = {0, 0};
}

void PostProcess::Resize(glm::ivec2 size)
{
	if (size == _size && Valid())
	{
		return;
	}
	DestroyTargets();
	if (size.x <= 0 || size.y <= 0)
	{
		return;
	}
	const auto width = static_cast<uint16_t>(size.x);
	const auto height = static_cast<uint16_t>(size.y);
	_sceneColour = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA16F, k_TargetFlags);
	_depth = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::D24S8, BGFX_TEXTURE_RT_WRITE_ONLY);
	_output = bgfx::createTexture2D(width, height, false, 1, bgfx::TextureFormat::RGBA8, k_TargetFlags);
	const std::array scene {_sceneColour, _depth};
	const std::array output {_output, _depth};
	_sceneFrameBuffer = bgfx::createFrameBuffer(static_cast<uint8_t>(scene.size()), scene.data(), false);
	_outputFrameBuffer = bgfx::createFrameBuffer(static_cast<uint8_t>(output.size()), output.data(), false);

	// The bloom starts at half the size, and has a level for each halving down to a few pixels, as URP does.
	glm::ivec2 levelSize = glm::max(size / 2, glm::ivec2(1));
	const int levels =
	    std::clamp(static_cast<int>(std::floor(std::log2(static_cast<float>(std::max(levelSize.x, levelSize.y))) - 1.0f)), 1,
	               static_cast<int>(k_MaxLevels));
	for (int i = 0; i < levels; ++i)
	{
		auto& level = _levels[static_cast<size_t>(i)];
		level.size = levelSize;
		const auto levelWidth = static_cast<uint16_t>(levelSize.x);
		const auto levelHeight = static_cast<uint16_t>(levelSize.y);
		level.down = bgfx::createFrameBuffer(levelWidth, levelHeight, bgfx::TextureFormat::RGBA16F, k_TargetFlags);
		level.work = bgfx::createFrameBuffer(levelWidth, levelHeight, bgfx::TextureFormat::RGBA16F, k_TargetFlags);
		levelSize = glm::max(levelSize / 2, glm::ivec2(1));
	}
	_levelCount = static_cast<size_t>(levels);
	_size = size;
}

void PostProcess::Pass(bgfx::ViewId view, bgfx::FrameBufferHandle target, glm::ivec2 size, bgfx::ProgramHandle program) const
{
	bgfx::setViewFrameBuffer(view, target);
	bgfx::setViewRect(view, 0, 0, static_cast<uint16_t>(size.x), static_cast<uint16_t>(size.y));
	bgfx::setViewClear(view, BGFX_CLEAR_NONE);
	bgfx::setViewTransform(view, nullptr, nullptr);
	bgfx::setVertexBuffer(0, _handles.triangle);
	bgfx::setState(k_PassState);
	bgfx::submit(view, program);
}

bgfx::ViewId PostProcess::Apply(bgfx::ViewId firstView, const PostSettings& settings)
{
	bgfx::ViewId view = firstView;
	if (!Valid())
	{
		return view;
	}
	const auto texture = [](bgfx::FrameBufferHandle frameBuffer) { return bgfx::getTexture(frameBuffer, 0); };

	// The bloom: a prefilter at half size, a chain of blurs that halve the size, then the blend of the levels up.
	const size_t levels = std::min(_levelCount, static_cast<size_t>(std::max(settings.bloomIterations, 1)));
	bgfx::TextureHandle bloom = _sceneColour;
	if (settings.bloom && levels > 0)
	{
		const glm::vec4 params(settings.bloomThreshold, settings.bloomThreshold * 0.5f, settings.bloomClamp,
		                       settings.bloomScatter);
		bgfx::setViewName(view, "Bloom prefilter");
		bgfx::setTexture(0, _handles.source, _sceneColour, k_ClampSampler);
		SetVec4(_handles.bloomParams, params);
		Pass(view++, _levels[0].down, _levels[0].size, _handles.prefilter);
		for (size_t i = 1; i < levels; ++i)
		{
			const auto& from = _levels[i - 1];
			const auto& level = _levels[i];
			bgfx::setViewName(view, "Bloom blur");
			bgfx::setTexture(0, _handles.source, texture(from.down), k_ClampSampler);
			SetVec4(_handles.bloomBlur, glm::vec4(2.0f / static_cast<float>(from.size.x), 0.0f, 0.0f, 0.0f));
			Pass(view++, level.work, level.size, _handles.blur);
			bgfx::setViewName(view, "Bloom blur");
			bgfx::setTexture(0, _handles.source, texture(level.work), k_ClampSampler);
			SetVec4(_handles.bloomBlur, glm::vec4(0.0f, 1.0f / static_cast<float>(level.size.y), 1.0f, 0.0f));
			Pass(view++, level.down, level.size, _handles.blur);
		}
		bloom = texture(_levels[levels - 1].down);
		for (size_t i = levels - 1; i-- > 0;)
		{
			const auto& level = _levels[i];
			bgfx::setViewName(view, "Bloom upsample");
			bgfx::setTexture(0, _handles.source, texture(level.down), k_ClampSampler);
			bgfx::setTexture(1, _handles.lower, bloom, k_ClampSampler);
			SetVec4(_handles.bloomParams, params);
			Pass(view++, level.work, level.size, _handles.upsample);
			bloom = texture(level.work);
		}
	}

	// The last pass: the bloom, the vignette, the colour grading and the tone mapping, to the output.
	const float aspect = static_cast<float>(_size.x) / static_cast<float>(std::max(_size.y, 1));
	bgfx::setViewName(view, "Post-processing");
	bgfx::setTexture(0, _handles.scene, _sceneColour, k_ClampSampler);
	bgfx::setTexture(1, _handles.bloomTexture, bloom, k_ClampSampler);
	SetVec4(_handles.grading, glm::vec4(std::exp2(settings.exposure), settings.contrast / 100.0f + 1.0f,
	                                    settings.saturation / 100.0f + 1.0f, static_cast<float>(settings.tonemapper)));
	SetVec4(_handles.filter, glm::vec4(settings.colourFilter, settings.grade ? 1.0f : 0.0f));
	SetVec4(_handles.bloom, glm::vec4(settings.bloomTint * settings.bloomIntensity,
	                                  settings.bloom && bloom.idx != _sceneColour.idx ? 1.0f : 0.0f));
	// URP scales the intensity by 3 and the smoothness by 5. A rounded vignette is a circle on the screen.
	SetVec4(_handles.vignette, glm::vec4(settings.vignetteIntensity * 3.0f, settings.vignetteSmoothness * 5.0f,
	                                     settings.vignetteRounded ? aspect : 1.0f, settings.vignette ? 1.0f : 0.0f));
	SetVec4(_handles.vignetteColour, glm::vec4(settings.vignetteColour, 0.0f));
	SetVec4(_handles.vignetteCentre, glm::vec4(settings.vignetteCentre, 0.0f, 0.0f));
	Pass(view++, _outputFrameBuffer, _size, _handles.post);
	return view;
}

} // namespace moa::graphics
