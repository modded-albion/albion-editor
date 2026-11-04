/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <array>
#include <optional>

#include <bgfx/bgfx.h>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

namespace moa::graphics
{

/// Make the vertex buffer of one triangle that covers the screen, with texture coordinates for the origin of the
/// textures of the renderer. The caller owns the buffer.
[[nodiscard]] bgfx::VertexBufferHandle MakeScreenTriangle();

/// The values of the post-processing of one frame.
struct PostSettings
{
	bool grade = true;       ///< Apply the exposure, the contrast, the colour filter and the saturation.
	float exposure = 0.0f;   ///< EV.
	float contrast = 0.0f;   ///< -100 to 100.
	float saturation = 0.0f; ///< -100 to 100.
	glm::vec3 colourFilter {1.0f};
	int tonemapper = 0; ///< 0: none (the colour clips at 1); 1: neutral; 2: an approximation of ACES.

	bool bloom = false;
	float bloomThreshold = 0.9f; ///< Linear.
	float bloomIntensity = 0.0f;
	float bloomScatter = 0.7f; ///< 0.05 to 0.95.
	float bloomClamp = 65472.0f;
	glm::vec3 bloomTint {1.0f};
	int bloomIterations = 6;

	bool vignette = false;
	glm::vec3 vignetteColour {0.0f};
	glm::vec2 vignetteCentre {0.5f};
	float vignetteIntensity = 0.0f;
	float vignetteSmoothness = 0.2f;
	bool vignetteRounded = false;
};

/// The frame buffers and the passes that turn the linear HDR colour of the 3D view into the colour of the screen, as the
/// post-processing of URP does for the camera of the game: the bloom, the vignette, the colour grading and the tone
/// mapping. The scene draws into the HDR frame buffer. The overlays (the paths) draw after the passes into the output
/// frame buffer, which shares the depth of the scene.
class PostProcess
{
public:
	/// The views that `Apply` uses at most.
	static constexpr bgfx::ViewId k_MaxViews = 24;

	/// Return an empty value when the shaders do not load or the GPU cannot draw to a half-float texture.
	[[nodiscard]] static std::optional<PostProcess> Create();

	PostProcess(const PostProcess&) = delete;
	PostProcess& operator=(const PostProcess&) = delete;
	PostProcess(PostProcess&& other) noexcept;
	PostProcess& operator=(PostProcess&&) = delete;
	~PostProcess();

	/// Make the frame buffers again if the size changed.
	void Resize(glm::ivec2 size);

	[[nodiscard]] bool Valid() const { return bgfx::isValid(_sceneFrameBuffer); }
	[[nodiscard]] glm::ivec2 Size() const { return _size; }
	[[nodiscard]] bgfx::FrameBufferHandle SceneFrameBuffer() const { return _sceneFrameBuffer; }
	[[nodiscard]] bgfx::FrameBufferHandle OutputFrameBuffer() const { return _outputFrameBuffer; }
	/// The colour for the screen (sRGB in RGBA8), which the ImGui window shows.
	[[nodiscard]] bgfx::TextureHandle Output() const { return _output; }

	/// Draw the passes in the views from `firstView`, and return the first view that they do not use.
	bgfx::ViewId Apply(bgfx::ViewId firstView, const PostSettings& settings);

private:
	static constexpr size_t k_MaxLevels = 8;

	struct Handles
	{
		bgfx::ProgramHandle prefilter = BGFX_INVALID_HANDLE;
		bgfx::ProgramHandle blur = BGFX_INVALID_HANDLE;
		bgfx::ProgramHandle upsample = BGFX_INVALID_HANDLE;
		bgfx::ProgramHandle post = BGFX_INVALID_HANDLE;
		bgfx::VertexBufferHandle triangle = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle source = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle lower = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle scene = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle bloomTexture = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle bloomParams = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle bloomBlur = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle grading = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle filter = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle bloom = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle vignette = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle vignetteColour = BGFX_INVALID_HANDLE;
		bgfx::UniformHandle vignetteCentre = BGFX_INVALID_HANDLE;
	};

	/// One level of the bloom: the result of the downsample, and a texture for the first blur and the upsample.
	struct Level
	{
		glm::ivec2 size {0, 0};
		bgfx::FrameBufferHandle down = BGFX_INVALID_HANDLE;
		bgfx::FrameBufferHandle work = BGFX_INVALID_HANDLE;
	};

	explicit PostProcess(Handles handles);
	void DestroyTargets();
	void Pass(bgfx::ViewId view, bgfx::FrameBufferHandle target, glm::ivec2 size, bgfx::ProgramHandle program) const;

	Handles _handles;
	glm::ivec2 _size {0, 0};
	bgfx::TextureHandle _sceneColour = BGFX_INVALID_HANDLE;
	bgfx::TextureHandle _depth = BGFX_INVALID_HANDLE;
	bgfx::TextureHandle _output = BGFX_INVALID_HANDLE;
	bgfx::FrameBufferHandle _sceneFrameBuffer = BGFX_INVALID_HANDLE;
	bgfx::FrameBufferHandle _outputFrameBuffer = BGFX_INVALID_HANDLE;
	std::array<Level, k_MaxLevels> _levels {};
	size_t _levelCount = 0;
	bool _owner = true;
};

} // namespace moa::graphics
