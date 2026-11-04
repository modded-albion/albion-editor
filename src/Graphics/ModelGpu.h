/******************************************************************************
 * Copyright (c) 2026 Masters of Albion Reforged developers
 *****************************************************************************/

#pragma once

#include <cstddef>
#include <cstdint>

#include <memory>
#include <string>
#include <vector>

#include <bgfx/bgfx.h>
#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>
#include <moa/mesh/Mesh.h>
#include <moa/mesh/Model.h>

namespace moa::graphics
{

/// A texture on the GPU. It destroys its handle when it goes out of scope.
class GpuTexture
{
public:
	GpuTexture(bgfx::TextureHandle handle, uint32_t width, uint32_t height)
	    : _handle(handle)
	    , _width(width)
	    , _height(height)
	{
	}
	GpuTexture(const GpuTexture&) = delete;
	GpuTexture& operator=(const GpuTexture&) = delete;
	~GpuTexture();

	[[nodiscard]] bgfx::TextureHandle Handle() const { return _handle; }
	[[nodiscard]] uint32_t Width() const { return _width; }
	[[nodiscard]] uint32_t Height() const { return _height; }

private:
	bgfx::TextureHandle _handle;
	uint32_t _width;
	uint32_t _height;
};

/// The index range of one sub-mesh in the index buffer of a GpuMesh.
struct GpuSubMesh
{
	uint32_t firstIndex = 0;
	uint32_t indexCount = 0;
};

/// The vertices and the indices of a mesh on the GPU, with the bounds of its positions.
class GpuMesh
{
public:
	GpuMesh(bgfx::VertexBufferHandle vertices, bgfx::IndexBufferHandle indices, std::vector<GpuSubMesh> subMeshes,
	        glm::vec3 boundsMin, glm::vec3 boundsMax);
	GpuMesh(const GpuMesh&) = delete;
	GpuMesh& operator=(const GpuMesh&) = delete;
	~GpuMesh();

	[[nodiscard]] bgfx::VertexBufferHandle Vertices() const { return _vertices; }
	[[nodiscard]] bgfx::IndexBufferHandle Indices() const { return _indices; }
	[[nodiscard]] const std::vector<GpuSubMesh>& SubMeshes() const { return _subMeshes; }
	[[nodiscard]] glm::vec3 BoundsMin() const { return _boundsMin; }
	[[nodiscard]] glm::vec3 BoundsMax() const { return _boundsMax; }

private:
	bgfx::VertexBufferHandle _vertices;
	bgfx::IndexBufferHandle _indices;
	std::vector<GpuSubMesh> _subMeshes;
	glm::vec3 _boundsMin;
	glm::vec3 _boundsMax;
};

/// The values that the model shader needs for one material. The colours are linear; the colour textures are sRGB.
struct GpuMaterial
{
	glm::vec4 baseColour {1.0f};
	glm::vec4 textureTransform {1.0f, 1.0f, 0.0f, 0.0f}; ///< The scale in xy and the offset in zw of the base map.
	std::shared_ptr<const GpuTexture> baseTexture;       ///< Empty: the shader uses white.
	std::shared_ptr<const GpuTexture> normalTexture;     ///< Empty: the surface has no normal map.
	/// Occlusion in R, roughness in G and metallic in B, which multiply the factors. Empty: the factors only.
	std::shared_ptr<const GpuTexture> occlusionRoughnessMetallicTexture;
	std::shared_ptr<const GpuTexture> emissiveTexture; ///< Multiplies the emissive colour. Empty: the colour only.
	glm::vec3 emissive {0.0f};
	float metallic = 0.0f;
	float roughness = 1.0f;
	float alphaCutoff = 0.0f; ///< More than 0: pixels with less alpha are not drawn.
	bool blend = false;       ///< Blend with the scene by the alpha, after the opaque surfaces.
	bool doubleSided = false;
	glm::vec3 colourAdjust {1.0f}; ///< Brightness, contrast and saturation of the base colour (1: no change).
	bool water = false;            ///< A water surface that flows with the time.
	bool plant = false;            ///< Plants over a model, which an object can hide.
	bool hidden = false;           ///< Helper geometry that the scene does not draw.
};

/// One part of a model: a sub-mesh, its material, and its place in the space of the model.
struct RenderPart
{
	std::shared_ptr<const GpuMesh> mesh;
	uint32_t subMesh = 0;
	std::shared_ptr<const GpuMaterial> material;
	glm::mat4 local {1.0f};
};

/// The vertex layout of the model meshes: position, normal, tangent and the first texture coordinates.
[[nodiscard]] const bgfx::VertexLayout& ModelVertexLayout();

/// Put a mesh on the GPU. A mesh with no normals gets normals from its triangles. Return null for a mesh with no
/// vertices or no indices.
[[nodiscard]] std::shared_ptr<GpuMesh> MakeGpuMesh(const mesh::Mesh& source);

/// An RGBA8 image with all its mip levels, the full image first.
struct MipImage
{
	std::string name;
	uint32_t width = 0;
	uint32_t height = 0;
	uint8_t levels = 0;
	bool srgb = false; ///< The image holds colours (base or emission), not data such as normals.
	std::vector<uint8_t> pixels;
};

/// Make the mip levels of an RGBA8 image, the image first. Each level halves the sides (at least 1).
[[nodiscard]] std::vector<uint8_t> MakeMipChain(const mesh::Image& image, uint8_t* levelCount);

/// Make the mip levels of an image with a box filter. This needs no GPU, so a thread can do it.
[[nodiscard]] MipImage MakeMipImage(const mesh::Image& image);

/// Put an image with its mip levels on the GPU as an RGBA8 texture. Return null when the size of the pixels is not
/// correct for the levels.
[[nodiscard]] std::shared_ptr<GpuTexture> MakeGpuTexture(const MipImage& image, bool sRgb);

} // namespace moa::graphics
